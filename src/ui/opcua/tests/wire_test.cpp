#include "ui/opcua/catalog/Records.hpp"
#include "ui/opcua/catalog/Wire.hpp"
#include <gtest/gtest.h>
#include <open62541/server_config_default.h>

namespace c = ui::opcua::catalog;
namespace
{
    enum class Example : std::uint8_t
    {
        First,
        Second
    };
    struct[[= c::Record{ "Nested" }]] Nested
    {
        [[= c::Field{}]] double number{};
        [[= c::Field{}]] std::array<char, 16> text{};
    };
    struct[[= c::Record{ "Envelope" }]] Envelope
    {
        [[= c::Field{}]] std::uint64_t id{};
        [[= c::Field{}]] Example choice{};
        [[= c::Field{}]] std::array<Nested, 2> values{};
        [[ = c::Field{}, = c::Bounds{ -100, 100 } ]] double limited{};
    };
}
TEST(OpcUaWire, ReflectedRecordsHaveSeparateWireLayoutsAndRoundTrip)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    const auto ns = UA_Server_addNamespace(server, "urn:test");
    c::Types types(server, ns);
    const Envelope source{ 42, Example::Second, { { { 1.5, { 'a', 'b' } }, { -2, { 'c' } } } }, 99 };
    UA_Variant output{};
    ASSERT_EQ(types.variant(source, output), UA_STATUSCODE_GOOD);
    EXPECT_NE(sizeof(Envelope), sizeof(c::Wire<Envelope>::Type));
    Envelope decoded{};
    ASSERT_EQ(types.extract(output, decoded), UA_STATUSCODE_GOOD);
    EXPECT_EQ(decoded.id, 42);
    EXPECT_EQ(decoded.choice, Example::Second);
    EXPECT_EQ(decoded.values[1].number, -2);
    EXPECT_EQ(decoded.values[0].text[1], 'b');
    auto& wire = *static_cast<c::Wire<Envelope>::Type*>(output.data);
    wire.limited = 101;
    EXPECT_EQ(types.extract(output, decoded), UA_STATUSCODE_BADOUTOFRANGE);
    wire.limited = 0;
    wire.choice = 43;
    EXPECT_EQ(types.extract(output, decoded), UA_STATUSCODE_BADOUTOFRANGE);
    UA_Variant_clear(&output);
    UA_Server_delete(server);
}

TEST(OpcUaWire, CatalogRecordsAreBoundedAndDescribeTheirFields)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v2"));
    const auto* receipt = types.type<c::Receipt>();
    const auto* page = types.type<c::JobPage>();
    EXPECT_EQ(receipt->membersSize, 5);
    EXPECT_EQ(page->membersSize, 2);
    EXPECT_TRUE(page->members[1].isArray);
    UA_Variant variant{};
    c::JobPage source{};
    source.records.count = 1;
    source.records[0].id = 123;
    ASSERT_EQ(types.variant(source, variant), UA_STATUSCODE_GOOD);
    UA_ByteString encoded{};
    ASSERT_EQ(UA_encodeBinary(variant.data, variant.type, &encoded, nullptr), UA_STATUSCODE_GOOD);
    c::Wire<c::JobPage>::Type wire{};
    UA_DecodeBinaryOptions options{};
    options.customTypes = UA_Server_getDataTypes(server);
    ASSERT_EQ(UA_decodeBinary(&encoded, &wire, page, &options), UA_STATUSCODE_GOOD);
    c::JobPage decoded{};
    ASSERT_EQ(types.decode(wire, decoded), UA_STATUSCODE_GOOD);
    EXPECT_EQ(decoded.records.count, 1);
    EXPECT_EQ(decoded.records[0].id, 123);
    UA_clear(&wire, page);
    UA_ByteString_clear(&encoded);
    UA_Variant_clear(&variant);
    UA_Server_delete(server);
}

#include "ui/opcua/catalog/Requests.hpp"
TEST(OpcUaMetadata, NestedFieldUnitsAreBrowsableFromMethodArguments)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    ASSERT_EQ(ui::opcua::schema::install_standard_metadata(server), UA_STATUSCODE_GOOD);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v2");
    c::Types types(server, ns);
    auto a = UA_MethodAttributes_default;
    a.displayName = c::ua_text("Move");
    ASSERT_EQ(UA_Server_addNode_begin(server,
                                      UA_NODECLASS_METHOD,
                                      c::ua_id(ns, "Move"),
                                      UA_NS0ID(OBJECTSFOLDER),
                                      UA_NS0ID(HASCOMPONENT),
                                      { ns, c::ua_string("Move") },
                                      UA_NODEID_NULL,
                                      &a,
                                      &UA_TYPES[UA_TYPES_METHODATTRIBUTES],
                                      nullptr,
                                      nullptr),
              UA_STATUSCODE_GOOD);
    ASSERT_NO_THROW(
      types.argumentDescription<c::RobotMove<false>>("Move", "motion", c::Field{ "Motion request" }));
    UA_Variant v{};
    ASSERT_EQ(
      UA_Server_readValue(server, c::ua_id(ns, "Types/JointPosition/Refinement/axis3/EngineeringUnits"), &v),
      UA_STATUSCODE_GOOD);
    ASSERT_TRUE(UA_Variant_hasScalarType(&v, &UA_TYPES[UA_TYPES_EUINFORMATION]));
    const auto& eu = *static_cast<const UA_EUInformation*>(v.data);
    EXPECT_EQ(eu.unitId, c::engineering_unit(pnm::units::Units::mm).unitId);
    UA_Variant_clear(&v);
    UA_BrowseDescription browse{};
    browse.nodeId = c::ua_id(ns, "Move/motion");
    browse.referenceTypeId = UA_NODEID_NUMERIC(0, ui::opcua::schema::USESDATATYPEREFINEMENT);
    browse.browseDirection = UA_BROWSEDIRECTION_FORWARD;
    browse.resultMask = UA_BROWSERESULTMASK_ALL;
    auto result = UA_Server_browse(server, 0, &browse);
    ASSERT_EQ(result.statusCode, UA_STATUSCODE_GOOD);
    ASSERT_EQ(result.referencesSize, 1u);
    EXPECT_TRUE(UA_NodeId_equal(&result.references[0].nodeId.nodeId,
                                &types.type<c::RobotMove<false>>()->typeId) == false);
    UA_BrowseResult_clear(&result);
    UA_Server_delete(server);
}

TEST(OpcUaWire, VariableLengthPagesEncodeOnlyPopulatedRecords)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v2"));
    c::BoundedSequence<std::uint32_t, 8> page{};
    UA_Variant value{};
    ASSERT_EQ(types.variant(page, value), UA_STATUSCODE_GOOD);
    EXPECT_EQ(value.arrayLength, 0u);
    c::BoundedSequence<std::uint32_t, 8> decoded{};
    decoded.count = 3;
    ASSERT_EQ(types.extract(value, decoded), UA_STATUSCODE_GOOD);
    EXPECT_EQ(decoded.count, 0u);
    UA_Variant_clear(&value);
    page.count = 2;
    page[0] = 17;
    page[1] = 19;
    ASSERT_EQ(types.variant(page, value), UA_STATUSCODE_GOOD);
    EXPECT_EQ(value.arrayLength, 2u);
    ASSERT_EQ(types.extract(value, decoded), UA_STATUSCODE_GOOD);
    EXPECT_EQ(decoded[1], 19u);
    value.arrayDimensionsSize = 1;
    value.arrayDimensions = static_cast<UA_UInt32*>(UA_new(&UA_TYPES[UA_TYPES_UINT32]));
    *value.arrayDimensions = 7;
    EXPECT_EQ(types.extract(value, decoded), UA_STATUSCODE_BADTYPEMISMATCH);
    EXPECT_EQ(decoded.count, 2u);
    EXPECT_EQ(decoded[1], 19u);
    UA_Variant_clear(&value);
    page.count = 9;
    EXPECT_EQ(types.variant(page, value), UA_STATUSCODE_BADOUTOFRANGE);
    UA_Server_delete(server);
}
TEST(OpcUaWire, RejectsMalformedUtf8AndNeverPartiallyUpdatesOutput)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v2"));
    std::array<char, 16> result{ 'o', 'k' };
    const std::array invalid{ std::string("\xC0\xAF"),
                              std::string("\xED\xA0\x80"),
                              std::string("\xF4\x90\x80\x80"),
                              std::string("\xE2\x82"),
                              std::string("a\0b", 3) };
    for (const auto& bytes : invalid) {
        const auto wire = c::ua_string(bytes);
        EXPECT_EQ(types.decode(wire, result), UA_STATUSCODE_BADINVALIDARGUMENT);
        EXPECT_EQ(result[0], 'o');
        EXPECT_EQ(result[1], 'k');
    }
    EXPECT_EQ(types.decode(c::ua_string("Grüße"), result), UA_STATUSCODE_GOOD);
    EXPECT_STREQ(result.data(), "Grüße");
    c::Wire<c::AxisMove<false>>::Type wire{};
    wire.position = 123;
    wire.jerk = -1;
    c::AxisMove<false> move{};
    move.position = 42;
    move.jerk = 7;
    EXPECT_EQ(types.decode(wire, move), UA_STATUSCODE_BADOUTOFRANGE);
    EXPECT_DOUBLE_EQ(move.position.value(), 42);
    EXPECT_DOUBLE_EQ(move.jerk.value(), 7);
    wire.jerk = 0;
    wire.speed = std::numeric_limits<double>::infinity();
    EXPECT_EQ(types.decode(wire, move), UA_STATUSCODE_BADOUTOFRANGE);
    UA_Server_delete(server);
}
TEST(OpcUaMetadata, LiveDefinitionPreservesFixedArrayAndStringBounds)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v2");
    c::Types types(server, ns);
    const auto* type = types.type<c::Job>();
    UA_ReadValueId request{};
    request.nodeId = type->typeId;
    request.attributeId = UA_ATTRIBUTEID_DATATYPEDEFINITION;
    auto value = UA_Server_read(server, &request, UA_TIMESTAMPSTORETURN_NEITHER);
    ASSERT_TRUE(value.hasValue);
    ASSERT_EQ(value.status, UA_STATUSCODE_GOOD);
    ASSERT_TRUE(UA_Variant_hasScalarType(&value.value, &UA_TYPES[UA_TYPES_STRUCTUREDEFINITION]));
    const auto& definition = *static_cast<const UA_StructureDefinition*>(value.value.data);
    bool foundSteps{}, foundText{};
    for (std::size_t i{}; i < definition.fieldsSize; ++i) {
        const auto& f = definition.fields[i];
        const std::string_view name{ reinterpret_cast<char*>(f.name.data), f.name.length };
        template for (constexpr auto member : c::fields<c::Job>())
        {
            if (name == std::meta::identifier_of(member)) {
                constexpr auto metadata = c::annotation<c::Field>(member);
                EXPECT_EQ((std::string_view{ reinterpret_cast<char*>(f.description.text.data),
                                             f.description.text.length }),
                          std::string_view{ metadata->description });
            }
        }
        if (name == "endpoint_steps") {
            foundSteps = true;
            ASSERT_EQ(f.arrayDimensionsSize, 1u);
            EXPECT_EQ(f.arrayDimensions[0], 3u);
        }
        if (name == "detail") {
            foundText = true;
            EXPECT_EQ(f.maxStringLength, 95u);
        }
    }
    EXPECT_TRUE(foundSteps);
    EXPECT_TRUE(foundText);
    UA_DataValue_clear(&value);
    UA_Server_delete(server);
}
TEST(OpcUaMetadata, ArrayElementsRetainTheirRecordRefinement)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    ASSERT_EQ(ui::opcua::schema::install_standard_metadata(server), UA_STATUSCODE_GOOD);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v2");
    c::Types types(server, ns);
    types.refinement<c::JobPage>();
    UA_BrowseDescription query{};
    query.nodeId = c::ua_id(ns, "Types/JobPage/Refinement/records");
    query.referenceTypeId = UA_NODEID_NUMERIC(0, ui::opcua::schema::USESDATATYPEREFINEMENT);
    query.browseDirection = UA_BROWSEDIRECTION_FORWARD;
    query.resultMask = UA_BROWSERESULTMASK_ALL;
    auto result = UA_Server_browse(server, 0, &query);
    ASSERT_EQ(result.statusCode, UA_STATUSCODE_GOOD);
    ASSERT_EQ(result.referencesSize, 1u);
    const auto expected = c::ua_id(ns, "Types/Job/Refinement");
    EXPECT_TRUE(UA_NodeId_equal(&result.references[0].nodeId.nodeId, &expected));
    UA_BrowseResult_clear(&result);
    UA_Server_delete(server);
}
TEST(OpcUaRequests, PublicUnitsConvertWithoutChangingMotorSemantics)
{
    c::MotorMove m{};
    m.position = 90;
    m.speed = 12;
    m.acceleration = 24;
    m.deceleration = 36;
    m.jerk = 48;
    m.buffer = motion::MotorBuffer::Buffered;
    const auto command = m.command(ui::services::Kind::MotorRelative, 1);
    EXPECT_DOUBLE_EQ(command.position[0], 90);
    EXPECT_DOUBLE_EQ(command.speed, 12);
    EXPECT_DOUBLE_EQ(command.acceleration, 24);
    EXPECT_DOUBLE_EQ(command.deceleration, 36);
    EXPECT_DOUBLE_EQ(command.jerk, 48);
    EXPECT_EQ(command.buffer, 1u);
    c::RobotMove<false> joints{};
    joints.position.axis1 = 30;
    joints.position.axis2 = -60;
    joints.position.axis3 = 7;
    const auto jointCommand = joints.command(ui::services::Kind::JointAbsolute);
    EXPECT_DOUBLE_EQ(jointCommand.position[0], 30);
    EXPECT_DOUBLE_EQ(jointCommand.position[1], -60);
    EXPECT_DOUBLE_EQ(jointCommand.position[2], 7);
    c::RobotMove<true> cartesian{};
    cartesian.position.x = 30;
    cartesian.position.y = -60;
    cartesian.position.z = 7;
    for (unsigned i{}; i < 3; ++i)
        EXPECT_DOUBLE_EQ(cartesian.command(ui::services::Kind::PointAbsolute).position[i],
                         jointCommand.position[i]);
}

TEST(OpcUaMetadata, SparseRefinementsKeepUnitsWithoutRepeatingOrdinaryFields)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    ASSERT_EQ(ui::opcua::schema::install_standard_metadata(server), UA_STATUSCODE_GOOD);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v2");
    c::Types types(server, ns);
    types.type<c::Receipt>();
    types.refinement<c::Receipt>();
    types.refinement<c::MotorMove>();
    types.refinement<c::JointPosition>();
    UA_NodeClass nodeClass{};
    EXPECT_EQ(UA_Server_readNodeClass(server, c::ua_id(ns, "Types/Receipt"), &nodeClass), UA_STATUSCODE_GOOD);
    for (const auto* absent : { "Types/Receipt/Refinement",
                                "Types/MotorMove/Refinement/buffer",
                                "Types/MotorMove/Refinement/confirm_replacement" })
        EXPECT_EQ(UA_Server_readNodeClass(server, c::ua_id(ns, absent), &nodeClass),
                  UA_STATUSCODE_BADNODEIDUNKNOWN);
    for (const auto* name : { "MotorMove", "JointPosition" }) {
        const auto id = c::path(c::path("Types", name).data(), "Refinement");
        UA_QualifiedName browse{};
        ASSERT_EQ(UA_Server_readBrowseName(server, c::ua_id(ns, id.data()), &browse), UA_STATUSCODE_GOOD);
        EXPECT_EQ((std::string_view{ reinterpret_cast<char*>(browse.name.data), browse.name.length }),
                  id.data());
        UA_QualifiedName_clear(&browse);
    }
    UA_Variant value{};
    ASSERT_EQ(
      UA_Server_readValue(server, c::ua_id(ns, "Types/MotorMove/Refinement/speed/EngineeringUnits"), &value),
      UA_STATUSCODE_GOOD);
    EXPECT_EQ(static_cast<const UA_EUInformation*>(value.data)->unitId,
              c::engineering_unit(c::Units::rpm).unitId);
    UA_Variant_clear(&value);
    UA_Server_delete(server);
}

TEST(OpcUaMetadata, BoundedArraysPublishMaximumInStandardTypeDefinition)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v2"));
    UA_ReadValueId request{};
    request.nodeId = types.type<c::JobPage>()->typeId;
    request.attributeId = UA_ATTRIBUTEID_DATATYPEDEFINITION;
    auto value = UA_Server_read(server, &request, UA_TIMESTAMPSTORETURN_NEITHER);
    ASSERT_TRUE(value.hasValue);
    ASSERT_EQ(value.status, UA_STATUSCODE_GOOD);
    const auto& definition = *static_cast<const UA_StructureDefinition*>(value.value.data);
    ASSERT_EQ(definition.fieldsSize, 2U);
    ASSERT_EQ(definition.fields[1].arrayDimensionsSize, 1U);
    EXPECT_EQ(definition.fields[1].arrayDimensions[0], 8U);
    UA_DataValue_clear(&value);
    UA_Server_delete(server);
}
