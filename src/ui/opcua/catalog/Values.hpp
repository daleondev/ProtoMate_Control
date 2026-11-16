#pragma once
#include "Annotations.hpp"
#include <array>
#include <cstdint>

namespace ui::opcua::catalog
{
    // Native quantity storage, explicit public unit. UA still encodes a Double.
    template<Units U>
    class Measure
    {
        using Traits = pnm::units::UnitTraits<U>;
        using Quantity = typename Traits::Quantity;
        using Unit = typename Traits::Type;
        Quantity m_quantity{};

      public:
        static constexpr Units UNIT{ U };
        constexpr Measure() = default;
        constexpr Measure(double value)
          : m_quantity{ Quantity::template create<Unit>(value) }
        {
        }
        constexpr double value() const { return m_quantity.template get<Unit>(); }
        constexpr operator double() const { return value(); }
        constexpr Measure& operator=(double value)
        {
            m_quantity = Quantity::template create<Unit>(value);
            return *this;
        }
    };
    template<class T>
    struct IsMeasure : std::false_type
    {
    };
    template<Units U>
    struct IsMeasure<Measure<U>> : std::true_type
    {
    };

    template<class T, std::size_t N>
    struct BoundedSequence
    {
        std::array<T, N> values{};
        std::size_t count{};
        constexpr std::size_t size() const { return count; }
        constexpr auto* data() { return values.data(); }
        constexpr const auto* data() const { return values.data(); }
        constexpr auto& operator[](std::size_t i) { return values[i]; }
        constexpr const auto& operator[](std::size_t i) const { return values[i]; }
        constexpr auto begin() { return values.begin(); }
        constexpr auto begin() const { return values.begin(); }
        constexpr auto end() { return values.begin() + count; }
        constexpr auto end() const { return values.begin() + count; }
    };
    template<class T>
    struct Array : std::false_type
    {
    };
    template<class T, std::size_t N>
    struct Array<std::array<T, N>> : std::true_type
    {
        using Element = T;
        static constexpr std::size_t extent{ N };
        static constexpr bool bounded{ false };
    };
    template<class T, std::size_t N>
    struct Array<BoundedSequence<T, N>> : std::true_type
    {
        using Element = T;
        static constexpr std::size_t extent{ N };
        static constexpr bool bounded{ true };
    };

    struct[[= Record{ "JointPosition" }]] JointPosition
    {
        [[ = Field{ "Axis 1 rotary coordinate", Units::deg }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::deg>
          axis1{};
        [[ = Field{ "Axis 2 rotary coordinate", Units::deg }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::deg>
          axis2{};
        [[ = Field{ "Axis 3 linear coordinate", Units::mm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::mm>
          axis3{};
        constexpr std::array<double, 3> values() const { return { axis1, axis2, axis3 }; }
        constexpr JointPosition& operator=(const std::array<double, 3>& v)
        {
            axis1 = v[0];
            axis2 = v[1];
            axis3 = v[2];
            return *this;
        }
    };
    struct[[= Record{ "CartesianPosition" }]] CartesianPosition
    {
        [[ = Field{ "Work-frame X coordinate", Units::mm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::mm> x{};
        [[ = Field{ "Work-frame Y coordinate", Units::mm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::mm> y{};
        [[ = Field{ "Work-frame Z coordinate", Units::mm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::mm> z{};
        constexpr std::array<double, 3> values() const { return { x, y, z }; }
        constexpr CartesianPosition& operator=(const std::array<double, 3>& v)
        {
            x = v[0];
            y = v[1];
            z = v[2];
            return *this;
        }
    };
    template<Units Rotary, Units Linear>
    struct[[= Record{ Rotary == Units::deg_s    ? Identity{ "JointVelocity" }
                      : Rotary == Units::deg_s2 ? Identity{ "JointAcceleration" }
                                                : Identity{ "JointJerk" } }]] JointDynamics
    {
        [[= Field{ "Axis 1 dynamics", Rotary }]] Measure<Rotary> axis1{};
        [[= Field{ "Axis 2 dynamics", Rotary }]] Measure<Rotary> axis2{};
        [[= Field{ "Axis 3 dynamics", Linear }]] Measure<Linear> axis3{};
        constexpr JointDynamics& operator=(const std::array<double, 3>& v)
        {
            axis1 = v[0];
            axis2 = v[1];
            axis3 = v[2];
            return *this;
        }
    };
    using JointVelocity = JointDynamics<Units::deg_s, Units::mm_s>;
    using JointAcceleration = JointDynamics<Units::deg_s2, Units::mm_s2>;
    using JointJerk = JointDynamics<Units::deg_s3, Units::mm_s3>;

}
