#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct Settings
    {
        [[= Method{ "Cached mechanical configuration and calibration; unavailable when unconfigured",
                    Access::ReadOnly }]] static Configuration readConfiguration(Call& call)
        {
            return call.configuration();
        }
        [[= Method{ "Read active commissioning identity, operator tuning and effective editing limits",
                    Access::ReadOnly }]] static MotionSettings readMotionSettings(Call& call)
        {
            return call.motionSettings();
        }
        [[= Method{ "Queue validated changes to motion.toml for this revision; GetOperation reports the "
                    "durable result" }]] static Receipt
          saveMotionSettings(CommandCall& call,
                             [[= Field{ "Revision returned by ReadMotionSettings",
                                        Role::Identifier }]] std::uint64_t revision,
                             [[= Field{ "Complete operator tuning draft" }]] MotionTuning tuning)
        {
            return call.saveMotionSettings(revision, tuning);
        }
        [[= Method{
          "Enqueue display brightness 0–100 percent; readback reports applied "
          "value" }]] static Receipt setBrightness(CommandCall& call,
                                                   [[
                                                       = Field{ "Backlight brightness", Units::percent },
                                                       = bounds::PERCENT
                                                   ]] std::uint32_t percent)
        {
            return call.submit({ .kind = services::Kind::Brightness, .position = { double(percent) } });
        }
        [[= Variable{ "Brightness",
                      "Applied backlight percentage",
                      Units::percent,
                      Quality::Local }]] std::uint32_t level{};
    };
}
