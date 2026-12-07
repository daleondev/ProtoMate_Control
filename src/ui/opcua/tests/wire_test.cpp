#include "ui/opcua/catalog/Records.hpp"
#include "ui/opcua/catalog/Wire.hpp"
#include <gtest/gtest.h>
#include <open62541/server_config_default.h>

namespace c = ui::opcua::catalog;
using namespace pnm::units::literals;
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
template<>
inline constexpr std::string_view c::ENUM_NAME<Example>{ "Example" };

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
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v1"));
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
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v1");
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
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v1"));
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
TEST(OpcUaWire, LongMultibyteJobDetailsRetainCompleteCharacters)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types{ server, UA_Server_addNamespace(server, "urn:protomate:control:v1") };
    c::Job job{};
    ui::services::DetailedJob source{};
    const std::string prefix(job.detail.size() - 2, 'x');
    ui::services::format(source.detail, "{}€ diagnostic", prefix);
    ui::services::copy_text(job.detail, source.detail);
    UA_Variant encoded{};
    EXPECT_EQ(types.variant(job, encoded), UA_STATUSCODE_GOOD);
    c::Job decoded{};
    EXPECT_EQ(types.extract(encoded, decoded), UA_STATUSCODE_GOOD);
    EXPECT_EQ(std::string_view{ decoded.detail.data() }, prefix);
    ui::services::format(job.detail, "{}€ diagnostic", prefix);
    EXPECT_EQ(std::string_view{ job.detail.data() }, prefix);
    UA_Variant_clear(&encoded);
    UA_Server_delete(server);
}
TEST(OpcUaWire, RejectsMalformedUtf8AndNeverPartiallyUpdatesOutput)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v1"));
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
    move.position = 42_deg;
    move.jerk = 7_deg_s3;
    EXPECT_EQ(types.decode(wire, move), UA_STATUSCODE_BADOUTOFRANGE);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg>(move.position), 42);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg_s3>(move.jerk), 7);
    wire.jerk = 0;
    wire.speed = std::numeric_limits<double>::infinity();
    EXPECT_EQ(types.decode(wire, move), UA_STATUSCODE_BADOUTOFRANGE);
    UA_Server_delete(server);
}
TEST(OpcUaMetadata, LiveDefinitionPreservesFixedArrayAndStringBounds)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v1");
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
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v1");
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
    static_assert(std::same_as<decltype(c::AxisMove<false>::position), pnm::units::Angle>);
    static_assert(std::same_as<decltype(c::AxisMove<true>::position), pnm::units::Distance>);
    c::MotorMove m{};
    m.position = 90_deg;
    m.speed = 72_deg_s;
    m.acceleration = 24_rpm_s;
    m.deceleration = 36_rpm_s;
    m.jerk = 48_rpm_s2;
    m.buffer = motion::MotorBuffer::Buffered;
    const auto command = m.command(ui::services::Kind::MotorRelative, 1);
    EXPECT_DOUBLE_EQ(command.position[0], 90);
    EXPECT_DOUBLE_EQ(command.speed, 12);
    EXPECT_DOUBLE_EQ(command.acceleration, 144);
    EXPECT_DOUBLE_EQ(command.deceleration, 216);
    EXPECT_DOUBLE_EQ(command.jerk, 288);
    EXPECT_EQ(command.buffer, 1u);
    c::MotorDynamics defaults{};
    defaults.acceleration = 100_rpm_s;
    defaults.deceleration = 200_rpm_s;
    defaults.jerk = 300_rpm_s2;
    const auto defaultsCommand = defaults.command(2);
    EXPECT_EQ(defaultsCommand.kind, ui::services::Kind::MotorDefaults);
    EXPECT_EQ(defaultsCommand.axis, 2U);
    EXPECT_DOUBLE_EQ(defaultsCommand.acceleration, 600);
    EXPECT_DOUBLE_EQ(defaultsCommand.deceleration, 1200);
    EXPECT_DOUBLE_EQ(defaultsCommand.jerk, 1800);
    c::RobotMove<false> joints{};
    joints.position.axis1 = 30_deg;
    joints.position.axis2 = -60_deg;
    joints.position.axis3 = 7_mm;
    const auto jointCommand = joints.command(ui::services::Kind::JointAbsolute);
    EXPECT_DOUBLE_EQ(jointCommand.position[0], 30);
    EXPECT_DOUBLE_EQ(jointCommand.position[1], -60);
    EXPECT_DOUBLE_EQ(jointCommand.position[2], 7);
    c::RobotMove<true> cartesian{};
    cartesian.position.x = 30_mm;
    cartesian.position.y = -60_mm;
    cartesian.position.z = 7_mm;
    for (unsigned i{}; i < 3; ++i)
        EXPECT_DOUBLE_EQ(cartesian.command(ui::services::Kind::PointAbsolute).position[i],
                         jointCommand.position[i]);
}

TEST(OpcUaRequests, NativeQuantitiesPreserveWireAndServiceScales)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types{ server, UA_Server_addNamespace(server, c::MODEL_NAMESPACE.data()) };
    c::Wire<c::MotorHome>::Type raw{};
    raw.speed = -60;
    raw.latch = 1.5;
    raw.timeout = .25;
    c::MotorHome home{};
    ASSERT_EQ(types.decode(raw, home), UA_STATUSCODE_GOOD);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg_s>(home.speed), -360.);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::ms>(home.timeout), 250.);
    const auto command = home.command(0);
    EXPECT_DOUBLE_EQ(command.speed, -60.);
    EXPECT_DOUBLE_EQ(command.latch, 1.5);
    EXPECT_DOUBLE_EQ(command.timeout, .25);
    home.speed = 180_deg_s;
    ASSERT_EQ(types.encode(home, raw), UA_STATUSCODE_GOOD);
    EXPECT_DOUBLE_EQ(raw.speed, 30.);
    raw.speed = 1e6;
    ASSERT_EQ(types.decode(raw, home), UA_STATUSCODE_GOOD);
    raw.speed += 1;
    EXPECT_EQ(types.decode(raw, home), UA_STATUSCODE_BADOUTOFRANGE);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::rpm>(home.speed), 1e6);

    c::CartesianJog jog{};
    jog.direction = { -25_percent, 0_fraction, 1_fraction };
    jog.speed = 50_percent;
    UA_Variant encoded{};
    ASSERT_EQ(types.variant(jog, encoded), UA_STATUSCODE_GOOD);
    const auto& wire = *static_cast<const c::Wire<c::CartesianJog>::Type*>(encoded.data);
    EXPECT_DOUBLE_EQ(wire.speed, .5);
    ASSERT_EQ(wire.direction.size, 3U);
    EXPECT_DOUBLE_EQ(wire.direction.data[0], -.25);
    c::CartesianJog decoded{};
    ASSERT_EQ(types.extract(encoded, decoded), UA_STATUSCODE_GOOD);
    EXPECT_DOUBLE_EQ(decoded.command().position[0], -.25);
    EXPECT_DOUBLE_EQ(decoded.command().speed, .5);
    UA_Variant_clear(&encoded);
    UA_Server_delete(server);
}

TEST(OpcUaMetadata, SparseRefinementsKeepUnitsWithoutRepeatingOrdinaryFields)
{
    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    ASSERT_EQ(ui::opcua::schema::install_standard_metadata(server), UA_STATUSCODE_GOOD);
    const auto ns = UA_Server_addNamespace(server, "urn:protomate:control:v1");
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
    c::Types types(server, UA_Server_addNamespace(server, "urn:protomate:control:v1"));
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

#include "ui/opcua/catalog/modules/Settings.hpp"

TEST(OpcUaContract, InfersControlNamesAndAddsOnlyTheControlledWirePrefix)
{
    struct Model
    {
        [[= c::Variable{ "Readiness" }]] bool motor_ready{};
        [[= c::Variable{ "UIState", "UI is ready" }]] bool ui_state{};
    };
    constexpr auto members = c::fields<Model>();
    EXPECT_EQ(std::string_view(c::public_name<members[0]>()), "MotorReady");
    EXPECT_EQ(std::string_view(c::public_name<members[1]>()), "UIState");
    constexpr auto args = c::wire_parameters<^^c::Settings::setBrightness>();
    static_assert(args.size() == 3 && c::wire_parameters<^^c::Settings::readConfiguration>().empty());
    EXPECT_EQ(std::meta::identifier_of(args[0]), "generation");
    EXPECT_EQ(std::meta::identifier_of(args[1]), "request");
    EXPECT_EQ(std::meta::identifier_of(args[2]), "percent");
    using U64 = std::uint64_t;
    static_assert(std::meta::is_same_type(std::meta::type_of(args[0]), ^^U64));
    static_assert(std::meta::is_same_type(std::meta::type_of(args[1]), ^^U64));
}

TEST(OpcUaContract, RegisteredDescriptorsBelongToTheirServerNamespace)
{
    auto* a = UA_Server_new();
    auto* b = UA_Server_new();
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    UA_Server_addNamespace(b, "urn:test:extra");
    const auto ns_a = UA_Server_addNamespace(a, c::MODEL_NAMESPACE.data());
    const auto ns_b = UA_Server_addNamespace(b, c::MODEL_NAMESPACE.data());
    ASSERT_NE(ns_a, ns_b);
    std::array<c::RegisteredType, 2> cache_a{}, cache_b{};
    c::Types types_a{ a, ns_a, {}, cache_a }, types_b{ b, ns_b, {}, cache_b };
    const auto* enum_a = types_a.type<app::State>();
    const auto* enum_b = types_b.type<app::State>();
    EXPECT_NE(enum_a, enum_b);
    EXPECT_EQ(enum_a, types_a.type<app::State>());
    EXPECT_EQ(enum_b, types_b.type<app::State>());
    EXPECT_EQ(enum_a, cache_a[0].descriptor);
    EXPECT_EQ(enum_b, cache_b[0].descriptor);
    EXPECT_EQ(enum_a->typeId.namespaceIndex, ns_a);
    EXPECT_EQ(enum_b->typeId.namespaceIndex, ns_b);
    auto id = c::ua_id(ns_b, "Types/Enums/ApplicationState");
    EXPECT_TRUE(UA_NodeId_equal(&enum_b->typeId, &id));
    UA_Server_delete(a);
    UA_Server_delete(b);
}

#include "ui/opcua/catalog/TelemetryQuality.hpp"
#include "ui/opcua/catalog/modules/Robot.hpp"

TEST(OpcUaContract, JointFeedbackCanAdvanceWithoutACartesianSolution)
{
    c::Robot robot{};
    ui::services::Snapshot sample{};
    sample.feedback_valid = sample.cartesian_feedback_valid = true;
    sample.feedback_tcp = { 12, 23, 34 };
    sample.feedback_yaw = 45;
    robot.updatePose(sample);
    sample.feedback[2] = .25;
    sample.feedback_tcp = {};
    sample.feedback_yaw = 0;
    sample.cartesian_feedback_valid = false;
    robot.updatePose(sample);
    EXPECT_TRUE(robot.valid);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::mm>(robot.joints.axis3), 250.);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::mm>(robot.tcp[0]), 12.);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg>(robot.yaw), 45.);
    EXPECT_TRUE(c::annotation<c::Variable>(^^c::Robot::tcp)->quality == c::Quality::CartesianFeedback);
    EXPECT_TRUE(c::annotation<c::Variable>(^^c::Robot::yaw)->quality == c::Quality::CartesianFeedback);
    EXPECT_TRUE(c::annotation<c::Variable>(^^c::Robot::joints)->quality == c::Quality::RobotFeedback);
}

#include "ui/opcua/catalog/modules/Axes.hpp"
#include "ui/opcua/catalog/modules/Motors.hpp"

TEST(OpcUaContract, NativeTelemetryQuantitiesUseTheCatalogUnitForEachVariable)
{
    using namespace pnm::units;
    using Axis1 = decltype(c::Axes::axis1);
    using Axis2 = decltype(c::Axes::axis2);
    using Axis3 = decltype(c::Axes::axis3);
    static_assert(^^Axis1::velocity == ^^Axis2::velocity);
    static_assert(std::same_as<decltype(Axis1::velocity), AngularVelocity>);
    static_assert(std::same_as<decltype(Axis3::velocity), Velocity>);
    static_assert(c::variable_metadata<Axis1, ^^Axis1::feedback>().quality == c::Quality::AxisFeedback);
    static_assert(c::variable_metadata<Axis2, ^^Axis2::feedback>().channel == 1);
    static_assert(c::variable_metadata<Axis3, ^^Axis3::feedback>().channel == 2);
    static_assert(c::variable_metadata<Axis1, ^^Axis1::velocity>().quality == c::Quality::AxisVelocity);
    static_assert(c::variable_metadata<Axis3, ^^Axis3::velocity>().channel == 2);
    static_assert(c::variable_metadata<c::Motor<1>, ^^c::Motor<1>::velocity>().quality ==
                  c::Quality::MotorVelocity);
    static_assert(c::variable_metadata<c::Motor<1>, ^^c::Motor<1>::velocity>().channel == 1);
    static_assert(std::same_as<decltype(c::Motor<0>::velocity), AngularVelocity>);
    static_assert(std::same_as<decltype(c::Robot::tcp), std::array<Distance, 3>>);

    auto* server = UA_Server_new();
    ASSERT_NE(server, nullptr);
    c::Types types{ server, UA_Server_addNamespace(server, c::MODEL_NAMESPACE.data()) };
    auto check = [&]<std::meta::info Member>(const auto& value, double expected) {
        using T = typename[:std::meta::type_of(Member):];
        constexpr auto metadata = *c::annotation<c::Variable>(Member);
        static_assert(metadata.role == c::Role::Quantity);
        UA_Variant encoded{};
        ASSERT_EQ((types.variant<T, metadata.unit>(value, encoded)), UA_STATUSCODE_GOOD);
        ASSERT_TRUE(UA_Variant_hasScalarType(&encoded, &UA_TYPES[UA_TYPES_DOUBLE]));
        EXPECT_NEAR(*static_cast<double*>(encoded.data), expected, 1e-10);
        UA_Variant_clear(&encoded);
    };
    const auto speed = c::from_wire<Units::rpm>(45.);
    check.template operator()<^^c::Motor<0>::velocity>(speed, 45.);
    check.template operator()<^^Axis1::velocity>(speed, 270.);
    check.template operator()<^^Axis3::velocity>(c::from_wire<Units::m_s>(.25), 250.);
    check.template operator()<^^c::Motor<1>::feedback>(c::from_wire<Units::rad>(std::numbers::pi / 2), 90.);
    UA_Server_delete(server);
}

TEST(OpcUaContract, VelocityQualityFollowsEachDriverAndTransmission)
{
    c::TelemetryQuality quality{};
    ui::services::Snapshot sample{};
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 0), UA_STATUSCODE_BADWAITINGFORINITIALDATA);
    sample.sequence = 1;
    sample.connected = sample.fresh = true;
    sample.joint_for_motor = { 2, 0, 1 };
    sample.axes[2].velocity_valid = true;
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 0), UA_STATUSCODE_GOOD);
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 1), UA_STATUSCODE_BADNODATA);
    EXPECT_EQ(quality.status(c::Quality::AxisVelocity, 2), UA_STATUSCODE_BADCONFIGURATIONERROR);
    sample.configured = true;
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::AxisVelocity, 2), UA_STATUSCODE_GOOD);
    EXPECT_EQ(quality.status(c::Quality::AxisVelocity, 0), UA_STATUSCODE_BADNODATA);
    sample.axes[2].velocity_valid = false;
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::AxisVelocity, 2), UA_STATUSCODE_BADNODATA);
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 0), UA_STATUSCODE_BADNODATA);
    sample.fresh = false;
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 0), UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE);
    sample.failed = true;
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::MotorVelocity, 0), UA_STATUSCODE_BADNOCOMMUNICATION);
}

TEST(OpcUaContract, CommandedPoseIsIndependentOfCartesianAndMeasuredValidity)
{
    c::Robot robot{};
    c::TelemetryQuality quality{};
    ui::services::Snapshot sample{};
    sample.connected = sample.fresh = sample.pose_valid = sample.cartesian_pose_valid = true;
    sample.sequence = 1;
    sample.commanded = { std::numbers::pi, 0., .25 };
    sample.tcp = { 12., 23., 34. };
    sample.yaw = 45.;
    robot.updatePose(sample);
    quality.update(sample);
    EXPECT_EQ(quality.status(c::Quality::RobotPose, 0), UA_STATUSCODE_GOOD);
    EXPECT_EQ(quality.status(c::Quality::CartesianPose, 0), UA_STATUSCODE_GOOD);
    EXPECT_EQ(quality.status(c::Quality::RobotFeedback, 0), UA_STATUSCODE_BADNODATA);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg>(robot.commanded_joints.axis1), 180.);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::mm>(robot.commanded_joints.axis3), 250.);
    sample.cartesian_pose_valid = false;
    sample.tcp = {};
    sample.yaw = 0.;
    robot.updatePose(sample);
    quality.update(sample);
    EXPECT_TRUE(robot.pose_valid);
    EXPECT_FALSE(robot.cartesian_pose_valid);
    EXPECT_FALSE(robot.cartesian_feedback_valid);
    EXPECT_EQ(quality.status(c::Quality::CartesianPose, 0), UA_STATUSCODE_BADNODATA);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::mm>(robot.commanded_tcp[0]), 12.);
    EXPECT_DOUBLE_EQ(c::to_wire<c::Units::deg>(robot.commanded_yaw), 45.);
}
