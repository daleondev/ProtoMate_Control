#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Contract.hpp"

namespace ui::opcua::catalog
{
    struct Capabilities
    {
        [[= Variable{ "Version of the frozen node-ID manifest",
                      Units::unitless,
                      Quality::Local }]] services::Text<32>
          model_version{ [] {
            services::Text<32> value{};
            static_assert(MODEL_VERSION.size() < value.size());
            std::copy(MODEL_VERSION.begin(), MODEL_VERSION.end(), value.begin());
            return value;
        }() };
        [[= Variable{ "Program execution is unavailable", Units::unitless, Quality::Local }]] bool programs{};
        [[= Variable{ "Saved-position management is unavailable",
                      Units::unitless,
                      Quality::Local }]] bool presets{};
        [[= Variable{ "MinimumSamplingInterval",
                      "Minimum supported sampling interval",
                      Units::ms,
                      Quality::Local }]] std::uint32_t minimum_sampling{ opcua::limits::MIN_SAMPLING_INTERVAL.count() };
        [[= Variable{ "MaximumSessions",
                      "Active session capacity",
                      Role::Count,
                      Quality::Local }]] std::uint32_t sessions{ opcua::limits::MAX_SESSIONS };
        [[= Variable{ "ResourceLimits",
                      "Named resource capacities and supervision intervals",
                      Units::unitless,
                      Quality::Local }]] ResourceLimits limits{};
    };
}
