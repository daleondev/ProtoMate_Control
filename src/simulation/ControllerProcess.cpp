#include "ControllerProcess.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <vector>

namespace simulation
{
    namespace
    {
        constexpr int EXEC_FAILURE_STATUS{ 127 }, SIGNAL_EXIT_BASE{ 128 }, STARTUP_POLL_MS{ 10 };
        constexpr auto STARTUP_TIMEOUT{ std::chrono::seconds{ 5 } };
        constexpr auto WAIT_SLICE{ std::chrono::milliseconds{ 1 } };
        constexpr auto TERMINATE_GRACE{ std::chrono::milliseconds{ 100 } };
        int exit_status(int status) noexcept
        {
            return WIFEXITED(status) ? WEXITSTATUS(status) : SIGNAL_EXIT_BASE + WTERMSIG(status);
        }
        struct ChildLaunch
        {
            int executable_fd;
            pid_t parent;
            std::span<char*> arguments, environment;
            std::span<const int> descriptors;
            std::array<int, 2> errors;
            bool motor_core;
        };
        void close_unrelated_descriptors(const ChildLaunch& launch) noexcept
        {
            // Image and acknowledgement pipe stay open until exec. Only the explicit
            // role descriptors survive exec. closefrom also covers sparse high-numbered
            // descriptors and uses the libc fallback on kernels without close_range.
            const int highest{ std::max(
              { launch.executable_fd, launch.errors[1], std::ranges::max(launch.descriptors) }) };
            closefrom(highest + 1);
            for (int fd{ 3 }; fd < highest; ++fd) {
                if (fd != launch.executable_fd && fd != launch.errors[1] &&
                    !std::ranges::contains(launch.descriptors, fd)) {
                    close(fd);
                }
            }
        }
        [[noreturn]] void execute_child(const ChildLaunch& launch) noexcept
        {
            int code{};
            // Linux prctl has a fixed kernel ABI exposed through varargs.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0) {
                code = errno;
            }
            if (getppid() != launch.parent) {
                _exit(EXEC_FAILURE_STATUS);
            }
            close_unrelated_descriptors(launch);
            for (int descriptor : launch.descriptors) {
                // POSIX/Linux variadic ABI with the argument types required by this operation.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
                if (!code && fcntl(descriptor, F_SETFD, 0) < 0) {
                    code = errno;
                }
            }
            if (!code && launch.motor_core) {
                // open takes an optional mode only when creating a file.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
                const int input{ open("/dev/null", O_RDONLY) };
                if (input < 0 || dup2(input, STDIN_FILENO) < 0) {
                    code = errno;
                }
                if (input > STDIN_FILENO) {
                    close(input);
                }
            }
            if (!code) {
                fexecve(launch.executable_fd, launch.arguments.data(), launch.environment.data());
                code = errno;
            }
            // No allocation, C++ destruction or inherited runtime callbacks here.
            const auto data{ std::as_bytes(std::span{ &code, 1 }) };
            std::size_t sent{};
            while (sent < sizeof(code)) {
                const auto n{ write(launch.errors[1], data.data() + sent, sizeof(code) - sent) };
                if (n < 0 && errno == EINTR) {
                    continue;
                }
                if (n <= 0) {
                    break;
                }
                sent += static_cast<std::size_t>(n);
            }
            _exit(EXEC_FAILURE_STATUS);
        }
    }

    namespace
    {
        struct Acknowledgement
        {
            int code{};
            std::size_t received{};
            ssize_t count{};
            int error{};
        };
        Acknowledgement read_acknowledgement(int fd)
        {
            int code{};
            std::size_t received{};
            ssize_t count{};
            const auto deadline{ std::chrono::steady_clock::now() + STARTUP_TIMEOUT };
            for (;;) {
                pollfd ready{ .fd = fd, .events = POLLIN | POLLHUP, .revents = 0 };
                const int ready_count{ ::poll(&ready, 1, STARTUP_POLL_MS) };
                if (ready_count < 0 && errno != EINTR) {
                    count = -1;
                    break;
                }
                if (std::chrono::steady_clock::now() >= deadline) {
                    errno = ETIMEDOUT;
                    count = -1;
                    break;
                }
                if (ready_count <= 0) {
                    continue;
                }
                count = read(fd,
                             std::as_writable_bytes(std::span{ &code, 1 }).data() + received,
                             sizeof(code) - received);
                if (count < 0 && errno == EINTR) {
                    continue;
                }
                if (count > 0) {
                    received += static_cast<std::size_t>(count);
                }
                if (count <= 0 || received == sizeof(code)) {
                    break;
                }
            }
            const int read_error{ errno };
            return { .code = code, .received = received, .count = count, .error = read_error };
        }
    }
    void ControllerProcess::launch(int executable_fd,
                                   std::span<char*> arguments,
                                   const std::array<int, DESCRIPTOR_COUNT>& descriptors,
                                   CoreRole role,
                                   int peer_interrupt_fd)
    {
        if (m_launched) {
            throw std::logic_error{ "controller process is one-shot" };
        }
        constexpr std::array<const char*, DESCRIPTOR_COUNT> names{ "PROTOMATE_SIM_FD",
                                                                   "PROTOMATE_SIM_REQUEST_FD",
                                                                   "PROTOMATE_SIM_RESPONSE_FD",
                                                                   "PROTOMATE_SIM_INTERRUPT_FD",
                                                                   "PROTOMATE_SIM_ACK_FD" };
        std::array<std::string, DESCRIPTOR_COUNT> variables{};
        std::vector<char*> environment{};
        for (auto** entry{ environ }; *entry; ++entry) {
            if (!std::string_view{ *entry }.starts_with("PROTOMATE_SIM_")) {
                environment.push_back(*entry);
            }
        }
        for (unsigned i{}; i < names.size(); ++i) {
            variables[i] = std::string{ names[i] } + "=" + std::to_string(descriptors[i]);
            environment.push_back(variables[i].data());
        }
        std::vector<int> inherited{ descriptors.begin(), descriptors.end() };
        const char* role_name{ role == CoreRole::M4 ? "m4" : "m7" };
        std::string role_variable{ std::string{ "PROTOMATE_SIM_CORE=" } + role_name };
        std::string peer_variable{ "PROTOMATE_SIM_PEER_FD=" + std::to_string(peer_interrupt_fd) };
        if (role != CoreRole::Host) {
            if (peer_interrupt_fd < 0) {
                throw std::invalid_argument{ "missing peer interrupt descriptor" };
            }
            environment.push_back(role_variable.data());
            environment.push_back(peer_variable.data());
            inherited.push_back(peer_interrupt_fd);
        }
        environment.push_back(nullptr);
        std::string name{ role == CoreRole::Host ? "Application/controller"
                                                 : std::string{ "Application/" } + role_name };
        std::vector<char*> argv{ name.data() };
        argv.insert(argv.end(), arguments.begin(), arguments.end());
        argv.push_back(nullptr);
        // EOF acknowledges exec, while an errno value reports setup/exec failure.
        std::array<int, 2> errors{};
        if (pipe2(errors.data(), O_CLOEXEC) < 0) {
            throw std::system_error{ errno, std::generic_category(), "controller startup pipe" };
        }
        const auto parent{ getpid() };
        const auto child{ fork() };
        if (child < 0) {
            const int code{ errno };
            close(errors[0]);
            close(errors[1]);
            throw std::system_error{ code, std::generic_category(), "fork controller" };
        }
        if (child == 0) {
            execute_child({ .executable_fd = executable_fd,
                            .parent = parent,
                            .arguments = argv,
                            .environment = environment,
                            .descriptors = inherited,
                            .errors = errors,
                            .motor_core = role == CoreRole::M4 });
        }
        m_child = child;
        m_launched = true;
        close(errors[1]);
        const auto acknowledgement{ read_acknowledgement(errors[0]) };
        const auto code{ acknowledgement.code };
        const auto received{ acknowledgement.received };
        const auto count{ acknowledgement.count };
        const auto read_error{ acknowledgement.error };
        close(errors[0]);
        if (count < 0 || received) {
            if (count < 0) {
                finish(std::chrono::milliseconds{ 0 });
                throw std::system_error{ read_error,
                                         std::generic_category(),
                                         "controller startup acknowledgement" };
            }
            // A child stopped after writing errno must not block launch forever.
            finish(TERMINATE_GRACE);
            throw std::system_error{ received == sizeof(code) ? code : EIO,
                                     std::generic_category(),
                                     "execute embedded controller" };
        }
    }

    ControllerProcess::~ControllerProcess() { finish(); }
    std::optional<int> ControllerProcess::poll() noexcept
    {
        if (m_child <= 0) {
            return m_result;
        }
        int status{};
        pid_t result{ waitpid(m_child, &status, WNOHANG) };
        while (result < 0 && errno == EINTR) {
            result = waitpid(m_child, &status, WNOHANG);
        }
        if (result == m_child) {
            m_result = exit_status(status);
            m_child = -1;
        }
        else if (result < 0) {
            // Do not signal a PID whose ownership can no longer be established.
            m_result = 1;
            m_child = -1;
        }
        return m_result;
    }
    int ControllerProcess::finish(std::chrono::milliseconds grace) noexcept
    {
        if (m_child <= 0) {
            return m_result.value_or(0);
        }
        const auto wait{ [&](std::chrono::milliseconds duration) {
            const auto start{ std::chrono::steady_clock::now() };
            while (!poll() && std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - start) < duration) {
                std::this_thread::sleep_for(WAIT_SLICE);
            }
        } };
        wait(grace);
        if (m_child > 0) {
            kill(m_child, SIGTERM);
            wait(TERMINATE_GRACE);
        }
        if (m_child > 0) {
            kill(m_child, SIGKILL);
            int status{};
            pid_t result{ waitpid(m_child, &status, 0) };
            while (result < 0 && errno == EINTR) {
                result = waitpid(m_child, &status, 0);
            }
            m_result = result == m_child ? exit_status(status) : 1;
            m_child = -1;
        }
        return m_result.value_or(1);
    }
}
