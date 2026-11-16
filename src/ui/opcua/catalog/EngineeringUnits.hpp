#pragma once

#include <array>
#include <open62541/types_generated.h>
#include <pneumo/units.hpp>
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
        consteval EngineeringUnit un_unit(pnm::units::Units unit,
                                          std::string_view code,
                                          std::string_view symbol,
                                          std::string_view description)
        {
            if (code.empty() || code.size() > 3)
                throw "Invalid UNECE common code";
            UA_Int32 id{};
            for (const unsigned char character : code)
                id = id * 256 + character;
            return { unit, UNECE_UNIT_NAMESPACE, id, symbol, description };
        }
        consteval EngineeringUnit project_unit(pnm::units::Units unit,
                                               UA_Int32 id,
                                               std::string_view symbol,
                                               std::string_view description)
        {
            return { unit, PROJECT_UNIT_NAMESPACE, id, symbol, description };
        }
    }

    // Standard entries transcribed from the pinned OPC Foundation table:
    // external/open62541/deps/ua-nodeset/Schema/UNECE_to_OPCUA.csv.
    // IDs are UNECE common codes, never enum ordinals. KB/MB/GB in pneumo
    // are binary quantities and therefore map to KiB/MiB/GiB, not decimal units.
    inline constexpr auto ENGINEERING_UNITS = std::array{
        // Dimensionless
        util::un_unit(pnm::units::Units::unitless, "C62", "1", "one"),
        util::un_unit(pnm::units::Units::fraction, "C62", "1", "one"),
        util::un_unit(pnm::units::Units::percent, "P1", "% or pct", "percent"),
        // Distance
        util::un_unit(pnm::units::Units::nm, "C45", "nm", "nanometre"),
        util::un_unit(pnm::units::Units::um, "4H", "µm", "micrometre (micron)"),
        util::un_unit(pnm::units::Units::mm, "MMT", "mm", "millimetre"),
        util::un_unit(pnm::units::Units::cm, "CMT", "cm", "centimetre"),
        util::un_unit(pnm::units::Units::dm, "DMT", "dm", "decimetre"),
        util::un_unit(pnm::units::Units::m, "MTR", "m", "metre"),
        util::un_unit(pnm::units::Units::km, "KMT", "km", "kilometre"),
        // Area
        util::un_unit(pnm::units::Units::mm2, "MMK", "mm²", "square millimetre"),
        util::un_unit(pnm::units::Units::cm2, "CMK", "cm²", "square centimetre"),
        util::un_unit(pnm::units::Units::dm2, "DMK", "dm²", "square decimetre"),
        util::un_unit(pnm::units::Units::m2, "MTK", "m²", "square metre"),
        util::un_unit(pnm::units::Units::km2, "KMK", "km²", "square kilometre"),
        // Time
        util::un_unit(pnm::units::Units::ns, "C47", "ns", "nanosecond"),
        util::un_unit(pnm::units::Units::us, "B98", "µs", "microsecond"),
        util::un_unit(pnm::units::Units::ms, "C26", "ms", "millisecond"),
        util::un_unit(pnm::units::Units::s, "SEC", "s", "second [unit of time]"),
        util::un_unit(pnm::units::Units::min, "MIN", "min", "minute [unit of time]"),
        util::un_unit(pnm::units::Units::h, "HUR", "h", "hour"),
        // Binary storage
        util::un_unit(pnm::units::Units::bytes, "AD", "byte", "byte"),
        util::un_unit(pnm::units::Units::KB, "E64", "Kibyte", "kibibyte"),
        util::un_unit(pnm::units::Units::MB, "E63", "Mibyte", "mebibyte"),
        util::un_unit(pnm::units::Units::GB, "E62", "Gibyte", "gibibyte"),
        // Mass
        util::un_unit(pnm::units::Units::mg, "MGM", "mg", "milligram"),
        util::un_unit(pnm::units::Units::g, "GRM", "g", "gram"),
        util::un_unit(pnm::units::Units::kg, "KGM", "kg", "kilogram"),
        util::un_unit(pnm::units::Units::t, "TNE", "t", "tonne (metric ton)"),
        // Temperature
        util::un_unit(pnm::units::Units::C, "CEL", "°C", "degree Celsius"),
        util::un_unit(pnm::units::Units::K, "KEL", "K", "kelvin"),
        util::un_unit(pnm::units::Units::F, "FAH", "°F", "degree Fahrenheit"),
        // Current
        util::un_unit(pnm::units::Units::uA, "B84", "µA", "microampere"),
        util::un_unit(pnm::units::Units::mA, "4K", "mA", "milliampere"),
        util::un_unit(pnm::units::Units::A, "AMP", "A", "ampere"),
        util::un_unit(pnm::units::Units::kA, "B22", "kA", "kiloampere"),
        // Voltage
        util::un_unit(pnm::units::Units::mV, "2Z", "mV", "millivolt"),
        util::un_unit(pnm::units::Units::V, "VLT", "V", "volt"),
        util::un_unit(pnm::units::Units::kV, "KVT", "kV", "kilovolt"),
        util::un_unit(pnm::units::Units::MV, "B78", "MV", "megavolt"),
        // Force
        util::un_unit(pnm::units::Units::mN, "C20", "mN", "millinewton"),
        util::un_unit(pnm::units::Units::N, "NEW", "N", "newton"),
        util::un_unit(pnm::units::Units::kN, "B47", "kN", "kilonewton"),
        util::un_unit(pnm::units::Units::MN, "B73", "MN", "meganewton"),
        // Energy
        util::un_unit(pnm::units::Units::mJ, "C15", "mJ", "millijoule"),
        util::un_unit(pnm::units::Units::J, "JOU", "J", "joule"),
        util::un_unit(pnm::units::Units::kJ, "KJO", "kJ", "kilojoule"),
        util::un_unit(pnm::units::Units::MJ, "3B", "MJ", "megajoule"),
        util::un_unit(pnm::units::Units::Wh, "WHR", "W·h", "watt hour"),
        util::un_unit(pnm::units::Units::kWh, "KWH", "kW·h", "kilowatt hour"),
        // Power
        util::un_unit(pnm::units::Units::mW, "C31", "mW", "milliwatt"),
        util::un_unit(pnm::units::Units::W, "WTT", "W", "watt"),
        util::un_unit(pnm::units::Units::kW, "KWT", "kW", "kilowatt"),
        util::un_unit(pnm::units::Units::MW, "MAW", "MW", "megawatt"),
        // Pressure
        util::un_unit(pnm::units::Units::Pa, "PAL", "Pa", "pascal"),
        util::un_unit(pnm::units::Units::hPa, "A97", "hPa", "hectopascal"),
        util::un_unit(pnm::units::Units::mbar, "MBR", "mbar", "millibar"),
        util::un_unit(pnm::units::Units::kPa, "KPA", "kPa", "kilopascal"),
        util::un_unit(pnm::units::Units::bar, "BAR", "bar", "bar [unit of pressure]"),
        util::un_unit(pnm::units::Units::atm, "ATM", "atm", "standard atmosphere"),
        util::un_unit(pnm::units::Units::MPa, "MPA", "MPa", "megapascal"),
        util::un_unit(pnm::units::Units::kbar, "KBA", "kbar", "kilobar"),
        // Frequency
        util::un_unit(pnm::units::Units::mHz, "MTZ", "mHz", "millihertz"),
        util::un_unit(pnm::units::Units::Hz, "HTZ", "Hz", "hertz"),
        util::un_unit(pnm::units::Units::kHz, "KHZ", "kHz", "kilohertz"),
        util::un_unit(pnm::units::Units::MHz, "MHZ", "MHz", "megahertz"),
        util::un_unit(pnm::units::Units::GHz, "A86", "GHz", "gigahertz"),
        // Data rate
        util::un_unit(pnm::units::Units::bytes_s, "P93", "byte/s", "byte per second"),
        // Velocity and acceleration
        util::un_unit(pnm::units::Units::mm_s, "C16", "mm/s", "millimetre per second"),
        util::un_unit(pnm::units::Units::m_s, "MTS", "m/s", "metre per second"),
        util::un_unit(pnm::units::Units::km_h, "KMH", "km/h", "kilometre per hour"),
        util::un_unit(pnm::units::Units::mm_s2, "M41", "mm/s²", "millimetre per second squared"),
        util::un_unit(pnm::units::Units::m_s2, "MSK", "m/s²", "metre per second squared"),
        // Angle and angular dynamics
        util::un_unit(pnm::units::Units::rad, "C81", "rad", "radian"),
        util::un_unit(pnm::units::Units::deg, "DD", "°", "degree [unit of angle]"),
        util::un_unit(pnm::units::Units::rev, "M44", "rev", "revolution"),
        util::un_unit(pnm::units::Units::rad_s, "2A", "rad/s", "radian per second"),
        util::un_unit(pnm::units::Units::rpm, "RPM", "r/min", "revolutions per minute"),
        util::un_unit(pnm::units::Units::deg_s, "E96", "°/s", "degree per second"),
        util::un_unit(pnm::units::Units::rad_s2, "2B", "rad/s²", "radian per second squared"),
        // No matching UNECE entry: permanent project IDs (do not renumber/reuse).
        util::project_unit(pnm::units::Units::KB_s, 1001, "KiB/s", "kibibyte per second"),
        util::project_unit(pnm::units::Units::MB_s, 1002, "MiB/s", "mebibyte per second"),
        util::project_unit(pnm::units::Units::GB_s, 1003, "GiB/s", "gibibyte per second"),
        util::project_unit(pnm::units::Units::km_h2, 1004, "km/h²", "kilometre per hour squared"),
        util::project_unit(pnm::units::Units::mm_s3, 1005, "mm/s³", "millimetre per second cubed"),
        util::project_unit(pnm::units::Units::m_s3, 1006, "m/s³", "metre per second cubed"),
        util::project_unit(pnm::units::Units::deg_s2, 1007, "°/s²", "degree per second squared"),
        util::project_unit(pnm::units::Units::rad_s3, 1008, "rad/s³", "radian per second cubed"),
        util::project_unit(pnm::units::Units::deg_s3, 1009, "°/s³", "degree per second cubed"),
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
                if (entry.id < 0 || entry.symbol.empty() || entry.description.empty())
                    return false;
            }
            if (matches != 1)
                return false;
        }
        return true;
    }(), "Every pneumo unit needs exactly one reviewed OPC UA engineering-unit mapping");

    constexpr const EngineeringUnit& engineering_unit_definition(pnm::units::Units unit)
    {
        for (const auto& entry : ENGINEERING_UNITS)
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
    inline UA_EUInformation engineering_unit(pnm::units::Units unit)
    {
        const auto& definition{ engineering_unit_definition(unit) };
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
