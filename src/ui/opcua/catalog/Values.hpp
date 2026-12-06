#pragma once
#include "Annotations.hpp"
#include "Quantity.hpp"
#include <array>
#include <cstdint>

namespace ui::opcua::catalog
{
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
        static constexpr std::size_t EXTENT{ N };
        static constexpr bool BOUNDED{ false };
    };
    template<class T, std::size_t N>
    struct Array<BoundedSequence<T, N>> : std::true_type
    {
        using Element = T;
        static constexpr std::size_t EXTENT{ N };
        static constexpr bool BOUNDED{ true };
    };

    struct[[= Record{ .id = "JointPosition" }]] JointPosition
    {
        [[ = Field{ "Axis 1 rotary coordinate" }, = bounds::POSITION ]] pnm::units::Angle axis1{};
        [[ = Field{ "Axis 2 rotary coordinate" }, = bounds::POSITION ]] pnm::units::Angle axis2{};
        [[ = Field{ "Axis 3 linear coordinate" }, = bounds::POSITION ]] pnm::units::Distance axis3{};

        static constexpr JointPosition fromSI(const std::array<double, 3>& values)
        {
            return { .axis1 = from_wire<Units::rad>(values[0]),
                     .axis2 = from_wire<Units::rad>(values[1]),
                     .axis3 = from_wire<Units::m>(values[2]) };
        }
        static constexpr JointPosition fromWire(const std::array<double, 3>& values)
        {
            return { .axis1 = from_wire<Units::deg>(values[0]),
                     .axis2 = from_wire<Units::deg>(values[1]),
                     .axis3 = from_wire<Units::mm>(values[2]) };
        }
        constexpr std::array<double, 3> values() const
        {
            return { to_wire<Units::deg>(axis1), to_wire<Units::deg>(axis2), to_wire<Units::mm>(axis3) };
        }
    };
    struct[[= Record{ .id = "CartesianPosition" }]] CartesianPosition
    {
        [[ = Field{ "Work-frame X coordinate" }, = bounds::POSITION ]] pnm::units::Distance x{};
        [[ = Field{ "Work-frame Y coordinate" }, = bounds::POSITION ]] pnm::units::Distance y{};
        [[ = Field{ "Work-frame Z coordinate" }, = bounds::POSITION ]] pnm::units::Distance z{};

        static constexpr CartesianPosition fromWire(const std::array<double, 3>& values)
        {
            return { .x = from_wire<Units::mm>(values[0]),
                     .y = from_wire<Units::mm>(values[1]),
                     .z = from_wire<Units::mm>(values[2]) };
        }
        constexpr std::array<double, 3> values() const
        {
            return { to_wire<Units::mm>(x), to_wire<Units::mm>(y), to_wire<Units::mm>(z) };
        }
    };
    template<class Rotary>
    consteval Identity joint_dynamics_id()
    {
        if constexpr (std::same_as<Rotary, pnm::units::AngularVelocity>) {
            return "JointVelocity";
        }
        else if constexpr (std::same_as<Rotary, pnm::units::AngularAcceleration>) {
            return "JointAcceleration";
        }
        else {
            static_assert(std::same_as<Rotary, pnm::units::AngularJerk>);
            return "JointJerk";
        }
    }
    template<class Rotary, class Linear>
    struct[[= Record{ .id = joint_dynamics_id<Rotary>() }]] JointDynamics
    {
        [[= Field{ "Axis 1 dynamics" }]] Rotary axis1{};
        [[= Field{ "Axis 2 dynamics" }]] Rotary axis2{};
        [[= Field{ "Axis 3 dynamics" }]] Linear axis3{};

        static constexpr JointDynamics fromWire(const std::array<double, 3>& values)
        {
            return { .axis1 = from_wire<default_wire_unit<Rotary>()>(values[0]),
                     .axis2 = from_wire<default_wire_unit<Rotary>()>(values[1]),
                     .axis3 = from_wire<default_wire_unit<Linear>()>(values[2]) };
        }
    };
    using JointVelocity = JointDynamics<pnm::units::AngularVelocity, pnm::units::Velocity>;
    using JointAcceleration = JointDynamics<pnm::units::AngularAcceleration, pnm::units::Acceleration>;
    using JointJerk = JointDynamics<pnm::units::AngularJerk, pnm::units::Jerk>;
}
