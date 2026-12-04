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
