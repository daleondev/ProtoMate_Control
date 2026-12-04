#pragma once
#include "Quantity.hpp"
#include "Values.hpp"
#include "common/app/State.hpp"
#include "common/motion/Motor.hpp"
#include "ui/app/services/Types.hpp"
#include <cstdint>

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
    inline constexpr std::string_view ENUM_NAME<::motion::MotorBuffer>{ "MotorBuffer" };
    template<>
    inline constexpr std::string_view ENUM_NAME<services::Severity>{ "Severity" };

    enum class Scalar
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
        Scalar scalar;
        bool string{}, array{}, bounded{};
        std::uint32_t maximum{};
        constexpr std::int32_t rank() const { return array ? 1 : -1; }
        constexpr std::uint32_t dimension() const { return bounded ? 0 : maximum; }
    };

    template<class T>
    consteval bool quantity_value()
    {
        if constexpr (Array<T>::value)
            return pnm::units::IsQuantity<typename Array<T>::Element>;
        else
            return pnm::units::IsQuantity<T>;
    }
    template<class T>
    consteval Units value_unit()
    {
        if constexpr (pnm::units::IsQuantity<T>)
            return default_wire_unit<T>();
        else if constexpr (Array<T>::value)
            return value_unit<typename Array<T>::Element>();
        else
            return Units::unitless;
    }

    template<class T, class Annotation>
    constexpr Annotation metadata_for(Annotation metadata)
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
        return metadata_for<T>(*annotation<Field>(Member));
    }
    template<class T>
    consteval ValueShape value_shape()
    {
        if constexpr (Array<T>::value) {
            using Element = typename Array<T>::Element;
            static_assert(Array<T>::extent > 0 && Array<T>::extent <= UINT32_MAX);
            if constexpr (std::same_as<Element, char>) {
                static_assert(!Array<T>::bounded, "Export strings as fixed-capacity character buffers");
                return { Scalar::String, true, false, false, Array<T>::extent - 1 };
            }
            else {
                constexpr auto element = value_shape<Element>();
                static_assert(!element.array, "Nested arrays require an explicit record");
                return { element.scalar, false, true, Array<T>::bounded, Array<T>::extent };
            }
        }
        else if constexpr (pnm::units::IsQuantity<T> || std::same_as<T, double>)
            return { Scalar::Double };
        else if constexpr (std::same_as<T, bool>)
            return { Scalar::Boolean };
        else if constexpr (std::same_as<T, std::uint32_t>)
            return { Scalar::UInt32 };
        else if constexpr (std::same_as<T, std::uint64_t>)
            return { Scalar::UInt64 };
        else if constexpr (std::same_as<T, std::int32_t>)
            return { Scalar::Int32 };
        else if constexpr (std::is_enum_v<T>) {
            static_assert(!ENUM_NAME<T>.empty(), "Exported enums require a stable public identity");
            return { Scalar::Enumeration };
        }
        else if constexpr (annotation<Record>(^^T).has_value())
            return { Scalar::Structure };
        else
            static_assert(false, "Unsupported OPC UA type");
    }
    template<class T>
    consteval const char* public_type_id()
    {
        if constexpr (std::is_enum_v<T>)
            return std::define_static_string("Types/Enums/" + std::string(ENUM_NAME<T>));
        else
            return std::define_static_string("Types/" + std::string(annotation<Record>(^^T)->id));
    }

}
