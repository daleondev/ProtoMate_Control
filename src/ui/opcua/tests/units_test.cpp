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
        EXPECT_EQ(source.unitId, -1);
        EXPECT_EQ(text(source.namespaceUri), c::UCUM_UNIT_NAMESPACE);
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

TEST(OpcUaUnits, EveryIdentityAndDescriptionIsReflectedFromPneumo)
{
    using namespace pnm::units;
    static_assert(c::ENGINEERING_UNITS.size() == pnm::meta::enumeration::count<Units>());
    template for (constexpr auto unit : pnm::meta::enumeration::enumerators<Units>())
    {
        using Traits = UnitTraits<unit>;
        using Quantity = Traits::Quantity;
        const auto& definition{ c::engineering_unit_definition(unit) };
        EXPECT_EQ(definition.id, ucumCode(unit));
        EXPECT_EQ(definition.symbol, Quantity::template suffix<typename Traits::Type>());
        EXPECT_EQ(definition.description,
                  std::string(std::meta::identifier_of(std::meta::dealias(^^Quantity))) + " in " +
                    std::string(pnm::meta::enumeration::enumerator_name<unit>()));
    }
    EXPECT_EQ(c::engineering_unit_definition(Units::mm).description, "Distance in mm");
    EXPECT_EQ(c::engineering_unit_definition(Units::rpm_s2).description, "AngularJerk in rpm_s2");
    EXPECT_EQ(c::engineering_unit_definition(Units::KiB_s).description, "DataRate in KiB_s");
    EXPECT_EQ(c::unit_name(Units::unitless), "");
}

TEST(OpcUaUnits, UcumIdentitiesKeepCompleteCaseSensitiveExpressions)
{
    EXPECT_EQ(c::engineering_unit_definition(Units::mm).id, "mm");
    EXPECT_EQ(c::engineering_unit_definition(Units::m_s3).id, "m/s3");
    EXPECT_EQ(c::engineering_unit_definition(Units::deg_s2).id, "deg/s2");
    EXPECT_EQ(c::engineering_unit_definition(Units::rpm_s2).id, "circ/(min.s2)");
    EXPECT_EQ(c::engineering_unit_definition(Units::C).id, "Cel");
    EXPECT_EQ(c::engineering_unit_definition(Units::F).id, "[degF]");
    EXPECT_EQ(c::engineering_unit_definition(Units::unitless).id, "1");
    EXPECT_EQ(c::engineering_unit_definition(Units::fraction).id, "1");
}

TEST(OpcUaUnits, DecimalAndBinaryBytesKeepTheirScaleAndUcumIdentity)
{
    using namespace pnm::units::literals;
    EXPECT_EQ((1_KB).get(), 1000);
    EXPECT_EQ((1_MB).get(), 1000000);
    EXPECT_EQ((1_GB).get(), 1000000000);
    EXPECT_EQ((1_KiB).get(), 1024);
    EXPECT_EQ((1_MiB).get(), 1048576);
    EXPECT_EQ((1_GiB).get(), 1073741824);
    EXPECT_EQ((1_KB_s).get(), 1000);
    EXPECT_EQ((1_KiB_s).get(), 1024);
    EXPECT_EQ(c::engineering_unit_definition(Units::KB).id, "kBy");
    EXPECT_EQ(c::engineering_unit_definition(Units::MB).id, "MBy");
    EXPECT_EQ(c::engineering_unit_definition(Units::GB).id, "GBy");
    EXPECT_EQ(c::engineering_unit_definition(Units::KiB).id, "KiBy");
    EXPECT_EQ(c::engineering_unit_definition(Units::KB_s).id, "kBy/s");
    EXPECT_EQ(c::engineering_unit_definition(Units::KiB_s).id, "KiBy/s");
    EXPECT_EQ(text(c::engineering_unit(Units::KB).displayName.text), "kB");
    EXPECT_EQ(text(c::engineering_unit(Units::KiB_s).displayName.text), "KiB/s");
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
