#include "hal/drivers/factory/intercore.hpp"
#include "hal/linux/Mutex.hpp"
#include "hal/util/InterCoreMemory.hpp"
#include "simulation/Client.hpp"

#include <atomic>
#include <mutex>
#include <utility>

namespace hal::intercore
{
    namespace
    {
        class InterCoreChannel final : public IInterCoreChannel
        {
          public:
            InterCoreChannel(util::InterCoreMemory& memory, std::size_t side) noexcept
              : m_memory{ memory }
              , m_side{ side }
            {
                simulation::release(m_memory.state[m_side], 1U);
                simulation::client::notify_intercore_peer();
            }

            InterCoreChannel(const InterCoreChannel&) = delete;
            InterCoreChannel& operator=(const InterCoreChannel&) = delete;
            InterCoreChannel(InterCoreChannel&&) = delete;
            InterCoreChannel& operator=(InterCoreChannel&&) = delete;

            ~InterCoreChannel() override
            {
                setNotification({});
                close();
            }

            std::expected<void, Error> trySend(std::span<const std::byte> frame, Lane lane) noexcept override
            {
                if (disconnected()) {
                    return std::unexpected(Error::Disconnected);
                }
                auto result{ m_memory.push(1U - m_side, frame, lane) };
                if (result) {
                    simulation::client::notify_intercore_peer();
                }
                return result;
            }

            std::expected<std::size_t, Error> tryReceive(std::span<std::byte> buffer,
                                                         Lane lane) noexcept override
            {
                if (disconnected()) {
                    return std::unexpected(Error::Disconnected);
                }
                auto result{ m_memory.pop(m_side, buffer, lane) };
                if (result) {
                    simulation::client::notify_intercore_peer();
                    // Draining a higher-priority lane can make a local receiver ready.
                    simulation::client::notify_intercore_local();
                }
                return result;
            }

            Readiness readiness() noexcept override
            {
                if (simulation::client::failed()) {
                    Readiness result{};
                    result.send.fill(true);
                    result.receive.fill(true);
                    return result;
                }
                return m_memory.readiness(m_side);
            }

            void setNotification(Notification callback) noexcept override
            {
                const bool wake{ static_cast<bool>(callback) };
                simulation::client::set_intercore_notification(std::move(callback));
                if (wake) {
                    simulation::client::notify_intercore_local();
                }
            }

            void close() noexcept override
            {
                if (std::atomic_ref{ m_memory.state[m_side] }.exchange(2U, std::memory_order_acq_rel) != 2U) {
                    simulation::client::notify_intercore_peer();
                    simulation::client::notify_intercore_local();
                }
            }

          private:
            bool disconnected() const noexcept
            {
                return simulation::client::failed() || simulation::acquire(m_memory.state[m_side]) == 2U ||
                       simulation::acquire(m_memory.state[1U - m_side]) == 2U;
            }

            util::InterCoreMemory& m_memory;
            const std::size_t m_side;
        };
    }

    auto create() -> std::shared_ptr<IInterCoreChannel>
    {
        const auto role{ simulation::client::role() };
        auto* const memory{ simulation::client::intercore_memory() };
        if (!memory || role == simulation::CoreRole::Host || simulation::client::failed() ||
            simulation::acquire(memory->magic) != util::InterCoreMemory::MAGIC ||
            simulation::acquire(memory->version) != util::InterCoreMemory::VERSION) {
            return {};
        }
        const std::size_t side{ role == simulation::CoreRole::M4 ? 0U : 1U };
        static linux::Mutex mutex{};
        const std::scoped_lock lock{ mutex };
        if (simulation::acquire(memory->state[side]) != 0U ||
            simulation::acquire(memory->state[1U - side]) == 2U) {
            return {};
        }
        return std::make_shared<InterCoreChannel>(*memory, side);
    }
}
