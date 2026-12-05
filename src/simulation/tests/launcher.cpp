#include "../Session.hpp"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <string_view>
#include <thread>
#include <unistd.h>
int main(int argc, char** argv)
try {
    if (argc != 4 && argc != 5)
        return 2;
    unsigned delay_ms{};
    if (argc == 5) {
        const std::string_view value{ argv[4] };
        const auto result{ std::from_chars(value.data(), value.data() + value.size(), delay_ms) };
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
            return 2;
    }
    const int image{ open(argv[1], O_RDONLY | O_CLOEXEC) };
    if (image < 0)
        return 3;
    simulation::Session session{ { .media_directory = argv[2] } };
    try {
        if (std::string_view{ argv[3] } == "intercore") {
            session.launch(image, image, { argv + 3, 1 });
        }
        else {
            session.launch(image, { argv + 3, 1 });
        }
    } catch (...) {
        close(image);
        throw;
    }
    close(image);
    std::this_thread::sleep_for(std::chrono::milliseconds{ delay_ms });
    session.start();
    while (session.running())
        std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
    return session.childStatus();
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
