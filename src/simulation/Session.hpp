#pragma once
#include "ControllerProcess.hpp"
#include "Profile.hpp"
#include "simulation/SharedMemory.hpp"
#include <atomic>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace simulation
{
    class Machine;
    bool stop_requested() noexcept;
    void install_signal_handlers();
    struct SessionOptions
    {
        Profile profile{};
        std::filesystem::path media_directory{}, trace_path{};
        bool demo_profile{};
    };
    class Session
    {
      public:
        Session(Session&&) = delete;
        auto operator=(Session&&) -> Session& = delete;
        explicit Session(SessionOptions options = {});
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;
        // The single-image overload hosts HAL probes. Packaged boards always have two core images.
        void launch(int executable_fd, std::span<char*> arguments);
        void launch(int m4_fd, int m7_fd, std::span<char*> arguments);
        void start();
        void stop() noexcept;
        bool running() const noexcept { return m_running.load(); }
        int childStatus() const noexcept { return m_childStatus.load(); }
        PlantSnapshot snapshot() const;
        const Profile& profile() const noexcept { return m_options.profile; }

      private:
        struct Child;
        struct Board;
        struct Terminal;
        struct BootTime;
        struct Clock;
        void launchImages(std::array<int, 2> images, std::span<char*> arguments);
        void launchBoard(BootTime time);
        void work(const std::stop_token& stop);
        bool execute(Machine& machine, std::ofstream& trace, const std::stop_token& stop);
        void serviceRegisters(Machine& machine, Child& child);
        void advanceClock(Machine& machine, Clock& clock, std::uint64_t wall);
        void monitor(Machine& machine, Child& child, std::uint64_t wall);
        void finishBoard(bool resetting) noexcept;
        void recordFailure(int status) noexcept;
        PlantSnapshot publishSnapshot(const Machine& machine);
        const SessionOptions m_options;
        std::array<int, 2> m_images{ -1, -1 };
        std::vector<std::string> m_arguments;
        std::unique_ptr<Board> m_board;
        std::unique_ptr<Terminal> m_terminal;
        bool m_started{};
        std::atomic_bool m_running{};
        std::atomic_int m_childStatus{};
        mutable std::mutex m_snapshotMutex;
        PlantSnapshot m_snapshot{};
        std::jthread m_worker;
    };
}
