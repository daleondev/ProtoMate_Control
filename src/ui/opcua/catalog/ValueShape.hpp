#pragma once
#include "Contract.hpp"
#include "Quantity.hpp"
#include "Values.hpp"
#include "common/app/State.hpp"
#include "common/motion/Motor.hpp"
#include "ui/app/services/Types.hpp"
#include <cstdint>
#include <pneumo/logging.hpp>

namespace ui::opcua::catalog
{
    enum class CoordinateKind : std::int32_t;

    // Public enum identities belong to the contract, independent of the C++ namespace.
    template<class T>
    inline constexpr std::string_view ENUM_NAME{};
    template<>
    inline constexpr std::string_view ENUM_NAME<app::State>{ "ApplicationState" };
    template<>
    inline constexpr std::string_view ENUM_NAME<services::Outcome::Phase>{ "ReceiptPhase" };
    template<>
    inline constexpr std::string_view ENUM_NAME<CoordinateKind>{ "CoordinateKind" };
    template<>
    inline constexpr std::string_view ENUM_NAME<::motion::Family>{ "MotionFamily" };
    template<>
    inline constexpr std::string_view ENUM_NAME<::motion::MotorBuffer>{ "MotorBuffer" };
    template<>
    inline constexpr std::string_view ENUM_NAME<services::Severity>{ "Severity" };
    template<>
    inline constexpr std::string_view ENUM_NAME<pnm::log::Level>{ "ReportLevel" };

    enum class Scalar : std::uint8_t
    {
        Boolean,
        Int32,
        UInt32,
        UInt64,
        Double,
        String,
        Enumeration,
        Structure
    };

    struct ValueShape
    {
        Scalar scalar{};
        bool string{}, array{}, bounded{};
        std::uint32_t maximum{};
        constexpr std::int32_t rank() const { return array ? 1 : -1; }
        constexpr std::uint32_t dimension() const { return bounded ? 0 : maximum; }
    };

    template<class T>
    consteval bool quantity_value()
    {
        if constexpr (Array<T>::value) {
            return pnm::units::IsQuantity<typename Array<T>::Element>;
        }
        else {
            return pnm::units::IsQuantity<T>;
        }
    }
    template<class T>
    consteval Units value_unit()
    {
        if constexpr (pnm::units::IsQuantity<T>) {
            return default_wire_unit<T>();
        }
        else if constexpr (Array<T>::value) {
            return value_unit<typename Array<T>::Element>();
        }
        else {
            return Units::unitless;
        }
    }

    template<class T>
    constexpr Field metadata_for(Field metadata)
    {
        if constexpr (quantity_value<T>()) {
            if (metadata.role == Role::Unspecified) {
                metadata.role = Role::Quantity;
                metadata.unit = value_unit<T>();
            }
        }
        return metadata;
    }

    template<std::meta::info Member>
    consteval Field field_metadata()
    {
        using T = typename[:std::meta::type_of(Member):];
        return metadata_for<T>(required_annotation<Field>(Member));
    }
    template<std::meta::info Member>
    struct ExportedField
    {
        using Value = typename[:std::meta::type_of(Member):];
        static constexpr auto NAME{ std::meta::identifier_of(Member) };
        static constexpr auto METADATA{ field_metadata<Member>() };
        static constexpr auto BOUNDS{ annotation<Bounds>(Member) };
    };
    template<class T>
    consteval ValueShape value_shape()
    {
        if constexpr (Array<T>::value) {
            using Element = typename Array<T>::Element;
            static_assert(Array<T>::EXTENT > 0 && Array<T>::EXTENT <= UINT32_MAX);
            if constexpr (std::same_as<Element, char>) {
                static_assert(!Array<T>::BOUNDED, "Export strings as fixed-capacity character buffers");
                return { .scalar = Scalar::String, .string = true, .maximum = Array<T>::EXTENT - 1 };
            }
            else {
                constexpr auto element{ value_shape<Element>() };
                static_assert(!element.array, "Nested arrays require an explicit record");
                return { .scalar = element.scalar,
                         .array = true,
                         .bounded = Array<T>::BOUNDED,
                         .maximum = Array<T>::EXTENT };
            }
        }
        else if constexpr (pnm::units::IsQuantity<T> || std::same_as<T, double>) {
            return { .scalar = Scalar::Double };
        }
        else if constexpr (std::same_as<T, bool>) {
            return { .scalar = Scalar::Boolean };
        }
        else if constexpr (std::same_as<T, std::uint32_t>) {
            return { .scalar = Scalar::UInt32 };
        }
        else if constexpr (std::same_as<T, std::uint64_t>) {
            return { .scalar = Scalar::UInt64 };
        }
        else if constexpr (std::same_as<T, std::int32_t>) {
            return { .scalar = Scalar::Int32 };
        }
        else if constexpr (std::is_enum_v<T>) {
            static_assert(!ENUM_NAME<T>.empty(), "Exported enums require a stable public identity");
            return { .scalar = Scalar::Enumeration };
        }
        else if constexpr (annotation<Record>(^^T).has_value()) {
            return { .scalar = Scalar::Structure };
        }
        else {
            static_assert(false, "Unsupported OPC UA type");
        }
    }
    template<class T>
    consteval const char* public_type_id()
    {
        if constexpr (std::is_enum_v<T>) {
            return std::define_static_string(node_path("Types/Enums", ENUM_NAME<T>));
        }
        else {
            return std::define_static_string(node_path("Types", required_annotation<Record>(^^T).id));
        }
    }

}
