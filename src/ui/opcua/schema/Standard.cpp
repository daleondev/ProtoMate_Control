#include "Standard.hpp"
#include <cstdint>
#include <open62541/plugin/log.h>
#include <open62541/types_generated.h>

namespace ui::opcua::schema
{
    namespace
    {
        enum class StandardKind : std::uint8_t
        {
            UAReferenceType,
            UAObjectType,
            UAObject,
            UAVariableType,
            UAVariable,
            UADataType
        };
        struct StandardNode
        {
            const char *name, *description, *inverse;
            UA_UInt32 id, parent, relation, data_type;
            UA_Int32 rank;
            UA_UInt32 definition, rule;
            StandardKind kind;
            bool abstract;
        };
#include "StandardMetadata.inc"
        UA_LocalizedText text(const char* value)
        {
            // The C API borrows immutable names and copies them during node registration.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
            return UA_LOCALIZEDTEXT(const_cast<char*>("en"), const_cast<char*>(value));
        }
        UA_NodeId id(UA_UInt32 value) { return UA_NODEID_NUMERIC(0, value); }
    }
    UA_StatusCode install_standard_metadata(UA_Server* server)
    {
        for (const auto& n : STANDARD_NODES) {
            UA_NodeClass existing{};
            if (UA_Server_readNodeClass(server, id(n.id), &existing) == UA_STATUSCODE_GOOD) {
                continue;
            }
            // The C API copies this borrowed name before returning.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
            const auto name{ UA_QUALIFIEDNAME(0, const_cast<char*>(n.name)) };
            UA_StatusCode code{};
            switch (n.kind) {
                case StandardKind::UAReferenceType: {
                    auto a{ UA_ReferenceTypeAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    a.isAbstract = n.abstract;
                    a.inverseName = text(n.inverse);
                    code = UA_Server_addReferenceTypeNode(
                      server, id(n.id), id(n.parent), id(n.relation), name, a, nullptr, nullptr);
                    break;
                }
                case StandardKind::UAObjectType: {
                    auto a{ UA_ObjectTypeAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    a.isAbstract = n.abstract;
                    code = UA_Server_addObjectTypeNode(
                      server, id(n.id), id(n.parent), id(n.relation), name, a, nullptr, nullptr);
                    break;
                }
                case StandardKind::UAObject: {
                    auto a{ UA_ObjectAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    code = UA_Server_addObjectNode(
                      server,
                      id(n.id),
                      n.relation == UA_NS0ID_HASENCODING ? UA_NODEID_NULL : id(n.parent),
                      n.relation == UA_NS0ID_HASENCODING ? UA_NODEID_NULL : id(n.relation),
                      name,
                      id(n.definition),
                      a,
                      nullptr,
                      nullptr);
                    if (!code && n.relation == UA_NS0ID_HASENCODING) {
                        UA_ExpandedNodeId target{};
                        target.nodeId = id(n.id);
                        code = UA_Server_addReference(server, id(n.parent), id(n.relation), target, true);
                    }
                    break;
                }
                case StandardKind::UAVariableType: {
                    auto a{ UA_VariableTypeAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    a.isAbstract = n.abstract;
                    a.dataType = id(n.data_type);
                    a.valueRank = n.rank;
                    code = UA_Server_addVariableTypeNode(server,
                                                         id(n.id),
                                                         id(n.parent),
                                                         id(n.relation),
                                                         name,
                                                         UA_NODEID_NULL,
                                                         a,
                                                         nullptr,
                                                         nullptr);
                    break;
                }
                case StandardKind::UAVariable: {
                    auto a{ UA_VariableAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    a.dataType = id(n.data_type);
                    a.valueRank = n.rank;
                    a.accessLevel = UA_ACCESSLEVELMASK_READ;
                    code = UA_Server_addVariableNode(server,
                                                     id(n.id),
                                                     id(n.parent),
                                                     id(n.relation),
                                                     name,
                                                     id(n.definition),
                                                     a,
                                                     nullptr,
                                                     nullptr);
                    break;
                }
                case StandardKind::UADataType: {
                    auto a{ UA_DataTypeAttributes_default };
                    a.displayName = text(n.name);
                    a.description = text(n.description);
                    a.isAbstract = n.abstract;
                    code = UA_Server_addDataTypeNode(
                      server, id(n.id), id(n.parent), id(n.relation), name, a, nullptr, nullptr);
                    break;
                }
            }
            if (code) {
                // open62541's logger consumes this constant format string and typed arguments.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
                UA_LOG_ERROR(UA_Server_getConfig(server)->logging,
                             UA_LOGCATEGORY_SERVER,
                             "Standard metadata node %u (%s): %s",
                             n.id,
                             n.name,
                             UA_StatusCode_name(code));
                return code;
            }
            if (n.rule) {
                UA_ExpandedNodeId target{};
                target.nodeId = id(n.rule);
                code = UA_Server_addReference(server, id(n.id), id(UA_NS0ID_HASMODELLINGRULE), target, true);
                if (code) {
                    return code;
                }
            }
        }
        return UA_STATUSCODE_GOOD;
    }
}
