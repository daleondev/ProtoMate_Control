#pragma once
#include "Contract.hpp"
#include "modules/Axes.hpp"
#include "modules/Capabilities.hpp"
#include "modules/Diagnostics.hpp"
#include "modules/IO.hpp"
#include "modules/Jobs.hpp"
#include "modules/Messages.hpp"
#include "modules/Motors.hpp"
#include "modules/Planning.hpp"
#include "modules/Robot.hpp"
#include "modules/Settings.hpp"
#include "modules/System.hpp"

namespace ui::opcua::catalog
{
    struct Model
    {
        [[= Object{}]] System system;
        [[= Object{}]] Axes axes;
        [[= Object{}]] Robot robot;
        [[= Object{}]] Motors motors;
        [[= Object{}]] Planning planning;
        [[= Object{}]] Jobs jobs;
        [[= Object{ .id = "IO" }]] IO io;
        [[= Object{}]] Messages messages;
        [[= Object{}]] Settings settings;
        [[= Object{}]] Diagnostics diagnostics;
        [[= Object{}]] Capabilities capabilities;
        void update(const services::Snapshot& state);
    };
}
