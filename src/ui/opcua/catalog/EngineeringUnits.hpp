#pragma once

#include <algorithm>
#include <array>
#include <open62541/types_generated.h>
#include <optional>
#include <pneumo/units.hpp>
#include <span>
#include <stdexcept>
#include <string_view>

namespace ui::opcua::catalog
{
    inline constexpr std::string_view UNECE_UNIT_NAMESPACE{
        "http://www.opcfoundation.org/UA/units/un/cefact"
    };
    inline constexpr std::string_view PROJECT_UNIT_NAMESPACE{ "urn:protomate:units" };

    struct EngineeringUnit
    {
        pnm::units::Units unit;
        std::string_view namespace_uri;
        UA_Int32 id;
        std::string_view symbol;
        std::string_view description;
    };

    namespace util
    {
        template<pnm::units::IsQuantity Quantity, pnm::units::Units Unit>
        consteval EngineeringUnit unit(std::string_view description,
                                       std::optional<UA_Int32> projectId = std::nullopt)
        {
            constexpr auto index{ [] consteval {
                constexpr auto names{ Quantity::UnitsMeta::NESTED_TYPE_NAMES };
                const auto name{ pnm::meta::enumeration::enumerator_name(Unit) };
                return static_cast<std::size_t>(std::ranges::find(names, name) - names.begin());
            }() };
            static_assert(index < Quantity::UnitsMeta::numNestedTypes(), "Unit does not belong to quantity");
            using Type = pnm::meta::tuple::type_t<index, typename Quantity::UnitsMeta::NestedTypes>;
            constexpr auto code{ pnm::units::commonCode(Unit) };
            static_assert(Type::COMMON_CODE == code.value_or(""));
            UA_Int32 id{};
            if constexpr (code.has_value()) {
                static_assert(!code->empty() && code->size() <= 3, "Invalid UNECE common code");
                if (projectId)
                    throw "A standard unit must not have a project ID";
                for (const unsigned char character : *code)
                    id = id * 256 + character;
            }
            else {
                if (!projectId || *projectId < 1000)
                    throw "Unmapped unit requires a permanent project ID";
                id = *projectId;
            }
            // The compile-time string has static storage: no runtime string
            // construction, allocation or dangling views in EUInformation.
            const auto symbol{ std::define_static_string(Quantity::template suffix<Type>()) };
            return { Unit, code ? UNECE_UNIT_NAMESPACE : PROJECT_UNIT_NAMESPACE, id, symbol, description };
        }
    }

    // Pneumo owns common codes and suffixes. Only descriptions and stable
    // ProtoMate fallback IDs remain here. Never derive IDs from enum ordinals.
    // Custom ID 1007 (deg_s2) is retired now that pneumo provides its UNECE code.
    inline constexpr auto ENGINEERING_UNITS = std::array{
        util::unit<pnm::units::Unitless, pnm::units::Units::unitless>("one"),
        util::unit<pnm::units::Ratio, pnm::units::Units::fraction>("one"),
        util::unit<pnm::units::Ratio, pnm::units::Units::percent>("percent"),
        util::unit<pnm::units::Distance, pnm::units::Units::nm>("nanometre"),
        util::unit<pnm::units::Distance, pnm::units::Units::um>("micrometre (micron)"),
        util::unit<pnm::units::Distance, pnm::units::Units::mm>("millimetre"),
        util::unit<pnm::units::Distance, pnm::units::Units::cm>("centimetre"),
        util::unit<pnm::units::Distance, pnm::units::Units::dm>("decimetre"),
        util::unit<pnm::units::Distance, pnm::units::Units::m>("metre"),
        util::unit<pnm::units::Distance, pnm::units::Units::km>("kilometre"),
        util::unit<pnm::units::Area, pnm::units::Units::mm2>("square millimetre"),
        util::unit<pnm::units::Area, pnm::units::Units::cm2>("square centimetre"),
        util::unit<pnm::units::Area, pnm::units::Units::dm2>("square decimetre"),
        util::unit<pnm::units::Area, pnm::units::Units::m2>("square metre"),
        util::unit<pnm::units::Area, pnm::units::Units::km2>("square kilometre"),
        util::unit<pnm::units::Time, pnm::units::Units::ns>("nanosecond"),
        util::unit<pnm::units::Time, pnm::units::Units::us>("microsecond"),
        util::unit<pnm::units::Time, pnm::units::Units::ms>("millisecond"),
        util::unit<pnm::units::Time, pnm::units::Units::s>("second [unit of time]"),
        util::unit<pnm::units::Time, pnm::units::Units::min>("minute [unit of time]"),
        util::unit<pnm::units::Time, pnm::units::Units::h>("hour"),
        util::unit<pnm::units::ByteSize, pnm::units::Units::bytes>("byte"),
        util::unit<pnm::units::ByteSize, pnm::units::Units::KB>("kibibyte"),
        util::unit<pnm::units::ByteSize, pnm::units::Units::MB>("mebibyte"),
        util::unit<pnm::units::ByteSize, pnm::units::Units::GB>("gibibyte"),
        util::unit<pnm::units::Mass, pnm::units::Units::mg>("milligram"),
        util::unit<pnm::units::Mass, pnm::units::Units::g>("gram"),
        util::unit<pnm::units::Mass, pnm::units::Units::kg>("kilogram"),
        util::unit<pnm::units::Mass, pnm::units::Units::t>("tonne (metric ton)"),
        util::unit<pnm::units::Temperature, pnm::units::Units::C>("degree Celsius"),
        util::unit<pnm::units::Temperature, pnm::units::Units::K>("kelvin"),
        util::unit<pnm::units::Temperature, pnm::units::Units::F>("degree Fahrenheit"),
        util::unit<pnm::units::Current, pnm::units::Units::uA>("microampere"),
        util::unit<pnm::units::Current, pnm::units::Units::mA>("milliampere"),
        util::unit<pnm::units::Current, pnm::units::Units::A>("ampere"),
        util::unit<pnm::units::Current, pnm::units::Units::kA>("kiloampere"),
        util::unit<pnm::units::Voltage, pnm::units::Units::mV>("millivolt"),
        util::unit<pnm::units::Voltage, pnm::units::Units::V>("volt"),
        util::unit<pnm::units::Voltage, pnm::units::Units::kV>("kilovolt"),
        util::unit<pnm::units::Voltage, pnm::units::Units::MV>("megavolt"),
        util::unit<pnm::units::Force, pnm::units::Units::mN>("millinewton"),
        util::unit<pnm::units::Force, pnm::units::Units::N>("newton"),
        util::unit<pnm::units::Force, pnm::units::Units::kN>("kilonewton"),
        util::unit<pnm::units::Force, pnm::units::Units::MN>("meganewton"),
        util::unit<pnm::units::Energy, pnm::units::Units::mJ>("millijoule"),
        util::unit<pnm::units::Energy, pnm::units::Units::J>("joule"),
        util::unit<pnm::units::Energy, pnm::units::Units::kJ>("kilojoule"),
        util::unit<pnm::units::Energy, pnm::units::Units::MJ>("megajoule"),
        util::unit<pnm::units::Energy, pnm::units::Units::Wh>("watt hour"),
        util::unit<pnm::units::Energy, pnm::units::Units::kWh>("kilowatt hour"),
        util::unit<pnm::units::Power, pnm::units::Units::mW>("milliwatt"),
        util::unit<pnm::units::Power, pnm::units::Units::W>("watt"),
        util::unit<pnm::units::Power, pnm::units::Units::kW>("kilowatt"),
        util::unit<pnm::units::Power, pnm::units::Units::MW>("megawatt"),
        util::unit<pnm::units::Pressure, pnm::units::Units::Pa>("pascal"),
        util::unit<pnm::units::Pressure, pnm::units::Units::hPa>("hectopascal"),
        util::unit<pnm::units::Pressure, pnm::units::Units::mbar>("millibar"),
        util::unit<pnm::units::Pressure, pnm::units::Units::kPa>("kilopascal"),
        util::unit<pnm::units::Pressure, pnm::units::Units::bar>("bar [unit of pressure]"),
        util::unit<pnm::units::Pressure, pnm::units::Units::atm>("standard atmosphere"),
        util::unit<pnm::units::Pressure, pnm::units::Units::MPa>("megapascal"),
        util::unit<pnm::units::Pressure, pnm::units::Units::kbar>("kilobar"),
        util::unit<pnm::units::Frequency, pnm::units::Units::mHz>("millihertz", 1010),
        util::unit<pnm::units::Frequency, pnm::units::Units::Hz>("hertz"),
        util::unit<pnm::units::Frequency, pnm::units::Units::kHz>("kilohertz"),
        util::unit<pnm::units::Frequency, pnm::units::Units::MHz>("megahertz"),
        util::unit<pnm::units::Frequency, pnm::units::Units::GHz>("gigahertz"),
        util::unit<pnm::units::DataRate, pnm::units::Units::bytes_s>("byte per second"),
        util::unit<pnm::units::Velocity, pnm::units::Units::mm_s>("millimetre per second"),
        util::unit<pnm::units::Velocity, pnm::units::Units::m_s>("metre per second"),
        util::unit<pnm::units::Velocity, pnm::units::Units::km_h>("kilometre per hour"),
        util::unit<pnm::units::Acceleration, pnm::units::Units::mm_s2>("millimetre per second squared"),
        util::unit<pnm::units::Acceleration, pnm::units::Units::m_s2>("metre per second squared"),
        util::unit<pnm::units::Angle, pnm::units::Units::rad>("radian"),
        util::unit<pnm::units::Angle, pnm::units::Units::deg>("degree [unit of angle]"),
        util::unit<pnm::units::Angle, pnm::units::Units::rev>("revolution"),
        util::unit<pnm::units::AngularVelocity, pnm::units::Units::rad_s>("radian per second"),
        util::unit<pnm::units::AngularVelocity, pnm::units::Units::rpm>("revolution per minute"),
        util::unit<pnm::units::AngularVelocity, pnm::units::Units::deg_s>("degree per second"),
        util::unit<pnm::units::AngularAcceleration, pnm::units::Units::rad_s2>("radian per second squared"),
        util::unit<pnm::units::DataRate, pnm::units::Units::KB_s>("kibibyte per second", 1001),
        util::unit<pnm::units::DataRate, pnm::units::Units::MB_s>("mebibyte per second", 1002),
        util::unit<pnm::units::DataRate, pnm::units::Units::GB_s>("gibibyte per second", 1003),
        util::unit<pnm::units::Acceleration, pnm::units::Units::km_h2>("kilometre per hour squared", 1004),
        util::unit<pnm::units::Jerk, pnm::units::Units::mm_s3>("millimetre per second cubed", 1005),
        util::unit<pnm::units::Jerk, pnm::units::Units::m_s3>("metre per second cubed", 1006),
        util::unit<pnm::units::AngularAcceleration, pnm::units::Units::deg_s2>(
          "degree [unit of angle] per second squared"),
        util::unit<pnm::units::AngularJerk, pnm::units::Units::rad_s3>("radian per second cubed", 1008),
        util::unit<pnm::units::AngularJerk, pnm::units::Units::deg_s3>("degree per second cubed", 1009),
        util::unit<pnm::units::AngularAcceleration, pnm::units::Units::rpm_s>(
          "revolution per minute per second",
          1011),
        util::unit<pnm::units::AngularJerk, pnm::units::Units::rpm_s2>(
          "revolution per minute per second squared",
          1012),
        util::unit<pnm::units::FrequencyRate, pnm::units::Units::Hz_s>("hertz per second", 1013),
        util::unit<pnm::units::FrequencyAcceleration, pnm::units::Units::Hz_s2>("hertz per second squared",
                                                                                1014),
        util::unit<pnm::units::TransmissionLead, pnm::units::Units::m_rad>("metre per radian", 1015),
        util::unit<pnm::units::TransmissionLead, pnm::units::Units::mm_rev>("millimetre per revolution",
                                                                            1016),
    };

    static_assert([] consteval {
        constexpr auto units{ pnm::meta::enumeration::enumerators<pnm::units::Units>() };
        if (units.size() != ENGINEERING_UNITS.size())
            return false;
        for (const auto unit : units) {
            unsigned matches{};
            for (const auto& entry : ENGINEERING_UNITS) {
                if (entry.unit == unit)
                    ++matches;
                if (entry.id < 0 || entry.description.empty())
                    return false;
            }
            if (matches != 1)
                return false;
        }
        return true;
    }(), "Every pneumo unit needs exactly one reviewed OPC UA engineering-unit mapping");

    constexpr const EngineeringUnit& engineering_unit_definition(
      pnm::units::Units unit,
      std::span<const EngineeringUnit> definitions = ENGINEERING_UNITS)
    {
        for (const auto& entry : definitions)
            if (entry.unit == unit)
                return entry;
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
        const auto text = [](std::string_view value) -> UA_String {
            return { value.size(), reinterpret_cast<UA_Byte*>(const_cast<char*>(value.data())) };
        };
        const auto localized = [&](std::string_view value) -> UA_LocalizedText {
            return { text("en"), text(value) };
        };
        return { text(definition.namespace_uri),
                 definition.id,
                 localized(definition.symbol),
                 localized(definition.description) };
    }
}
