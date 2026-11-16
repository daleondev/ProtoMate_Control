#include "ui/opcua/catalog/Annotations.hpp"
#include "ui/opcua/catalog/EngineeringUnits.hpp"
#include <gtest/gtest.h>

namespace c = ui::opcua::catalog;
using pnm::units::Units;

namespace
{
    std::string_view text(const UA_String& value)
    {
        return { reinterpret_cast<const char*>(value.data), value.length };
    }
}

static_assert(std::same_as<decltype(c::Variable::unit), Units>);
static_assert(std::same_as<decltype(c::Field::unit), Units>);

TEST(OpcUaUnits, EveryPneumoUnitHasCopyableBinaryMetadata)
{
    for (const auto unit : pnm::meta::enumeration::enumerators<Units>()) {
        SCOPED_TRACE(pnm::meta::enumeration::enumerator_name(unit));
        const auto source{ c::engineering_unit(unit) };
        EXPECT_GE(source.unitId, 0);
        EXPECT_EQ(text(source.displayName.text).empty(), unit == Units::unitless || unit == Units::fraction);
        EXPECT_FALSE(text(source.description.text).empty());
        EXPECT_EQ(text(source.displayName.locale), "en");

        UA_ByteString bytes{};
        ASSERT_EQ(UA_encodeBinary(&source, &UA_TYPES[UA_TYPES_EUINFORMATION], &bytes, nullptr),
                  UA_STATUSCODE_GOOD);
        UA_EUInformation decoded{};
        ASSERT_EQ(UA_decodeBinary(&bytes, &decoded, &UA_TYPES[UA_TYPES_EUINFORMATION], nullptr),
                  UA_STATUSCODE_GOOD);
        EXPECT_EQ(decoded.unitId, source.unitId);
        EXPECT_EQ(text(decoded.namespaceUri), text(source.namespaceUri));
        EXPECT_EQ(text(decoded.displayName.text), text(source.displayName.text));
        EXPECT_EQ(text(decoded.description.text), text(source.description.text));
        UA_EUInformation_clear(&decoded);
        UA_ByteString_clear(&bytes);
        // source borrows constant strings and must not be cleared.
    }
}

TEST(OpcUaUnits, StandardIdentitiesDoNotDependOnEnumOrder)
{
    EXPECT_EQ(c::engineering_unit(Units::mm).unitId, 5066068);     // MMT
    EXPECT_EQ(c::engineering_unit(Units::deg).unitId, 17476);      // DD
    EXPECT_EQ(c::engineering_unit(Units::deg_s).unitId, 4536630);  // E96
    EXPECT_EQ(c::engineering_unit(Units::rpm).unitId, 5059638);    // M46
    EXPECT_EQ(c::engineering_unit(Units::deg_s2).unitId, 5059637); // M45
    EXPECT_EQ(text(c::engineering_unit(Units::deg).namespaceUri), c::UNECE_UNIT_NAMESPACE);
    EXPECT_EQ(text(c::engineering_unit(Units::deg_s).displayName.text), "deg/s");
    EXPECT_EQ(c::unit_name(Units::unitless), "");
}

TEST(OpcUaUnits, BinaryByteUnitsAreNotMislabeledAsDecimal)
{
    using namespace pnm::units::literals;
    EXPECT_EQ((1_KB).get(), 1024);
    EXPECT_EQ((1_MB).get(), 1048576);
    EXPECT_EQ((1_GB).get(), 1073741824);
    EXPECT_EQ(c::engineering_unit(Units::KB).unitId, 4535860); // E64, not 2P
    EXPECT_EQ(c::engineering_unit(Units::MB).unitId, 4535859); // E63
    EXPECT_EQ(c::engineering_unit(Units::GB).unitId, 4535858); // E62
    EXPECT_EQ(text(c::engineering_unit(Units::KB_s).displayName.text), "KB/s");
    EXPECT_EQ(text(c::engineering_unit(Units::KB_s).namespaceUri), c::PROJECT_UNIT_NAMESPACE);
}

TEST(OpcUaUnits, CodesComeFromPneumoAndUnmappedUnitsKeepProjectIds)
{
    for (const auto unit : pnm::meta::enumeration::enumerators<Units>()) {
        SCOPED_TRACE(pnm::meta::enumeration::enumerator_name(unit));
        const auto value{ c::engineering_unit(unit) };
        if (const auto code{ pnm::units::commonCode(unit) }) {
            UA_Int32 expected{};
            for (const unsigned char character : *code)
                expected = expected * 256 + character;
            EXPECT_EQ(value.unitId, expected);
            EXPECT_EQ(text(value.namespaceUri), c::UNECE_UNIT_NAMESPACE);
        }
        else {
            EXPECT_EQ(text(value.namespaceUri), c::PROJECT_UNIT_NAMESPACE);
            EXPECT_GE(value.unitId, 1000);
        }
    }
    EXPECT_EQ(c::engineering_unit(Units::KB_s).unitId, 1001);
    EXPECT_EQ(c::engineering_unit(Units::m_s3).unitId, 1006);
    EXPECT_EQ(c::engineering_unit(Units::deg_s3).unitId, 1009);
    EXPECT_EQ(c::engineering_unit(Units::mHz).unitId, 1010);
}

TEST(OpcUaUnits, SymbolsMatchPneumoSuffixForEveryQuantity)
{
    using namespace pnm::units;
    template for (constexpr auto unit : pnm::meta::enumeration::enumerators<Units>())
    {
        using Traits = UnitTraits<unit>;
        using Quantity = Traits::Quantity;
        SCOPED_TRACE(pnm::meta::enumeration::enumerator_name(unit));
        EXPECT_EQ(text(c::engineering_unit(unit).displayName.text),
                  Quantity::template suffix<typename Traits::Type>());
    }
}

TEST(OpcUaUnits, DegreeVelocityKeepsTheExistingAxisApiScale)
{
    using namespace pnm::units::literals;
    EXPECT_NEAR((180_deg_s).get(), std::numbers::pi, 1e-14);
    EXPECT_NEAR((1_rpm).get(), (6_deg_s).get(), 1e-14);
    EXPECT_NEAR((1_deg_s * 2_s).get(), (2_deg).get(), 1e-14);
}

TEST(OpcUaUnits, UnknownEnumValuesAreRejected)
{
    EXPECT_THROW(c::engineering_unit(static_cast<Units>(255)), std::invalid_argument);
}

TEST(OpcUaUnits, DerivativesAndTransmissionLeadPreservePublicScale)
{
    using namespace pnm::units;
    EXPECT_DOUBLE_EQ(
      AngularAcceleration::create<AngularAccelerationUnits::rpm_s>(1).get<AngularAccelerationUnits::deg_s2>(),
      6);
    EXPECT_DOUBLE_EQ(AngularJerk::create<AngularJerkUnits::rpm_s2>(1).get<AngularJerkUnits::deg_s3>(), 6);
    const auto lead = TransmissionLead::create<TransmissionLeadUnits::mm_rev>(1.25);
    EXPECT_NEAR((lead * Angle::create<AngleUnits::rev>(2)).get<DistanceUnits::mm>(), 2.5, 1e-12);
}
