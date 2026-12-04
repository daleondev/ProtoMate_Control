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
    template<Units Unit, class T>
    void Runtime::variable(T& value,
                           NodeLocation location,
                           const Variable& annotation,
                           std::optional<Bounds> bounds)
    {
        constexpr auto shape{ value_shape<T>() };
        installVariable({ this,
                          &value,
                          [](Types& types, const void* source, UA_Variant* out) {
            return types.variant<T, Unit>(*static_cast<const T*>(source), *out);
        },
                          annotation.quality },
                        m_types.type<T>(),
                        shape.array,
                        shape.dimension(),
                        location,
                        annotation);
        check(m_error);
        Field field{ annotation.description };
        field.unit = annotation.unit;
        field.role = annotation.role;
        m_types.describe<T>(location.id, field, bounds);
        check(UA_Server_addNode_finish(m_server, ua_id(m_namespace, location.id)));
    }
    UA_StatusCode Runtime::install()
    {
        static_assert(valid_schema<Model>());
        m_error = ui::opcua::schema::install_standard_metadata(m_server);
        if (m_error) {
            return m_error;
        }
        auto attributes{ UA_ObjectAttributes_default };
        attributes.displayName = ua_text(MODEL_ROOT);
        attributes.description = ua_text("ProtoMate control v1");
        m_error = UA_Server_addObjectNode(m_server,
                                          ua_id(m_namespace, MODEL_ROOT),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
                                          { m_namespace, ua_string(MODEL_ROOT) },
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE),
                                          attributes,
                                          nullptr,
                                          nullptr);
        std::string_view stage{ "objects and methods" };
        if (m_error == UA_STATUSCODE_GOOD) {
            try {
                template for (constexpr auto type : reachable_types<Model>())
                {
                    constexpr auto type_name{ std::meta::display_string_of(type) };
                    stage = type_name;
                    m_types.type<typename[:type:]>();
                    if constexpr (catalog::annotation<Record>(type)) {
                        m_types.refinement<typename[:type:]>();
                    }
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
            const auto memory{ opcua_memory_stats() };
            pnm::log::error("OPC UA catalog failed at {}: {}; arena {}/{} bytes, peak {}",
                            stage,
                            UA_StatusCode_name(m_error),
                            memory.used,
                            memory.capacity,
                            memory.peak);
        }
        return m_error;
    }
    void Runtime::object(NodeLocation location, const Object& annotation)
    {
        auto attributes{ UA_ObjectAttributes_default };
        attributes.displayName = ua_text(location.name);
        attributes.description = ua_text(annotation.description);
        check(UA_Server_addObjectNode(m_server,
                                      ua_id(m_namespace, location.id),
                                      ua_id(m_namespace, location.parent),
                                      UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT),
                                      { m_namespace, ua_string(location.name) },
                                      UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE),
                                      attributes,
                                      nullptr,
                                      nullptr));
    }
    void Runtime::installVariable(Binding binding,
                                  const UA_DataType* datatype,
                                  bool array,
                                  std::size_t extent,
                                  NodeLocation location,
                                  const Variable& annotation)
    {
        if (m_error) {
            return;
        }
        if (m_count == m_bindings.size()) {
            m_error = UA_STATUSCODE_BADOUTOFMEMORY;
            return;
        }
        auto& stored{ m_bindings[m_count++] };
        stored = binding;
        auto attributes{ UA_VariableAttributes_default };
        attributes.displayName = ua_text(location.name);
        attributes.description = ua_text(annotation.description);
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
        const auto definition{ annotation.role == Role::Quantity ? ui::opcua::schema::ANALOGUNITTYPE
                                                                 : UA_NS0ID_BASEDATAVARIABLETYPE };
        m_error = UA_Server_addNode_begin(m_server,
                                          UA_NODECLASS_VARIABLE,
                                          ua_id(m_namespace, location.id),
                                          ua_id(m_namespace, location.parent),
                                          UA_NS0ID(HASCOMPONENT),
                                          { m_namespace, ua_string(location.name) },
                                          UA_NODEID_NUMERIC(0, definition),
                                          &attributes,
                                          &UA_TYPES[UA_TYPES_VARIABLEATTRIBUTES],
                                          &stored,
                                          nullptr);
        if (!m_error) {
            m_error = UA_Server_setVariableNode_dataSource(m_server, ua_id(m_namespace, location.id), source);
        }
        if (m_error) {
            pnm::log::error("OPC UA node {}: {}", location.id, UA_StatusCode_name(m_error));
        }
    }

    UA_StatusCode Runtime::read(UA_Server* /*unused*/,
                                const UA_NodeId* /*unused*/,
                                void* /*unused*/,
                                const UA_NodeId* /*unused*/,
                                void* context,
                                UA_Boolean /*unused*/,
                                const UA_NumericRange* range,
                                UA_DataValue* out)
    {
        auto& binding{ *static_cast<Binding*>(context) };
        if (range) {
            return UA_STATUSCODE_BADINDEXRANGEINVALID;
        }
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
        if (policy == Quality::Local) {
            return UA_STATUSCODE_GOOD;
        }
        if (!m_sequence) {
            return UA_STATUSCODE_BADWAITINGFORINITIALDATA;
        }
        if (!m_connected) {
            return UA_STATUSCODE_BADNOCOMMUNICATION;
        }
        if (!m_fresh) {
            return UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE;
        }
        if ((policy == Quality::Configured && !m_configured) ||
            (policy == Quality::RobotConfigured && !m_robotConfigured)) {
            return UA_STATUSCODE_BADCONFIGURATIONERROR;
        }
        const auto feedback_status{ [](bool valid) {
            return valid ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADNODATA;
        } };
        switch (policy) {
            case Quality::Axis1Feedback:
                return feedback_status(m_feedback[0]);
            case Quality::Axis2Feedback:
                return feedback_status(m_feedback[1]);
            case Quality::Axis3Feedback:
                return feedback_status(m_feedback[2]);
            case Quality::RobotFeedback:
                return feedback_status(m_robotFeedback);
            case Quality::CartesianFeedback:
                return feedback_status(m_cartesianFeedback);
            case Quality::Motor1Feedback:
                return feedback_status(m_motorFeedback[0]);
            case Quality::Motor2Feedback:
                return feedback_status(m_motorFeedback[1]);
            case Quality::Motor3Feedback:
                return feedback_status(m_motorFeedback[2]);
            default:
                return UA_STATUSCODE_GOOD;
        }
    }
    void Runtime::update(const services::Snapshot& state)
    {
        m_model.update(state);
        m_connected = state.connected && !state.failed;
        m_fresh = state.fresh;
        m_sequence = state.sequence;
        for (unsigned i{}; i < 3; ++i) {
            m_feedback[i] = state.axes[i].valid && state.configured && state.axes[i].referenced;
        }
        m_robotFeedback = state.feedback_valid;
        m_cartesianFeedback = state.cartesian_feedback_valid;
        m_configured = state.configured;
        m_robotConfigured = state.robot_configured;
        for (unsigned i{}; i < 3; ++i) {
            m_motorFeedback[i] = state.motor(i).valid;
        }
    }
}
