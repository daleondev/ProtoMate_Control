#include "Server.hpp"
#include "Limits.hpp"
#include "catalog/Runtime.hpp"
#include "mp_printf.h"
#include "ui/app/Services.hpp"
#include "util/Memory.h"
#include "util/Storage.hpp"
#include <chrono>
#include <memory>
#include <open62541/plugin/accesscontrol_default.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>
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
        struct Instance
        {
            UA_Server* server{};
            catalog::Runtime* model{};
            bool started{};
            void reset() noexcept
            {
                if (server) {
                    if (started)
                        UA_Server_run_shutdown(server);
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
            ~Instance() { reset(); }
        };
        // Keep the 1.2 KiB telemetry snapshot out of the persistent server
        // loop frame. It must not add to registration or UA dispatch depth.
        [[gnu::noinline]] void publish(catalog::Runtime& model, ui::Services& services)
        {
            services::Snapshot snapshot{};
            services.read(snapshot);
            model.update(snapshot);
            model.model().system.remote_permission = services.remotePermission();
            model.model().settings.level = services.graphics().brightness;
            model.model().messages.revision = services.messageRevision();
            const auto memory{ opcua_memory_stats() };
            model.model().diagnostics = { memory.capacity, memory.used, memory.peak, memory.failures };
        }
        template<typename Item>
        UA_Boolean deny_address_space_change(UA_Server*,
                                             UA_AccessControl*,
                                             const UA_NodeId*,
                                             void*,
                                             const Item*)
        {
            return false;
        }
    }
    Server::Status Server::status() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_status;
    }
    void Server::enabled(bool value)
    {
        m_services.remotePermission(false);
        std::scoped_lock lock{ m_mutex };
        m_enabled = value;
        ++m_generation;
    }
    void Server::restart() { enabled(true); }
    void Server::failed()
    {
        m_services.remotePermission(false);
        std::scoped_lock lock{ m_mutex };
        m_enabled = false;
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
        UA_Logger logger{
            [](void* context, UA_LogLevel, UA_LogCategory, const char* format, va_list arguments) {
            auto& owner{ *static_cast<Server*>(context) };
            std::array<char, 192> text{};
            mp_vsnprintf(text.data(), text.size(), format, arguments);
            std::scoped_lock lock{ owner.m_mutex };
            owner.m_status.message = text;
            ++owner.m_status.log_sequence;
        }, this, nullptr
        };
        Instance instance;
        auto& server{ instance.server };
        auto& model{ instance.model };
        const auto close{ [&] { instance.reset(); } };
        auto nextAttempt{ std::chrono::steady_clock::now() };
        auto nextPublication{ nextAttempt };
        std::uint64_t generation{};
        while (!stop.stop_requested()) {
            bool requested{};
            std::uint64_t nextGeneration{};
            {
                std::scoped_lock lock{ m_mutex };
                requested = m_enabled;
                nextGeneration = m_generation;
            }
            if (generation != nextGeneration) {
                close();
                generation = nextGeneration;
                nextAttempt = std::chrono::steady_clock::now();
            }
            const bool connected{ requested && m_network.status().state == Network::State::Connected };
            if (server && !connected) {
                m_services.remotePermission(false);
                close();
            }
            if (!server && connected && std::chrono::steady_clock::now() >= nextAttempt) {
                const auto startupBegin{ std::chrono::steady_clock::now() };
                UA_ServerConfig config{};
#if defined(CORE_CM7)
                auto error{ opcua_netx_configure(&config, wifi_ip(), wifi_packet_pool()) };
#else
                auto error{ opcua_posix_configure(&config) };
#endif
                config.logging = &logger;
                if (config.eventLoop)
                    config.eventLoop->logger = &logger;
                if (error == UA_STATUSCODE_GOOD)
                    error = UA_ServerConfig_setMinimalCustomBuffer(
                      &config, 4840, nullptr, opcua::limits::TCP_CHUNK_BYTES, opcua::limits::TCP_CHUNK_BYTES);
                if (error == UA_STATUSCODE_GOOD) {
                    UA_String_clear(&config.applicationDescription.applicationUri);
                    config.applicationDescription.applicationUri =
                      UA_STRING_ALLOC("urn:protomate:control:server");
                    UA_LocalizedText_clear(&config.applicationDescription.applicationName);
                    config.applicationDescription.applicationName =
                      UA_LOCALIZEDTEXT_ALLOC("en", "ProtoMate control");
                    if (!config.applicationDescription.applicationUri.data ||
                        !config.applicationDescription.applicationName.text.data)
                        error = UA_STATUSCODE_BADOUTOFMEMORY;
                    for (std::size_t i{}; i < config.endpointsSize && !error; ++i) {
                        UA_ApplicationDescription_clear(&config.endpoints[i].server);
                        error = UA_ApplicationDescription_copy(&config.applicationDescription,
                                                               &config.endpoints[i].server);
                    }
                }
                if (error == UA_STATUSCODE_GOOD) {
                    if (config.sessionPKI.clear)
                        config.sessionPKI.clear(&config.sessionPKI);
                    config.sessionPKI = {};
                    error = UA_AccessControl_default(&config, true, nullptr, 0, nullptr);
                    config.accessControl.allowAddNode = deny_address_space_change<UA_AddNodesItem>;
                    config.accessControl.allowAddReference = deny_address_space_change<UA_AddReferencesItem>;
                    config.accessControl.allowDeleteNode = deny_address_space_change<UA_DeleteNodesItem>;
                    config.accessControl.allowDeleteReference =
                      deny_address_space_change<UA_DeleteReferencesItem>;
                    config.maxSessions = opcua::limits::MAX_SESSIONS;
                    config.maxSecureChannels = opcua::limits::MAX_SECURE_CHANNELS;
                    config.maxSessionTimeout = 30000;
                    config.tcpMaxMsgSize = opcua::limits::MAX_MESSAGE_BYTES;
                    config.tcpMaxChunks = opcua::limits::MAX_CHUNKS;
                    config.maxNodesPerRead = opcua::limits::MAX_NODES_PER_READ;
                    config.maxNodesPerWrite = 16;
                    config.maxNodesPerBrowse = 16;
                    config.maxNodesPerMethodCall = 4;
                    config.maxSubscriptions = opcua::limits::MAX_SUBSCRIPTIONS;
                    config.maxSubscriptionsPerSession = 2;
                    config.maxMonitoredItems = opcua::limits::MAX_MONITORED_ITEMS;
                    config.maxMonitoredItemsPerSubscription = 32;
                    config.maxMonitoredItemsPerCall = 16;
                    config.queueSizeLimits = { 1, 1 };
                    config.samplingIntervalLimits.min = opcua::limits::MIN_SAMPLING_INTERVAL.count();
                    config.publishingIntervalLimits.min = opcua::limits::MIN_SAMPLING_INTERVAL.count();
                    config.maxPublishReqPerSession = 4;
                    config.maxNotificationsPerPublish = 32;
                    config.maxRetransmissionQueueSize = 4;
                }
                if (error == UA_STATUSCODE_GOOD) {
                    server = UA_Server_newWithConfig(&config);
                    if (!server)
                        error = UA_STATUSCODE_BADOUTOFMEMORY;
                }
                if (server) {
                    try {
                        const auto ns{ UA_Server_addNamespace(server, catalog::MODEL_NAMESPACE.data()) };
                        if (!ns)
                            throw std::bad_alloc{};
                        auto storage = std::unique_ptr<void, decltype(&opcua_memory_release)>{
                            opcua_memory_allocate(sizeof(catalog::Runtime)), opcua_memory_release
                        };
                        if (!storage)
                            error = UA_STATUSCODE_BADOUTOFMEMORY;
                        else {
                            model = std::construct_at(
                              static_cast<catalog::Runtime*>(storage.get()), server, ns, m_services);
                            storage.release(); // Instance owns the constructed runtime through UA shutdown.
                            model->configureSessions();
                            error = model->install();
                        }
                        if (error == UA_STATUSCODE_GOOD) {
                            error = UA_Server_run_startup(server);
                            instance.started = error == UA_STATUSCODE_GOOD;
                        }
                    } catch (const catalog::StatusError& failure) {
                        error = failure.code;
                    } catch (const std::bad_alloc&) {
                        error = UA_STATUSCODE_BADOUTOFMEMORY;
                    }
                    if (error != UA_STATUSCODE_GOOD)
                        close();
                }
                else
                    UA_ServerConfig_clear(&config);
                {
                    std::scoped_lock lock{ m_mutex };
                    m_status.error = error;
                    // An undersized fixed arena cannot recover by rebuilding
                    // the same catalog every five seconds. Keep local control
                    // responsive and require an explicit start/restart.
                    if (error == UA_STATUSCODE_BADOUTOFMEMORY)
                        m_enabled = false;
                    m_status.startup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                            std::chrono::steady_clock::now() - startupBegin)
                                            .count();
                }
                nextAttempt = std::chrono::steady_clock::now() + std::chrono::seconds{ 5 };
            }
            if (server) {
                if (std::chrono::steady_clock::now() >= nextPublication) {
                    publish(*model, m_services);
                    nextPublication = std::chrono::steady_clock::now() + std::chrono::milliseconds{ 100 };
                }
                UA_Server_run_iterate(server, false);
            }
            const auto memory{ opcua_memory_stats() };
            {
                std::scoped_lock lock{ m_mutex };
                m_status.running = server != nullptr;
                m_status.clients = model ? model->sessions() : 0;
                m_status.used = memory.used;
                m_status.peak = memory.peak;
                m_status.failures = memory.failures;
                m_status.failed_size = memory.failed_size;
                m_status.largest_free_at_failure = memory.largest_free_at_failure;
                ++m_status.iterations;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
        }
        close();
        std::scoped_lock lock{ m_mutex };
        m_status.running = false;
        m_status.used = opcua_memory_stats().used;
    }
}
