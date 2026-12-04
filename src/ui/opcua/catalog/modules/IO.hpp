#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct IO
    {
        [[= Variable{ "ReferenceSwitches",
                      "Active reference/hard-limit inputs, ordered M1–M3" }]] std::array<bool, 3>
          reference{};
        [[= Variable{ "DriverFaults", "Reported/latched driver faults, ordered M1–M3" }]] std::array<bool, 3>
          faults{};
        [[= Variable{ "DriverWarnings", "Reported driver warnings, ordered M1–M3" }]] std::array<bool, 3>
          warnings{};
        [[= Variable{ "DriverReady", "Reported readiness, not proof of energization" }]] std::array<bool, 3>
          ready{};
        [[= Variable{ "EnableCommand",
                      "Commanded shared enable; not independent power feedback" }]] bool enabled{};
    };
}
