#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <meta>
#include <optional>
#include <pneumo/meta.hpp>
#include <pneumo/units.hpp>
#include <string_view>

namespace ui::opcua::catalog
{
    using pnm::units::Units;

    // Annotations require structural types. Own the literal bytes instead of
    // embedding std::string_view, which has private non-structural members.
    template<std::size_t N>
    struct Literal
    {
        std::array<char, N> bytes{};
        std::size_t length{};
        constexpr Literal() = default;
        template<std::size_t M>
        // Preserve the complete literal extent, including its terminating NUL.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)
        consteval Literal(const char (&text)[M])
          : length{ M - 1 }
        {
            static_assert(M <= N);
            std::ranges::copy(text, bytes.begin());
        }
        constexpr operator std::string_view() const { return { bytes.data(), length }; }
        constexpr bool empty() const { return length == 0; }
        constexpr auto find(char c) const { return std::string_view(*this).find(c); }
    };
    inline constexpr std::size_t IDENTITY_BYTES{ 64 }, DESCRIPTION_BYTES{ 192 };
    using Identity = Literal<IDENTITY_BYTES>;
    using Description = Literal<DESCRIPTION_BYTES>;
    enum class Quality : std::uint8_t
    {
        Local,
        Telemetry,
        Configured,
        RobotConfigured,
        Axis1Feedback,
        Axis2Feedback,
        Axis3Feedback,
        RobotFeedback,
        CartesianFeedback,
        Motor1Feedback,
        Motor2Feedback,
        Motor3Feedback,
        ObjectFeedback // Resolved from the owning object's FEEDBACK_QUALITY during reflection.
    };
    enum class Access : std::uint8_t
    {
        ReadOnly,
        Command,
        Cleanup
    };
    struct Object
    {
        Identity id{};
        Description description{};
    };
    enum class Role : std::uint8_t
    {
        Unspecified,
        Quantity,
        Identifier,
        Count,
        Index,
        Flags
    };
    struct Variable
    {
        Identity id{};
        Description description{};
        Units unit{ Units::unitless };
        Quality quality{ Quality::Telemetry };
        Access access{ Access::ReadOnly };
        Role role{ Role::Unspecified };
        constexpr Variable(Description text, Quality q = Quality::Telemetry)
          : Variable{ Identity{}, text, Role::Unspecified, q }
        {
        }
        constexpr Variable(Identity id, Description text, Quality q = Quality::Telemetry)
          : Variable{ id, text, Role::Unspecified, q }
        {
        }
        constexpr Variable(Description text, Units units, Quality q = Quality::Telemetry)
          : Variable{ Identity{}, text, units, q }
        {
        }
        constexpr Variable(Description text, Role role, Quality q = Quality::Telemetry)
          : Variable{ Identity{}, text, role, q }
        {
        }
        constexpr Variable(Identity name,
                           Description text,
                           Units units,
                           Quality q = Quality::Telemetry,
                           Access a = Access::ReadOnly)
          : id{ name }
          , description{ text }
          , unit{ units }
          , quality{ q }
          , access{ a }
          , role{ Role::Quantity }
        {
        }
        constexpr Variable(Identity name, Description text, Role r, Quality q = Quality::Telemetry)
          : id{ name }
          , description{ text }
          , quality{ q }
          , role{ r }
        {
            if (r == Role::Quantity) {
                throw "Quantity variables require an explicit engineering unit";
            }
        }
    };
    struct Method
    {
        Identity id{};
        Description description;
        Access access{ Access::Command };
        constexpr Method(Description text, Access policy = Access::Command)
          : description{ text }
          , access{ policy }
        {
        }
        constexpr Method(Identity name, Description text, Access policy = Access::Command)
          : id{ name }
          , description{ text }
          , access{ policy }
        {
        }
    };
    struct Record
    {
        Identity id;
        bool input{};
    };
    struct Field
    {
        Description description{};
        Units unit{ Units::unitless };
        Role role{ Role::Unspecified };
        constexpr Field() = default;
        constexpr Field(Description text)
          : description{ text }
        {
        }
        constexpr Field(Description text, Units value)
          : description{ text }
          , unit{ value }
          , role{ Role::Quantity }
        {
        }
        constexpr Field(Description text, Role value)
          : description{ text }
          , role{ value }
        {
        }
    };
    struct Result
    {
        Field field;
    };
    struct Bounds
    {
        double minimum{}, maximum{};
    };

    namespace bounds
    {
        inline constexpr Bounds POSITION{ .minimum = -1e6, .maximum = 1e6 };
        inline constexpr Bounds SHAFT_POSITION{ .minimum = -1e9, .maximum = 1e9 };
        inline constexpr Bounds SIGNED_SPEED{ .minimum = -1e6, .maximum = 1e6 };
        inline constexpr Bounds SPEED{ .minimum = 0, .maximum = 1e6 };
        inline constexpr Bounds ACCELERATION{ .minimum = 0, .maximum = 1e12 };
        inline constexpr Bounds JERK{ .minimum = 0, .maximum = 1e15 };
        inline constexpr Bounds SECONDS{ .minimum = 0, .maximum = 3600 };
        inline constexpr Bounds FACTOR{ .minimum = 0, .maximum = 1 };
        inline constexpr Bounds DIRECTION{ .minimum = -1, .maximum = 1 };
        inline constexpr Bounds PERCENT{ .minimum = 0, .maximum = 100 };
    }

    template<class A>
    consteval std::optional<A> annotation(std::meta::info member)
    {
        // Local using declarations (including array element aliases) have no
        // record annotations of their own. Inspect the underlying declaration.
        member = std::meta::dealias(member);
        std::optional<A> found{};
        for (auto value : std::meta::annotations_of(member)) {
            if (std::meta::is_same_type(std::meta::remove_const(std::meta::type_of(value)), ^^A)) {
                if (found) {
                    throw "Duplicate OPC UA annotation";
                }
                found = std::meta::extract<A>(value);
            }
        }
        return found;
    }
    template<class A>
    consteval A required_annotation(std::meta::info member)
    {
        const auto value{ annotation<A>(member) };
        if (!value) {
            throw "Missing required OPC UA annotation";
        }
        return *value;
    }
    template<class T>
    consteval auto fields()
    {
        return std::define_static_array(
          std::meta::nonstatic_data_members_of(^^T, std::meta::access_context::current()));
    }
}
