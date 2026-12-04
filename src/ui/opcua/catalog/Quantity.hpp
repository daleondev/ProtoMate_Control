#pragma once
#include <array>
#include <pneumo/units.hpp>

namespace ui::opcua::catalog
{
    // One public unit for each physical dimension. The catalog explicitly annotates
    // exceptions such as raw motor rpm, elapsed milliseconds, or a percentage.
    template<pnm::units::IsQuantity Q>
    consteval pnm::units::Units default_wire_unit()
    {
        using enum pnm::units::Units;
        template for (constexpr auto unit :
                      std::array{ deg, mm, deg_s, mm_s, deg_s2, mm_s2, deg_s3, mm_s3, mm_rev })
        {
            if constexpr (std::same_as<Q, typename pnm::units::UnitTraits<unit>::Quantity>) {
                return unit;
            }
        }
        template for (constexpr auto unit : pnm::meta::enumeration::enumerators<pnm::units::Units>())
        {
            using Traits = pnm::units::UnitTraits<unit>;
            if constexpr (std::same_as<Q, typename Traits::Quantity> && Traits::Type::IS_BASE) {
                return unit;
            }
        }
        throw "No public unit for this dimension";
    }

    template<pnm::units::Units Unit>
    constexpr auto from_wire(double number)
    {
        using Traits = pnm::units::UnitTraits<Unit>;
        return Traits::Quantity::template create<typename Traits::Type>(number);
    }
    template<pnm::units::Units Unit>
    constexpr double to_wire(const typename pnm::units::UnitTraits<Unit>::Quantity& value)
    {
        return value.template get<typename pnm::units::UnitTraits<Unit>::Type>();
    }
    template<pnm::units::Units Unit, std::size_t N>
    constexpr auto from_wire(const std::array<double, N>& numbers)
    {
        std::array<typename pnm::units::UnitTraits<Unit>::Quantity, N> values{};
        for (std::size_t i{}; i < N; ++i) {
            values[i] = from_wire<Unit>(numbers[i]);
        }
        return values;
    }
    template<pnm::units::Units Unit, std::size_t N>
    constexpr auto to_wire(const std::array<typename pnm::units::UnitTraits<Unit>::Quantity, N>& values)
    {
        std::array<double, N> numbers{};
        for (std::size_t i{}; i < N; ++i) {
            numbers[i] = to_wire<Unit>(values[i]);
        }
        return numbers;
    }
}
