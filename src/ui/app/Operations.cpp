#include "Services.hpp"
#include <algorithm>
#include <atomic>
#include <memory>
#include <new>
#include <stdexcept>

namespace ui
{
#if defined(CORE_CM7)
    namespace
    {
        std::atomic_bool& storage_claim()
        {
            static std::atomic_bool claimed{};
            return claimed;
        }
    }
#endif
    auto Services::reserveStorage() -> std::unique_ptr<Storage, ReleaseStorage>
    {
#if defined(CORE_CM7)
        constexpr std::size_t cache_line_bytes{ 32 };
        constexpr std::size_t storage_bytes{ 16 * 1024 };
        alignas(cache_line_bytes) static constinit std::array<std::byte, storage_bytes> storage
          __attribute__((section(".ui_buffers.services"))){};
        static_assert(sizeof(Storage) <= storage_bytes && alignof(Storage) <= cache_line_bytes);
        static_assert(std::is_nothrow_default_constructible_v<Storage>);
        if (storage_claim().exchange(true)) {
            throw std::logic_error("Application services already owned");
        }
        void* const address{ storage.data() };
        return std::unique_ptr<Storage, ReleaseStorage>{ std::construct_at(static_cast<Storage*>(address)) };
#else
        return std::unique_ptr<Storage, ReleaseStorage>{ new Storage{} };
#endif
    }
    void Services::ReleaseStorage::operator()(Storage* value) const noexcept
    {
#if defined(CORE_CM7)
        std::destroy_at(value);
        storage_claim().store(false);
#else
        std::default_delete<Storage>{}(value);
#endif
    }
    std::uint64_t Services::reserveOperation(std::uint64_t source, bool urgent)
    {
        std::scoped_lock lock{ m_mutex };
        std::span<Operation> slots{ m_storage->operations };
        slots = urgent ? slots.subspan(services::limits::PENDING_OPERATIONS)
                       : slots.first(services::limits::PENDING_OPERATIONS);
        Operation* available{};
        for (auto& slot : slots) {
            if (!slot.pending && (!available || slot.value.operation < available->value.operation)) {
                available = &slot;
            }
        }
        if (!available || m_next == UINT64_MAX) {
            ++m_operationRejections;
            return 0;
        }
        *available = {};
        available->source = source;
        available->pending = true;
        available->value.operation = m_next++;
        m_pendingPeak =
          std::max<unsigned>(m_pendingPeak,
                             std::ranges::count_if(m_storage->operations,
                                                   [](const auto& operation) { return operation.pending; }));
        return available->value.operation;
    }
    void Services::publishOutcome(services::Outcome value, bool pending)
    {
        if (!value.operation) {
            return; // Uncorrelated diagnostic refresh has no operation slot.
        }
        {
            std::scoped_lock lock{ m_mutex };
            auto* slot{ std::ranges::find_if(m_storage->operations, [&](const auto& entry) {
                return entry.value.operation == value.operation;
            }) };
            if (slot == m_storage->operations.end()) {
                return;
            }
            // A native completion may arrive before submit() returns. Never
            // replace that completion with its older submission receipt.
            if (slot->value.phase != services::Outcome::Phase::Submitted) {
                return;
            }
            value.sequence = ++m_outcomeSequence;
            slot->value = value;
            slot->pending = pending;
        }
        message(value.message.data(), value.severity, value.operation);
        notifySubscribers();
    }
    std::optional<services::Outcome> Services::operation(std::uint64_t id, std::uint64_t source) const
    {
        std::scoped_lock lock{ m_mutex };
        for (const auto& entry : m_storage->operations) {
            if (entry.value.operation == id && entry.source == source && id) {
                return entry.value;
            }
        }
        return {};
    }
    std::optional<services::Outcome> Services::nextOutcome(std::uint64_t after, std::uint64_t source) const
    {
        std::scoped_lock lock{ m_mutex };
        const services::Outcome* next{};
        for (const auto& entry : m_storage->operations) {
            if (entry.source == source && entry.value.sequence > after &&
                (!next || entry.value.sequence < next->sequence)) {
                next = &entry.value;
            }
        }
        return next ? std::optional{ *next } : std::nullopt;
    }
    bool Services::subscribe(const std::shared_ptr<runtime::ThreadNotification>& notification)
    {
        if (!notification) {
            return false;
        }
        std::scoped_lock lock{ m_mutex };
        for (const auto& slot : m_subscribers) {
            if (slot.lock() == notification) {
                return true;
            }
        }
        for (auto& slot : m_subscribers) {
            if (slot.expired()) {
                slot = notification;
                return true;
            }
        }
        return false;
    }
    void Services::notifySubscribers()
    {
        std::array<std::shared_ptr<runtime::ThreadNotification>, 4> listeners{};
        {
            std::scoped_lock lock{ m_mutex };
            for (unsigned i{}; i < listeners.size(); ++i) {
                listeners[i] = m_subscribers[i].lock();
            }
        }
        for (const auto& listener : listeners) {
            if (listener) {
                listener->signal();
            }
        }
    }
    void Services::message(const char* value, services::Severity severity, std::uint64_t operation)
    {
        if (!value || !*value) {
            return;
        }
        {
            std::scoped_lock lock{ m_mutex };
            auto& rows{ m_storage->messages };
            // A GUI presentation of an already recorded operation is not a
            // second event. Truncate before comparing, consistently across frontends.
            services::Message next{};
            std::size_t count{};
            while (value[count] && count + 1 < next.text.size()) {
                next.text[count] = value[count];
                ++count;
            }
            if (m_messageSequence) {
                const auto& last{ rows[(m_messageSequence - 1) % rows.size()] };
                if (last.text == next.text && last.severity == severity) {
                    return;
                }
            }
            next.sequence = ++m_messageSequence;
            next.time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
            next.operation = operation;
            next.severity = severity;
            rows[(next.sequence - 1) % rows.size()] = next;
            ++m_messageRevision;
        }
        notifySubscribers();
    }
    unsigned Services::messages(unsigned offset,
                                std::span<services::Message> output,
                                std::uint64_t* revision) const
    {
        std::scoped_lock lock{ m_mutex };
        if (revision) {
            *revision = m_messageRevision;
        }
        const auto& rows{ m_storage->messages };
        const auto count{ std::min<std::uint64_t>(m_messageSequence, rows.size()) };
        unsigned written{};
        while (offset < count && written < output.size()) {
            output[written++] = rows[(m_messageSequence - 1 - offset++) % rows.size()];
        }
        return written;
    }
    std::uint64_t Services::messageRevision() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_messageRevision;
    }
    void Services::acknowledgeMessages(std::uint64_t through)
    {
        {
            std::scoped_lock lock{ m_mutex };
            for (auto& row : m_storage->messages) {
                if (row.sequence && row.sequence <= through) {
                    row.acknowledged = true;
                }
            }
            ++m_messageRevision;
        }
        notifySubscribers();
    }
    bool Services::refreshDiagnostics(bool io, bool stacks)
    {
        using enum services::Kind;
        try {
            const auto ui_query{ stacks ? MemoryUIStack : MemoryUI };
            const auto io_query{ stacks ? MemoryIOStack : MemoryIO };
            requestMemory({ .kind = io ? io_query : ui_query }, 0);
        } catch (const std::exception&) {
            return false;
        }
        return true;
    }
    void Services::graphicsHooks(std::function<services::Graphics()> read,
                                 std::function<bool(unsigned)> brightness)
    {
        m_graphics = std::move(read);
        m_brightness = std::move(brightness);
    }
    services::Graphics Services::graphics() const { return m_graphics ? m_graphics() : services::Graphics{}; }
    services::QueueDiagnostics Services::queues() const
    {
        std::scoped_lock lock{ m_mutex };
        services::QueueDiagnostics out{ .peak = m_pendingPeak, .rejected = m_operationRejections };
        for (unsigned i{}; i < m_storage->operations.size(); ++i) {
            if (m_storage->operations[i].pending) {
                if (i < services::limits::PENDING_OPERATIONS) {
                    ++out.pending;
                }
                else {
                    ++out.urgent;
                }
            }
        }
        return out;
    }
}
