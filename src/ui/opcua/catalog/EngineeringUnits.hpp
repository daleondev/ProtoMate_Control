#pragma once

#include "UaText.hpp"
#include <algorithm>
#include <array>
#include <open62541/types_generated.h>
#include <pneumo/units.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace ui::opcua::catalog
{
    // OPC UA Part 8, Syntax Reference URI for case-sensitive UCUM expressions.
    inline constexpr const char* UCUM_UNIT_NAMESPACE{ "https://ucum.org" };

    struct EngineeringUnit
    {
        pnm::units::Units unit;
        std::string_view namespace_uri;
        std::string_view id;
        std::string_view symbol;
        std::string_view description;
    };

    namespace util
    {
        template<pnm::units::Units Unit>
        consteval EngineeringUnit engineering_unit_descriptor()
        {
            using Traits = pnm::units::UnitTraits<Unit>;
            using Type = Traits::Type;
            constexpr auto code{ pnm::units::ucumCode(Unit).value_or(std::string_view{}) };
            static_assert(!code.empty(), "Missing pneumo UCUM expression");
            static_assert(Type::UCUM_CODE == code);
            const auto* const description{ std::define_static_string(
              std::string(std::meta::identifier_of(std::meta::dealias(^^typename Traits::Quantity))) +
              " in " + std::string(pnm::meta::enumeration::enumerator_name<Unit>())) };
            return { Unit, UCUM_UNIT_NAMESPACE, code, Type::SUFFIX, description };
        }

        consteval auto engineering_units()
        {
            constexpr auto units{ pnm::meta::enumeration::enumerators<pnm::units::Units>() };
            return [units]<std::size_t... Index>(std::index_sequence<Index...>) {
                return std::array{ engineering_unit_descriptor<units[Index]>()... };
            }(std::make_index_sequence<units.size()>{});
        }
    }

    // Entirely reflected. Runtime.hpp retains only entries reached by the model.
    inline constexpr auto ENGINEERING_UNITS{ util::engineering_units() };

    constexpr const EngineeringUnit& engineering_unit_definition(
      pnm::units::Units unit,
      std::span<const EngineeringUnit> definitions = ENGINEERING_UNITS)
    {
        for (const auto& entry : definitions) {
            if (entry.unit == unit) {
                return entry;
            }
        }
        throw std::invalid_argument("Unknown pneumo engineering unit");
    }

    constexpr std::string_view unit_name(pnm::units::Units unit)
    {
        // The default annotation means no EngineeringUnits property, as before.
        return unit == pnm::units::Units::unitless ? "" : engineering_unit_definition(unit).symbol;
    }

    // Non-owning view of static strings. Pass to open62541's copying APIs;
    // never UA_EUInformation_clear/delete this borrowed value.
    inline UA_EUInformation engineering_unit(pnm::units::Units unit,
                                             std::span<const EngineeringUnit> definitions = ENGINEERING_UNITS)
    {
        const auto& definition{ engineering_unit_definition(unit, definitions) };
        return { ua_string(definition.namespace_uri),
                 -1, // UCUM has string identities, not OPC UA numeric unit IDs.
                 ua_text(definition.symbol),
                 ua_text(definition.description) };
    }
}
