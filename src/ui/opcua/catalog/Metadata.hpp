#pragma once
// Template implementations included by Wire.hpp after Types is complete.
namespace ui::opcua::catalog
{
    template<class T>
    void Types::property(std::string_view parent,
                         std::string_view title,
                         const T& value,
                         const UA_DataType* descriptor,
                         bool standard)
    {
        const auto text = path(parent, title);
        const auto id = ua_id(m_namespace, text.data());
        UA_NodeClass existing{};
        if (UA_Server_readNodeClass(m_server, id, &existing) == UA_STATUSCODE_GOOD) {
            UA_Variant v{};
            UA_Variant_setScalar(&v, const_cast<T*>(&value), descriptor);
            check(UA_Server_writeValue(m_server, id, v));
            return;
        }
        auto a = UA_VariableAttributes_default;
        a.displayName = ua_text(title);
        a.dataType = descriptor->typeId;
        a.valueRank = UA_VALUERANK_SCALAR;
        a.accessLevel = UA_ACCESSLEVELMASK_READ;
        UA_Variant_setScalar(&a.value, const_cast<T*>(&value), descriptor);
        check(UA_Server_addVariableNode(m_server,
                                        id,
                                        ua_id(m_namespace, parent),
                                        UA_NS0ID(HASPROPERTY),
                                        { standard ? UA_UInt16{ 0 } : m_namespace, ua_string(title) },
                                        UA_NS0ID(PROPERTYTYPE),
                                        a,
                                        nullptr,
                                        nullptr));
    }
    template<class T>
    const UA_DataType* Types::enumeration()
    {
        // Qualified names prevent unrelated State/Phase enums colliding. The
        // public manifest freezes this identity; clients use the namespace URI.
        constexpr auto title = std::meta::display_string_of(^^T);
        const auto name = path("Types/Enums", title);
        const auto id = ua_id(m_namespace, name.data());
        if (const auto* existing = UA_Server_findDataType(m_server, &id))
            return existing;
        constexpr auto names = pnm::meta::enumeration::enumerator_names<T>();
        constexpr auto values = pnm::meta::enumeration::underlying_enumerators<T>();
        std::array<UA_EnumField, names.size()> fields{};
        for (std::size_t i{}; i < fields.size(); ++i) {
            fields[i].name = ua_string(names[i]);
            fields[i].displayName = ua_text(names[i]);
            fields[i].value = values[i];
        }
        UA_EnumDescription description{};
        description.dataTypeId = id;
        description.name = { m_namespace, ua_string(title) };
        description.builtInType = 6;
        description.enumDefinition = { fields.size(), fields.data() };
        UA_ExtensionObject object{};
        UA_ExtensionObject_setValueNoDelete(&object, &description, &UA_TYPES[UA_TYPES_ENUMDESCRIPTION]);
        check(UA_Server_addDataTypeFromDescription(m_server, &object));
        auto a = UA_DataTypeAttributes_default;
        a.displayName = ua_text(title);
        check(UA_Server_addDataTypeNode(m_server,
                                        id,
                                        UA_NS0ID(ENUMERATION),
                                        UA_NS0ID(HASSUBTYPE),
                                        { m_namespace, ua_string(title) },
                                        a,
                                        nullptr,
                                        nullptr));
        return UA_Server_findDataType(m_server, &id);
    }
    template<class T>
    UA_StatusCode Types::definition(UA_Server* server, UA_UInt16 ns, UA_Variant* out) noexcept
    {
        try {
            Types types{ server, ns, {} };
            constexpr auto members = fields<T>();
            std::array<UA_StructureField, members.size()> fields{};
            std::array<UA_UInt32, members.size()> dimensions{};
            template for (constexpr auto i : std::views::iota(0UZ, members.size()))
            {
                using Value = typename[:std::meta::type_of(members[i]):];
                auto& field = fields[i];
                field.name = ua_string(std::meta::identifier_of(members[i]));
                static constexpr auto metadata = annotation<Field>(members[i]);
                field.description = ua_text(metadata->description);
                field.dataType = types.type<Value>()->typeId;
                field.valueRank = UA_VALUERANK_SCALAR;
                if constexpr (Array<Value>::value) {
                    if constexpr (std::same_as<typename Array<Value>::Element, char>)
                        field.maxStringLength = Array<Value>::extent - 1;
                    else {
                        field.valueRank = 1;
                        dimensions[i] = Array<Value>::extent;
                        field.arrayDimensionsSize = 1;
                        field.arrayDimensions = &dimensions[i];
                    }
                }
            }
            UA_StructureDefinition value{};
            value.defaultEncodingId = types.type<T>()->binaryEncodingId;
            value.baseDataType = UA_NS0ID(STRUCTURE);
            value.structureType = UA_STRUCTURETYPE_STRUCTURE;
            value.fieldsSize = fields.size();
            value.fields = fields.data();
            return UA_Variant_setScalarCopy(out, &value, &UA_TYPES[UA_TYPES_STRUCTUREDEFINITION]);
        } catch (const StatusError& e) {
            return e.code;
        } catch (const std::bad_alloc&) {
            return UA_STATUSCODE_BADOUTOFMEMORY;
        } catch (...) {
            return UA_STATUSCODE_BADINTERNALERROR;
        }
    }
    template<class T>
    void Types::describe(std::string_view id, Field field, std::optional<Bounds> bounds, bool structureField)
    {
        if (field.role == Role::Quantity) {
            const auto& definition{ engineering_unit_definition(field.unit, m_units) };
            const auto unit{ engineering_unit(field.unit, m_units) };
            property(id, "EngineeringUnits", unit, &UA_TYPES[UA_TYPES_EUINFORMATION]);
            if (!m_unit_namespace) {
                m_unit_namespace = UA_Server_addNamespace(m_server, UCUM_UNIT_NAMESPACE.data());
                if (!m_unit_namespace)
                    throw std::bad_alloc{};
            }
            const auto entry{ ua_id(m_unit_namespace, definition.id) };
            UA_NodeClass existing{};
            const auto status{ UA_Server_readNodeClass(m_server, entry, &existing) };
            if (status == UA_STATUSCODE_BADNODEIDUNKNOWN) {
                // One shared dictionary entry per used UCUM expression, not per
                // field. The exact expression is the NodeId, including slashes.
                auto attributes{ UA_ObjectAttributes_default };
                attributes.displayName = ua_text(definition.id);
                check(UA_Server_addObjectNode(m_server,
                                              entry,
                                              UA_NODEID_NULL,
                                              UA_NODEID_NULL,
                                              { m_unit_namespace, ua_string(definition.id) },
                                              UA_NODEID_NUMERIC(0, schema::SYNTAXREFERENCEENTRYTYPE),
                                              attributes,
                                              nullptr,
                                              nullptr));
            }
            else {
                check(status);
                if (existing != UA_NODECLASS_OBJECT)
                    throw std::logic_error("UCUM dictionary identity already belongs to a non-object node");
            }
            UA_ExpandedNodeId target{};
            target.nodeId = entry;
            const auto source{ path(id, "EngineeringUnits") };
            check(UA_Server_addReference(m_server,
                                         ua_id(m_namespace, source.data()),
                                         UA_NODEID_NUMERIC(0, schema::HASDICTIONARYENTRY),
                                         target,
                                         true));
        }
        // Validation limits are not EURange: EURange describes normal operation
        // and drives percent-deadband. Our limits are hard command input bounds.
        if (bounds) {
            const UA_Range range{ bounds->minimum, bounds->maximum };
            property(id, "AllowedRange", range, &UA_TYPES[UA_TYPES_RANGE], false);
        }
        if constexpr (Array<T>::value) {
            if constexpr (std::same_as<typename Array<T>::Element, char>) {
                const UA_UInt32 length = Array<T>::extent - 1;
                if (!structureField)
                    property(id, "MaxStringLength", length, &UA_TYPES[UA_TYPES_UINT32]);
            }
            else {
                if constexpr (Array<T>::bounded) {
                    const UA_UInt32 maximum = Array<T>::extent;
                    if (!structureField)
                        property(id, "MaxArrayLength", maximum, &UA_TYPES[UA_TYPES_UINT32]);
                }
                // Refinement applies equally to every structure in an array.
                using E = typename Array<T>::Element;
                if constexpr (has_refinement<E>()) {
                    refinement<E>();
                    const auto target = path(path("Types", annotation<Record>(^^E)->id).data(), "Refinement");
                    UA_ExpandedNodeId expanded{};
                    expanded.nodeId = ua_id(m_namespace, target.data());
                    check(UA_Server_addReference(m_server,
                                                 ua_id(m_namespace, id),
                                                 UA_NODEID_NUMERIC(0, schema::USESDATATYPEREFINEMENT),
                                                 expanded,
                                                 true));
                }
            }
        }
        else if constexpr (has_refinement<T>()) {
            refinement<T>();
            const auto target = path(path("Types", annotation<Record>(^^T)->id).data(), "Refinement");
            UA_ExpandedNodeId expanded{};
            expanded.nodeId = ua_id(m_namespace, target.data());
            check(UA_Server_addReference(m_server,
                                         ua_id(m_namespace, id),
                                         UA_NODEID_NUMERIC(0, schema::USESDATATYPEREFINEMENT),
                                         expanded,
                                         true));
        }
    }
    template<class T>
    void Types::refinement()
    {
        if constexpr (!has_refinement<T>())
            return;
        const auto* descriptor = type<T>();
        const auto typeText = path("Types", annotation<Record>(^^T)->id);
        const auto refText = path(typeText.data(), "Refinement");
        const auto refId = ua_id(m_namespace, refText.data());
        UA_NodeClass exists{};
        if (UA_Server_readNodeClass(m_server, refId, &exists) == UA_STATUSCODE_GOOD)
            return;
        auto a = UA_ObjectAttributes_default;
        a.displayName = ua_text("Refinement");
        check(UA_Server_addObjectNode(m_server,
                                      refId,
                                      UA_NODEID_NULL,
                                      UA_NODEID_NULL,
                                      { m_namespace, ua_string(refText.data()) },
                                      UA_NODEID_NUMERIC(0, schema::DATATYPEREFINEMENTTYPE),
                                      a,
                                      nullptr,
                                      nullptr));
        UA_ExpandedNodeId expanded{};
        expanded.nodeId = refId;
        check(UA_Server_addReference(
          m_server, descriptor->typeId, UA_NODEID_NUMERIC(0, schema::HASDATATYPEREFINEMENT), expanded, true));
        template for (constexpr auto member : fields<T>())
        {
            using Value = typename[:std::meta::type_of(member):];
            if constexpr (needs_metadata<Value>(*annotation<Field>(member), annotation<Bounds>(member), true))
                fieldDescription<member>(refText.data(), refId);
        }
    }
    // A separate call frame per field bounds Debug registration stack use;
    // template expansion must not retain one set of temporaries per field.
    template<std::meta::info Member>
    void Types::fieldDescription(std::string_view parent, const UA_NodeId& refId)
    {
        using Value = typename[:std::meta::type_of(Member):];
        static constexpr auto field = annotation<Field>(Member);
        const auto title = std::meta::identifier_of(Member);
        const auto fieldText = path(parent, title);
        auto attr = UA_VariableAttributes_default;
        attr.displayName = ua_text(title);
        attr.description = ua_text(field->description);
        attr.dataType = type<Value>()->typeId;
        attr.valueRank = UA_VALUERANK_SCALAR;
        attr.accessLevel = 0;
        UA_UInt32 extent{};
        if constexpr (Array<Value>::value) {
            if constexpr (!std::same_as<typename Array<Value>::Element, char>) {
                attr.valueRank = 1;
                extent = Array<Value>::extent;
                attr.arrayDimensions = &extent;
                attr.arrayDimensionsSize = 1;
            }
        }
        const auto node = ua_id(m_namespace, fieldText.data());
        check(UA_Server_addNode_begin(
          m_server,
          UA_NODECLASS_VARIABLE,
          node,
          refId,
          UA_NODEID_NUMERIC(0, schema::HASFIELDDESCRIPTION),
          { m_namespace, ua_string(title) },
          UA_NODEID_NUMERIC(
            0, field->role == Role::Quantity ? schema::ANALOGUNITTYPE : UA_NS0ID_BASEDATAVARIABLETYPE),
          &attr,
          &UA_TYPES[UA_TYPES_VARIABLEATTRIBUTES],
          nullptr,
          nullptr));
        describe<Value>(fieldText.data(), *field, annotation<Bounds>(Member), true);
        check(UA_Server_addNode_finish(m_server, node));
    }
    template<class T>
    void Types::argumentDescription(std::string_view parent,
                                    std::string_view title,
                                    Field field,
                                    std::optional<Bounds> bounds)
    {
        if (!needs_metadata<T>(field, bounds))
            return;
        const auto text = path(parent, title);
        auto a = UA_VariableAttributes_default;
        a.displayName = ua_text(title);
        a.description = ua_text(field.description);
        a.dataType = type<T>()->typeId;
        a.accessLevel = 0;
        a.valueRank = UA_VALUERANK_SCALAR;
        UA_UInt32 extent{};
        if constexpr (Array<T>::value)
            if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                a.valueRank = 1;
                extent = Array<T>::bounded ? 0 : Array<T>::extent;
                a.arrayDimensionsSize = 1;
                a.arrayDimensions = &extent;
            }
        const auto id = ua_id(m_namespace, text.data());
        check(UA_Server_addNode_begin(
          m_server,
          UA_NODECLASS_VARIABLE,
          id,
          ua_id(m_namespace, parent),
          UA_NODEID_NUMERIC(0, schema::HASARGUMENTDESCRIPTION),
          { m_namespace, ua_string(title) },
          UA_NODEID_NUMERIC(
            0, field.role == Role::Quantity ? schema::ANALOGUNITTYPE : UA_NS0ID_BASEDATAVARIABLETYPE),
          &a,
          &UA_TYPES[UA_TYPES_VARIABLEATTRIBUTES],
          nullptr,
          nullptr));
        describe<T>(text.data(), field, bounds);
        check(UA_Server_addNode_finish(m_server, id));
    }
}
