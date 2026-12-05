#include "runtime/libc/filesystem.hpp"
#include "simulation/Client.hpp"
#include "tests/MotionSettingsFixture.hpp"
#include "ui/file_io.hpp"
#include <cstdio>
#include <iostream>

bool report_archive_probe(std::string_view action);

namespace
{
    bool commissioning_file(std::string_view action)
    {
        std::error_code error{};
        if (std::filesystem::exists("/flash/motion.toml", error) || error) {
            return false;
        }
        constexpr const char* path{ "/flash/robot.toml" };
        if (action == "profile-edit") {
            return ui::write_text_file(path, "installer-draft") == 0;
        }
        const auto text{ ui::read_text_file(path, ui::config::MAX_PROFILE_BYTES) };
        return text && (std::cout << *text);
    }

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
            std::error_code error{};
            std::filesystem::rename("/flash/motion.toml", "/flash/motion.tmp", error);
            return !error;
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
    if (argc == 2 && std::string_view{ argv[1] }.starts_with("profile-")) {
        return commissioning_file(argv[1]) ? 0 : 9;
    }
    if (argc == 2 && std::string_view{ argv[1] }.starts_with("reports-")) {
        return report_archive_probe(argv[1]) ? 0 : 8;
    }
    constexpr std::string_view DATA{ "native raw hardware - production FileX/LevelX" };
    for (const auto* path : { "/flash/simulation.txt", "/sd/simulation.txt" }) {
        const bool write{ argc > 1 && std::string_view{ argv[1] } == "write" };
        if (write) {
            if (ui::write_text_file(path, DATA) != 0)
                return 4;
        }
        else if (ui::read_text_file(path, DATA.size()) != DATA) {
            return 5;
        }
    }
    if (argc != 2 || !motion_settings(argv[1]))
        return 7;
    std::puts("PASS: native raw media and motion tuning through production FileX/LevelX");
    return 0;
}
