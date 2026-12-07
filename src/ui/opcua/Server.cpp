#include "Server.hpp"
#include "Limits.hpp"
#include "catalog/Runtime.hpp"
#include "mp_printf.h"
#include "ui/app/Services.hpp"
#include "util/Memory.h"
#include "util/Storage.hpp"
#include <chrono>
#include <memory>
#include <meta>
#include <open62541/plugin/accesscontrol_default.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <span>
#include <thread>
#if defined(CORE_CM7)
#include "network/Wifi.h"
#include "transport/NetX.h"
#else
extern "C" UA_StatusCode opcua_posix_configure(UA_ServerConfig* config);
#endif

namespace ui::opcua
{
    namespace
    {
        constexpr UA_UInt16 SERVER_PORT{ 4840 };
        constexpr auto STARTUP_RETRY{ std::chrono::seconds{ 5 } };
        constexpr auto PUBLICATION_PERIOD{ std::chrono::milliseconds{ 100 } };
        constexpr auto ITERATION_PERIOD{ std::chrono::milliseconds{ 10 } };
        // Keep the 1.2 KiB telemetry snapshot out of the persistent server
        // loop frame. It must not add to registration or UA dispatch depth.
        [[gnu::noinline]] void publish(catalog::Runtime& model, ui::Services& services)
        {
            services::Snapshot snapshot{};
            services.read(snapshot);
            model.update(snapshot);
            model.model().system.remote_permission = services.remotePermission();
            const auto graphics{ services.graphics() };
            model.model().settings.level = graphics.brightness;
            model.model().messages.revision = services.messageRevision();
            const auto memory{ opcua_memory_stats() };
            auto& diagnostics{ model.model().diagnostics };
            diagnostics.clients = model.sessions();
            diagnostics.capacity = memory.capacity;
            diagnostics.used = memory.used;
            diagnostics.peak = memory.peak;
            diagnostics.failures = memory.failures;
            diagnostics.scene_last_render = graphics.scene_render_us;
            diagnostics.scene_maximum_render = graphics.scene_maximum_render_us;
            diagnostics.scene_replaced = graphics.scene_replaced;
        }
        template<typename Item>
        UA_Boolean deny_address_space_change(UA_Server* /*server*/,
                                             UA_AccessControl* /*access_control*/,
                                             const UA_NodeId* /*session*/,
                                             void* /*session_context*/,
                                             const Item* /*item*/)
        {
            return false;
        }

        UA_StatusCode describe_endpoints(UA_ServerConfig& config)
        {
            auto& description{ config.applicationDescription };
            UA_String_clear(&description.applicationUri);
            description.applicationUri = UA_STRING_ALLOC("urn:protomate:control:server");
            UA_LocalizedText_clear(&description.applicationName);
            description.applicationName = UA_LOCALIZEDTEXT_ALLOC("en", "ProtoMate control");
            if (!description.applicationUri.data || !description.applicationName.locale.data ||
                !description.applicationName.text.data) {
                return UA_STATUSCODE_BADOUTOFMEMORY;
            }
            for (auto& endpoint : std::span{ config.endpoints, config.endpointsSize }) {
                UA_ApplicationDescription_clear(&endpoint.server);
                const auto status{ UA_ApplicationDescription_copy(&description, &endpoint.server) };
                if (status != UA_STATUSCODE_GOOD) {
                    return status;
                }
            }
            return UA_STATUSCODE_GOOD;
        }

        void configure_limits(UA_ServerConfig& config)
        {
            constexpr auto session_timeout{ std::chrono::milliseconds{ std::chrono::seconds{ 30 } } };
            constexpr UA_UInt16 max_writes{ 16 };
            constexpr UA_UInt16 max_browse_nodes{ 16 };
            constexpr UA_UInt16 max_methods{ 4 };
            constexpr UA_UInt32 max_subscriptions_per_session{ 2 };
            constexpr UA_UInt32 max_items_per_subscription{ 32 };
            constexpr UA_UInt32 max_items_per_call{ 16 };
            constexpr UA_UInt32 max_publish_requests{ 4 };
            constexpr UA_UInt32 max_notifications{ 32 };
            constexpr UA_UInt32 max_retransmissions{ 4 };
            config.maxSessions = limits::MAX_SESSIONS;
            config.maxSecureChannels = limits::MAX_SECURE_CHANNELS;
            config.maxSessionTimeout = session_timeout.count();
            config.tcpMaxMsgSize = limits::MAX_MESSAGE_BYTES;
            config.tcpMaxChunks = limits::MAX_CHUNKS;
            config.maxNodesPerRead = limits::MAX_NODES_PER_READ;
            config.maxNodesPerWrite = max_writes;
            config.maxNodesPerBrowse = max_browse_nodes;
            config.maxNodesPerMethodCall = max_methods;
            config.maxSubscriptions = limits::MAX_SUBSCRIPTIONS;
            config.maxSubscriptionsPerSession = max_subscriptions_per_session;
            config.maxMonitoredItems = limits::MAX_MONITORED_ITEMS;
            config.maxMonitoredItemsPerSubscription = max_items_per_subscription;
            config.maxMonitoredItemsPerCall = max_items_per_call;
            config.queueSizeLimits = { .min = 1, .max = 1 };
            config.samplingIntervalLimits.min = limits::MIN_SAMPLING_INTERVAL.count();
            config.publishingIntervalLimits.min = limits::MIN_SAMPLING_INTERVAL.count();
            config.maxPublishReqPerSession = max_publish_requests;
            config.maxNotificationsPerPublish = max_notifications;
            config.maxRetransmissionQueueSize = max_retransmissions;
        }

        UA_StatusCode configure_server(UA_ServerConfig& config, UA_Logger& logger)
        {
#if defined(CORE_CM7)
            auto status{ opcua_netx_configure(&config, wifi_ip(), wifi_packet_pool()) };
#else
            auto status{ opcua_posix_configure(&config) };
#endif
            config.logging = &logger;
            if (config.eventLoop) {
                config.eventLoop->logger = &logger;
            }
            if (status != UA_STATUSCODE_GOOD) {
                return status;
            }
            status = UA_ServerConfig_setMinimalCustomBuffer(
              &config, SERVER_PORT, nullptr, limits::TCP_CHUNK_BYTES, limits::TCP_CHUNK_BYTES);
            if (status != UA_STATUSCODE_GOOD) {
                return status;
            }
            // The default open62541 URL listens on every interface.
            if (config.serverUrlsSize != 1) {
                return UA_STATUSCODE_BADCONFIGURATIONERROR;
            }
            UA_String_clear(&config.serverUrls[0]);
#if defined(CORE_CM7)
            config.serverUrls[0] = UA_STRING_ALLOC("opc.tcp://192.168.4.1:4840");
#else
            config.serverUrls[0] = UA_STRING_ALLOC("opc.tcp://127.0.0.1:4840");
#endif
            if (!config.serverUrls[0].data) {
                return UA_STATUSCODE_BADOUTOFMEMORY;
            }
            status = describe_endpoints(config);
            if (status != UA_STATUSCODE_GOOD) {
                return status;
            }
            if (config.sessionPKI.clear) {
                config.sessionPKI.clear(&config.sessionPKI);
            }
            config.sessionPKI = {};
            status = UA_AccessControl_default(&config, true, nullptr, 0, nullptr);
            if (status != UA_STATUSCODE_GOOD) {
                return status;
            }
            config.accessControl.allowAddNode = deny_address_space_change<UA_AddNodesItem>;
            config.accessControl.allowAddReference = deny_address_space_change<UA_AddReferencesItem>;
            config.accessControl.allowDeleteNode = deny_address_space_change<UA_DeleteNodesItem>;
            config.accessControl.allowDeleteReference = deny_address_space_change<UA_DeleteReferencesItem>;
            configure_limits(config);
            return UA_STATUSCODE_GOOD;
        }

        struct Instance
        {
            UA_Server* server{};
            catalog::Runtime* model{};
            bool started{};

            Instance() = default;
            Instance(const Instance&) = delete;
            Instance& operator=(const Instance&) = delete;
            Instance(Instance&&) = delete;
            Instance& operator=(Instance&&) = delete;
            ~Instance() { reset(); }

            void reset() noexcept
            {
                if (server) {
                    if (started) {
                        UA_Server_run_shutdown(server);
                    }
                    UA_Server_delete(server);
                    server = nullptr;
                }
                if (model) {
                    std::destroy_at(model);
                    opcua_memory_release(model);
                    model = nullptr;
                }
                started = false;
            }

            UA_StatusCode install(Services& services)
            {
                const auto ns{ UA_Server_addNamespace(server,
                                                      std::define_static_string(catalog::MODEL_NAMESPACE)) };
                if (!ns) {
                    return UA_STATUSCODE_BADOUTOFMEMORY;
                }
                std::unique_ptr<void, decltype(&opcua_memory_release)> storage{
                    opcua_memory_allocate(sizeof(catalog::Runtime)), opcua_memory_release
                };
                if (!storage) {
                    return UA_STATUSCODE_BADOUTOFMEMORY;
                }
                model =
                  std::construct_at(static_cast<catalog::Runtime*>(storage.get()), server, ns, services);
                static_cast<void>(storage.release()); // The model must outlive SDK shutdown and deletion.
                model->configureSessions();
                return model->install();
            }

            UA_StatusCode start(UA_Logger& logger, Services& services)
            {
                UA_ServerConfig config{};
                auto status{ configure_server(config, logger) };
                if (status != UA_STATUSCODE_GOOD) {
                    UA_ServerConfig_clear(&config);
                    return status;
                }
                // The SDK takes ownership of the configured event loop and all config resources.
                server = UA_Server_newWithConfig(&config);
                if (!server) {
                    return UA_STATUSCODE_BADOUTOFMEMORY;
                }
                try {
                    status = install(services);
                    if (status == UA_STATUSCODE_GOOD) {
                        status = UA_Server_run_startup(server);
                        started = status == UA_STATUSCODE_GOOD;
                    }
                } catch (const catalog::StatusError& error) {
                    status = error.code;
                } catch (const std::bad_alloc&) {
                    status = UA_STATUSCODE_BADOUTOFMEMORY;
                } catch (...) {
                    status = UA_STATUSCODE_BADINTERNALERROR;
                }
                if (status != UA_STATUSCODE_GOOD) {
                    reset();
                }
                return status;
            }
        };

    }
    Server::Status Server::status() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_status;
    }
    bool Server::remotePermission(bool enabled)
    {
        std::scoped_lock lock{ m_mutex };
        if (enabled) {
            const auto network{ m_network.status() };
            if (!m_enabled || !m_status.running || m_generation != m_servingGeneration || network.busy ||
                network.state != Network::State::Connected) {
                return false;
            }
        }
        m_services.remotePermission(enabled);
        return !enabled || m_services.remotePermission();
    }
    void Server::enabled(bool value)
    {
        std::scoped_lock lock{ m_mutex };
        m_enabled = value;
        ++m_generation;
        m_services.remotePermission(false);
    }
    void Server::restart() { enabled(true); }
    void Server::failed()
    {
        m_network.releaseInterface();
        std::scoped_lock lock{ m_mutex };
        m_enabled = false;
        m_services.remotePermission(false);
        m_status.running = false;
        m_status.clients = 0;
        m_status.error = UA_STATUSCODE_BADINTERNALERROR;
        m_status.used = opcua_memory_stats().used;
    }
    void Server::run(const std::stop_token& stop)
    {
        const auto storage{ server_storage() };
        if (!opcua_memory_install(storage.data(), storage.size())) {
            std::scoped_lock lock{ m_mutex };
            m_status.error = UA_STATUSCODE_BADOUTOFMEMORY;
            return;
        }
        {
            std::scoped_lock lock{ m_mutex };
            m_status.storage_verified = true;
            m_status.capacity = storage.size();
        }
        UA_Logger logger{ .log =
                            [](void* context,
                               UA_LogLevel /*level*/,
                               UA_LogCategory /*category*/,
                               const char* format,
                               va_list arguments) {
            auto& owner{ *static_cast<Server*>(context) };
            decltype(Status::message) text{};
            mp_vsnprintf(text.data(), text.size(), format, arguments);
            std::scoped_lock lock{ owner.m_mutex };
            owner.m_status.message = text;
            ++owner.m_status.log_sequence;
        },
                          .context = this,
                          .clear = nullptr };
        Instance instance{};
        auto next_attempt{ std::chrono::steady_clock::now() };
        auto next_publication{ next_attempt };
        std::uint64_t generation{};
        while (!stop.stop_requested()) {
            bool requested{};
            std::uint64_t next_generation{};
            {
                std::scoped_lock lock{ m_mutex };
                requested = m_enabled;
                next_generation = m_generation;
            }
            if (generation != next_generation) {
                instance.reset();
                generation = next_generation;
                next_attempt = std::chrono::steady_clock::now();
            }
            const bool connected{ requested && m_network.acquireInterface() };
            if (instance.server && !connected) {
                m_services.remotePermission(false);
                instance.reset();
            }
            if (!connected) {
                m_network.releaseInterface();
            }
            if (!instance.server && connected && std::chrono::steady_clock::now() >= next_attempt) {
                const auto start{ std::chrono::steady_clock::now() };
                const auto error{ instance.start(logger, m_services) };
                const auto finished{ std::chrono::steady_clock::now() };
                next_attempt = finished + STARTUP_RETRY;
                std::scoped_lock lock{ m_mutex };
                m_status.error = error;
                // Rebuilding an undersized arena requires an explicit new start request.
                if (error == UA_STATUSCODE_BADOUTOFMEMORY && generation == m_generation) {
                    m_enabled = false;
                }
                m_status.startup_ms =
                  std::chrono::duration_cast<std::chrono::milliseconds>(finished - start).count();
            }
            if (instance.server) {
                if (std::chrono::steady_clock::now() >= next_publication) {
                    publish(*instance.model, m_services);
                    next_publication = std::chrono::steady_clock::now() + PUBLICATION_PERIOD;
                }
                UA_Server_run_iterate(instance.server, false);
            }
            const auto memory{ opcua_memory_stats() };
            {
                std::scoped_lock lock{ m_mutex };
                m_servingGeneration = generation;
                m_status.running = instance.server != nullptr;
                m_status.clients = instance.model ? instance.model->sessions() : 0;
                m_status.used = memory.used;
                m_status.peak = memory.peak;
                m_status.failures = memory.failures;
                m_status.failed_size = memory.failed_size;
                m_status.largest_free_at_failure = memory.largest_free_at_failure;
                ++m_status.iterations;
            }
            std::this_thread::sleep_for(ITERATION_PERIOD);
        }
        enabled(false);
        instance.reset();
        m_network.releaseInterface();
        std::scoped_lock lock{ m_mutex };
        m_status.clients = 0;
        m_status.running = false;
        m_status.used = opcua_memory_stats().used;
    }
}
