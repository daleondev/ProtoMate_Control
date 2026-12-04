#include "Runtime.hpp"
#include "../util/Memory.h"
#include "EngineeringUnits.hpp"
#include "Methods.hpp"
#include "Schema.hpp"
#include <open62541/types_generated.h>
#include <pneumo/logging.hpp>
#include <type_traits>

namespace ui::opcua::catalog
{
    namespace
    {
        UA_String view(std::string_view s)
        {
            return { s.size(), reinterpret_cast<UA_Byte*>(const_cast<char*>(s.data())) };
        }
        UA_NodeId node(UA_UInt16 ns, std::string_view s)
        {
            UA_NodeId id{};
            id.namespaceIndex = ns;
            id.identifierType = UA_NODEIDTYPE_STRING;
            id.identifier.string = view(s);
            return id;
        }
        UA_QualifiedName name(UA_UInt16 ns, std::string_view s) { return { ns, view(s) }; }
        UA_LocalizedText label(std::string_view s) { return { UA_STRING(const_cast<char*>("en")), view(s) }; }
    }
    template<Units Unit, class T>
    void Runtime::variable(T& value,
                           std::string_view id,
                           std::string_view parent,
                           std::string_view title,
                           const Variable& annotation,
                           std::optional<Bounds> bounds)
    {
        constexpr auto shape = value_shape<T>();
        installVariable({ this,
                          &value,
                          [](Types& types, const void* source, UA_Variant* out) {
            return types.variant<T, Unit>(*static_cast<const T*>(source), *out);
        },
                          annotation.quality },
                        m_types.type<T>(),
                        shape.array,
                        shape.dimension(),
                        id,
                        parent,
                        title,
                        annotation);
        check(m_error);
        Field field{ annotation.description };
        field.unit = annotation.unit;
        field.role = annotation.role;
        m_types.describe<T>(id, field, bounds);
        check(UA_Server_addNode_finish(m_server, node(m_namespace, id)));
    }
    UA_StatusCode Runtime::install()
    {
        static_assert(valid_schema<Model>());
        m_error = ui::opcua::schema::install_standard_metadata(m_server);
        if (m_error)
            return m_error;
        auto attributes{ UA_ObjectAttributes_default };
        attributes.displayName = label(MODEL_ROOT);
        attributes.description = label("ProtoMate control v1");
        m_error = UA_Server_addObjectNode(m_server,
                                          node(m_namespace, MODEL_ROOT),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                          name(m_namespace, MODEL_ROOT),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE),
                                          attributes,
                                          nullptr,
                                          nullptr);
        std::string_view stage = "objects and methods";
        if (m_error == UA_STATUSCODE_GOOD) {
            try {
                template for (constexpr auto type : reachable_types<Model>())
                {
                    stage = std::meta::display_string_of(type);
                    m_types.type<typename[:type:]>();
                    if constexpr (catalog::annotation<Record>(type))
                        m_types.refinement<typename[:type:]>();
                }
                stage = "objects and methods";
                visit(m_model, *this);
            } catch (const StatusError& error) {
                m_error = error.code;
            } catch (const std::bad_alloc&) {
                m_error = UA_STATUSCODE_BADOUTOFMEMORY;
            } catch (...) {
                m_error = UA_STATUSCODE_BADINTERNALERROR;
            }
        }
        if (m_error) {
            const auto memory = opcua_memory_stats();
            pnm::log::error("OPC UA catalog failed at {}: {}; arena {}/{} bytes, peak {}",
                            stage,
                            UA_StatusCode_name(m_error),
                            memory.used,
                            memory.capacity,
                            memory.peak);
        }
        return m_error;
    }
    void Runtime::object(std::string_view id,
                         std::string_view parent,
                         std::string_view title,
                         const Object& annotation)
    {
        if (m_error)
            return;
        auto attributes{ UA_ObjectAttributes_default };
        attributes.displayName = label(title);
        attributes.description = label(annotation.description);
        m_error = UA_Server_addObjectNode(m_server,
                                          node(m_namespace, id),
                                          node(m_namespace, parent),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT),
                                          name(m_namespace, title),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE),
                                          attributes,
                                          nullptr,
                                          nullptr);
    }
    void Runtime::installVariable(Binding binding,
                                  const UA_DataType* datatype,
                                  bool array,
                                  std::size_t extent,
                                  std::string_view id,
                                  std::string_view parent,
                                  std::string_view title,
                                  const Variable& annotation)
    {
        if (m_error)
            return;
        if (m_count == m_bindings.size()) {
            m_error = UA_STATUSCODE_BADOUTOFMEMORY;
            return;
        }
        auto& stored{ m_bindings[m_count++] };
        stored = binding;
        auto attributes{ UA_VariableAttributes_default };
        attributes.displayName = label(title);
        attributes.description = label(annotation.description);
        attributes.dataType = datatype->typeId;
        attributes.accessLevel = UA_ACCESSLEVELMASK_READ;
        attributes.minimumSamplingInterval = opcua::limits::MIN_SAMPLING_INTERVAL.count();
        attributes.valueRank = array ? 1 : UA_VALUERANK_SCALAR;
        UA_UInt32 dimension{ static_cast<UA_UInt32>(extent) };
        if (array) {
            attributes.arrayDimensions = &dimension;
            attributes.arrayDimensionsSize = 1;
        }
        const UA_DataSource source{ read, nullptr };
        const auto definition = annotation.role == Role::Quantity ? ui::opcua::schema::ANALOGUNITTYPE
                                                                  : UA_NS0ID_BASEDATAVARIABLETYPE;
        m_error = UA_Server_addNode_begin(m_server,
                                          UA_NODECLASS_VARIABLE,
                                          node(m_namespace, id),
                                          node(m_namespace, parent),
                                          UA_NS0ID(HASCOMPONENT),
                                          name(m_namespace, title),
                                          UA_NODEID_NUMERIC(0, definition),
                                          &attributes,
                                          &UA_TYPES[UA_TYPES_VARIABLEATTRIBUTES],
                                          &stored,
                                          nullptr);
        if (!m_error)
            m_error = UA_Server_setVariableNode_dataSource(m_server, node(m_namespace, id), source);
        if (m_error)
            pnm::log::error("OPC UA node {}: {}", id, UA_StatusCode_name(m_error));
    }

    UA_StatusCode Runtime::read(UA_Server*,
                                const UA_NodeId*,
                                void*,
                                const UA_NodeId*,
                                void* context,
                                UA_Boolean,
                                const UA_NumericRange* range,
                                UA_DataValue* out)
    {
        auto& binding{ *static_cast<Binding*>(context) };
        if (range)
            return UA_STATUSCODE_BADINDEXRANGEINVALID;
        out->status = binding.owner->quality(binding.quality);
        out->hasStatus = true;
        UA_StatusCode result{};
        try {
            result = binding.encode(binding.owner->m_types, binding.value, &out->value);
        } catch (const StatusError& error) {
            result = error.code;
        } catch (const std::bad_alloc&) {
            result = UA_STATUSCODE_BADOUTOFMEMORY;
        } catch (...) {
            result = UA_STATUSCODE_BADINTERNALERROR;
        }
        out->hasValue = result == UA_STATUSCODE_GOOD;
        // DateTime zero is the OPC UA null timestamp. Mark it supplied so
        // open62541 does not substitute its unsynchronized wall clock when
        // reading a data source. Monotonic age/revision remain explicit nodes.
        out->sourceTimestamp = 0;
        out->hasSourceTimestamp = true;
        return result;
    }
    UA_StatusCode Runtime::quality(Quality policy) const
    {
        if (policy == Quality::Local)
            return UA_STATUSCODE_GOOD;
        if (!m_sequence)
            return UA_STATUSCODE_BADWAITINGFORINITIALDATA;
        if (!m_connected)
            return UA_STATUSCODE_BADNOCOMMUNICATION;
        if (!m_fresh)
            return UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE;
        if ((policy == Quality::Configured && !m_configured) ||
            (policy == Quality::RobotConfigured && !m_robotConfigured))
            return UA_STATUSCODE_BADCONFIGURATIONERROR;
        const bool valid{ policy == Quality::Axis1Feedback       ? m_feedback[0]
                          : policy == Quality::Axis2Feedback     ? m_feedback[1]
                          : policy == Quality::Axis3Feedback     ? m_feedback[2]
                          : policy == Quality::RobotFeedback     ? m_robotFeedback
                          : policy == Quality::CartesianFeedback ? m_cartesianFeedback
                          : policy == Quality::Motor1Feedback    ? m_motorFeedback[0]
                          : policy == Quality::Motor2Feedback    ? m_motorFeedback[1]
                          : policy == Quality::Motor3Feedback    ? m_motorFeedback[2]
                                                                 : true };
        return valid ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADNODATA;
    }
    void Runtime::update(const services::Snapshot& state)
    {
        m_model.update(state);
        m_connected = state.connected && !state.failed;
        m_fresh = state.fresh;
        m_sequence = state.sequence;
        for (unsigned i{}; i < 3; ++i)
            m_feedback[i] = state.axes[i].valid && state.configured && state.axes[i].referenced;
        m_robotFeedback = state.feedback_valid;
        m_cartesianFeedback = state.cartesian_feedback_valid;
        m_configured = state.configured;
        m_robotConfigured = state.robot_configured;
        for (unsigned i{}; i < 3; ++i)
            m_motorFeedback[i] = state.motor(i).valid;
    }
}
