#include "runtime/libc/filesystem.hpp"
#include "simulation/Client.hpp"
#include "tests/MotionSettingsFixture.hpp"
#include <array>
#include <cstdio>
#include <fcntl.h>
#include <string_view>
extern "C" int _open(const char*, int, ...);
extern "C" int _close(int);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" int _fsync(int);
extern "C" int _rename(const char*, const char*);

bool report_archive_probe(std::string_view action);

namespace
{
    bool motion_settings(std::string_view action)
    {
        using namespace pnm::units::literals;
        ui::config::MotionSettingsStore store;
        const auto initial{ motion_settings_fixture::load(store) };
        if (!initial->profile) {
            std::fprintf(stderr, "%s\n", initial->status.c_str());
            return false;
        }
        if (action == "write") {
            auto settings{ initial->tuning };
            for (const auto timeout : { 22_s, 25_s }) {
                settings.reference[0].timeout = timeout;
                const auto saved{ store.save(store.current()->revision, settings) };
                if (!saved) {
                    std::fprintf(stderr, "%s\n", saved.error().c_str());
                    return false;
                }
            }
            return true;
        }
        if (action == "interrupt") {
            return _rename("/flash/motion.toml", "/flash/motion.tmp") == 0;
        }
        if (action == "recover") {
            return initial->status.starts_with("Recovered") && initial->tuning.reference[0].timeout == 22_s;
        }
        return action == "read" && initial->tuning.reference[0].timeout == 25_s;
    }
}
int main(int argc, char** argv)
{
    if (!simulation::client::connected())
        return 1;
    runtime_filex_initialize();
    if (!runtime::filex::initialized())
        return 2;
    if (argc == 2 && std::string_view{ argv[1] }.starts_with("reports-")) {
        return report_archive_probe(argv[1]) ? 0 : 8;
    }
    constexpr std::string_view DATA{ "native raw hardware - production FileX/LevelX" };
    for (const auto* path : { "/flash/simulation.txt", "/sd/simulation.txt" }) {
        const bool write{ argc > 1 && std::string_view{ argv[1] } == "write" };
        const int fd{ _open(path, write ? (O_WRONLY | O_CREAT | O_TRUNC) : O_RDONLY, 0600) };
        if (fd < 0)
            return 3;
        if (write) {
            if (_write(fd, DATA.data(), static_cast<int>(DATA.size())) != DATA.size() || _fsync(fd))
                return 4;
        }
        else {
            std::array<char, 128> data{};
            const auto size{ _read(fd, data.data(), data.size()) };
            if (size < 0 || std::string_view{ data.data(), static_cast<std::size_t>(size) } != DATA)
                return 5;
        }
        if (_close(fd))
            return 6;
    }
    if (argc != 2 || !motion_settings(argv[1]))
        return 7;
    std::puts("PASS: native raw media and motion tuning through production FileX/LevelX");
    return 0;
}
