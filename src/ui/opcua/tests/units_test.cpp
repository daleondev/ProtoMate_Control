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
        EXPECT_FALSE(text(source.displayName.text).empty());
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
    EXPECT_EQ(c::engineering_unit(Units::mm).unitId, 5066068);    // MMT
    EXPECT_EQ(c::engineering_unit(Units::deg).unitId, 17476);     // DD
    EXPECT_EQ(c::engineering_unit(Units::deg_s).unitId, 4536630); // E96
    EXPECT_EQ(c::engineering_unit(Units::rpm).unitId, 5394509);   // RPM
    EXPECT_EQ(text(c::engineering_unit(Units::deg).namespaceUri), c::UNECE_UNIT_NAMESPACE);
    EXPECT_EQ(text(c::engineering_unit(Units::deg_s).displayName.text), "°/s");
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
    EXPECT_EQ(text(c::engineering_unit(Units::KB_s).displayName.text), "KiB/s");
    EXPECT_EQ(text(c::engineering_unit(Units::KB_s).namespaceUri), c::PROJECT_UNIT_NAMESPACE);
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
