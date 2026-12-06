#pragma once

#include "common/reports/Event.hpp"
#include "runtime/synchronization/ThreadNotification.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <expected>
#include <functional>
#include <list>
#include <mutex>
#include <stop_token>
#include <vector>

namespace ui::reports
{
    enum class Admission : std::uint8_t
    {
        Accepted,
        Duplicate,
        Full,
        Filtered
    };

    struct Entry
    {
        std::uint64_t id{};
        std::string name{};
        std::uint64_t bytes{};
    };

    struct Status
    {
        pnm::log::Level level{ pnm::log::Level::Error };
        std::size_t pending{};
        std::uint64_t dropped{}, truncated{}, failures{}, written{}, last_id{};
        int last_error{};
        bool saving_level{};
        std::optional<bool> m4_crash_armed{}, m7_crash_armed{};
    };

    class Archive
    {
      public:
        void initialize();
        [[nodiscard]] auto level() const noexcept -> pnm::log::Level;
        [[nodiscard]] auto setLevel(pnm::log::Level value) -> std::expected<void, int>;
        [[nodiscard]] bool requestLevel(pnm::log::Level value,
                                        std::function<void(int)> completed = {},
                                        std::function<bool()> authorized = {});
        [[nodiscard]] auto submit(::reports::Event event) -> Admission;
        void transportLoss(std::uint64_t delta);
        void run(const std::stop_token& stop);
        [[nodiscard]] auto importCrash(const ::reports::Event& event) -> std::expected<std::uint64_t, int>;
        [[nodiscard]] auto status() const -> Status;
        [[nodiscard]] auto list() -> std::expected<std::vector<Entry>, int>;
        [[nodiscard]] auto show(std::uint64_t id) -> std::expected<std::string, int>;

      private:
        struct Key
        {
            ::reports::Kind kind{};
            ::reports::Core core{};
            std::uint64_t boot{}, id{};
            bool operator==(const Key&) const = default;
        };
        static auto key(const ::reports::Event& event) -> Key;
        auto store(const ::reports::Event& event) -> std::expected<std::uint64_t, int>;
        void recordError(int error);
        void saveRequestedLevel();
#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
        bool importPendingCrash(std::chrono::steady_clock::time_point now,
                                std::chrono::steady_clock::time_point& next_try);
#endif

        mutable std::mutex m_mutex{};
        std::mutex m_storage{};
        std::atomic<pnm::log::Level> m_level{ pnm::log::Level::Error };
        std::list<::reports::Event> m_queue{};
        static constexpr std::size_t RECENT_CAPACITY{ 32 };
        std::array<Key, RECENT_CAPACITY> m_recent{};
        std::size_t m_nextRecent{}, m_recentCount{};
        Status m_status{};
        struct LevelRequest
        {
            pnm::log::Level level{};
            std::function<void(int)> completed{};
            std::function<bool()> authorized{};
        };
        std::optional<LevelRequest> m_requestedLevel{};
        runtime::ThreadNotification m_wake{};
        std::uint64_t m_highestId{};
        std::optional<std::uint64_t> m_firstAllocatedId{};
    };
}
