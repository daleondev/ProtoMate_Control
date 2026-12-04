#pragma once
// Template implementations included by Wire.hpp after Types is complete.
namespace ui::opcua::catalog
{
    template<class T>
    void Types::property(std::string_view parent,
                         std::string_view title,
                         T& value,
                         const UA_DataType* descriptor,
                         bool standard)
    {
        const auto text{ path(parent, title) };
        const auto id{ ua_id(m_namespace, text.data()) };
        UA_Variant borrowed{};
        UA_Variant_setScalar(&borrowed, &value, descriptor);
        borrowed.storageType = UA_VARIANT_DATA_NODELETE;
        UA_NodeClass existing{};
        const auto status{ UA_Server_readNodeClass(m_server, id, &existing) };
        if (status == UA_STATUSCODE_GOOD) {
            check(UA_Server_writeValue(m_server, id, borrowed));
            return;
        }
        if (status != UA_STATUSCODE_BADNODEIDUNKNOWN) {
            check(status);
        }
        auto a{ UA_VariableAttributes_default };
        a.displayName = ua_text(title);
        a.dataType = descriptor->typeId;
        a.valueRank = UA_VALUERANK_SCALAR;
        a.accessLevel = UA_ACCESSLEVELMASK_READ;
        a.value = borrowed;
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
        constexpr auto title{ ENUM_NAME<T> };
        const auto id{ ua_id(m_namespace, public_type_id<T>()) };
        constexpr auto names{ pnm::meta::enumeration::enumerator_names<T>() };
        constexpr auto values{ pnm::meta::enumeration::underlying_enumerators<T>() };
        std::array<UA_EnumField, names.size()> fields{};
        for (std::size_t i{}; i < fields.size(); ++i) {
            fields[i].name = ua_string(names[i]);
            fields[i].displayName = ua_text(names[i]);
            fields[i].value = values[i];
        }
        UA_EnumDescription description{};
        description.dataTypeId = id;
        description.name = { m_namespace, ua_string(title) };
        description.builtInType = UA_NS0ID_INT32;
        description.enumDefinition = { fields.size(), fields.data() };
        UA_ExtensionObject object{};
        UA_ExtensionObject_setValueNoDelete(&object, &description, &UA_TYPES[UA_TYPES_ENUMDESCRIPTION]);
        check(UA_Server_addDataTypeFromDescription(m_server, &object));
        auto a{ UA_DataTypeAttributes_default };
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
            constexpr auto members{ fields<T>() };
            std::array<UA_StructureField, members.size()> fields{};
            std::array<UA_UInt32, members.size()> dimensions{};
            template for (constexpr auto i : std::views::iota(0UZ, members.size()))
            {
                using Value = typename[:std::meta::type_of(members[i]):];
                auto& field{ fields[i] };
                constexpr auto name{ std::meta::identifier_of(members[i]) };
                field.name = ua_string(name);
                static constexpr auto metadata{ required_annotation<Field>(members[i]) };
                field.description = ua_text(metadata.description);
                field.dataType = types.type<Value>()->typeId;
                static constexpr auto shape{ value_shape<Value>() };
                field.valueRank = shape.rank();
                if constexpr (shape.string) {
                    field.maxStringLength = shape.maximum;
                }
                if constexpr (shape.array) {
                    dimensions[i] = shape.maximum;
                    field.arrayDimensionsSize = 1;
                    field.arrayDimensions = &dimensions[i];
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
    inline void Types::describeUnit(std::string_view id, Units unit_id)
    {
        const auto& definition{ engineering_unit_definition(unit_id, m_units) };
        auto unit{ engineering_unit(unit_id, m_units) };
        property(id, "EngineeringUnits", unit, &UA_TYPES[UA_TYPES_EUINFORMATION]);
        if (!m_unitNamespace) {
            m_unitNamespace = UA_Server_addNamespace(m_server, UCUM_UNIT_NAMESPACE);
            if (!m_unitNamespace) {
                throw std::bad_alloc{};
            }
        }
        const auto entry{ ua_id(m_unitNamespace, definition.id) };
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
                                          { m_unitNamespace, ua_string(definition.id) },
                                          UA_NODEID_NUMERIC(0, schema::SYNTAXREFERENCEENTRYTYPE),
                                          attributes,
                                          nullptr,
                                          nullptr));
        }
        else {
            check(status);
            if (existing != UA_NODECLASS_OBJECT) {
                throw std::logic_error("UCUM dictionary identity already belongs to a non-object node");
            }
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
    template<class T>
    void Types::describe(std::string_view id, Field field, std::optional<Bounds> bounds, bool structure_field)
    {
        field = metadata_for<T>(field);
        if (field.role == Role::Quantity) {
            describeUnit(id, field.unit);
        }
        // Validation limits are not EURange: EURange describes normal operation
        // and drives percent-deadband. Our limits are hard command input bounds.
        if (bounds) {
            UA_Range range{ bounds->minimum, bounds->maximum };
            property(id, "AllowedRange", range, &UA_TYPES[UA_TYPES_RANGE], false);
        }
        if constexpr (Array<T>::value) {
            if constexpr (std::same_as<typename Array<T>::Element, char>) {
                UA_UInt32 length{ Array<T>::EXTENT - 1 };
                if (!structure_field) {
                    property(id, "MaxStringLength", length, &UA_TYPES[UA_TYPES_UINT32]);
                }
            }
            else {
                if constexpr (Array<T>::BOUNDED) {
                    UA_UInt32 maximum{ Array<T>::EXTENT };
                    if (!structure_field) {
                        property(id, "MaxArrayLength", maximum, &UA_TYPES[UA_TYPES_UINT32]);
                    }
                }
                // Refinement applies equally to every structure in an array.
                using E = typename Array<T>::Element;
                if constexpr (has_refinement<E>()) {
                    refinement<E>();
                    constexpr auto target{ std::define_static_string(
                      node_path(public_type_id<E>(), "Refinement")) };
                    UA_ExpandedNodeId expanded{};
                    expanded.nodeId = ua_id(m_namespace, target);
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
            constexpr auto target{ std::define_static_string(node_path(public_type_id<T>(), "Refinement")) };
            UA_ExpandedNodeId expanded{};
            expanded.nodeId = ua_id(m_namespace, target);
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
        if constexpr (!has_refinement<T>()) {
            return;
        }
        auto* slot{ cacheSlot<T>() };
        if (slot && slot->refinement) {
            return;
        }
        const auto* descriptor{ type<T>() };
        constexpr auto ref_text{ std::define_static_string(node_path(public_type_id<T>(), "Refinement")) };
        const auto ref_id{ ua_id(m_namespace, ref_text) };
        UA_NodeClass exists{};
        if (UA_Server_readNodeClass(m_server, ref_id, &exists) == UA_STATUSCODE_GOOD) {
            return;
        }
        auto a{ UA_ObjectAttributes_default };
        a.displayName = ua_text("Refinement");
        check(UA_Server_addObjectNode(m_server,
                                      ref_id,
                                      UA_NODEID_NULL,
                                      UA_NODEID_NULL,
                                      { m_namespace, ua_string(ref_text) },
                                      UA_NODEID_NUMERIC(0, schema::DATATYPEREFINEMENTTYPE),
                                      a,
                                      nullptr,
                                      nullptr));
        UA_ExpandedNodeId expanded{};
        expanded.nodeId = ref_id;
        check(UA_Server_addReference(
          m_server, descriptor->typeId, UA_NODEID_NUMERIC(0, schema::HASDATATYPEREFINEMENT), expanded, true));
        template for (constexpr auto member : fields<T>())
        {
            using Value = typename[:std::meta::type_of(member):];
            if constexpr (needs_metadata<Value>(
                            required_annotation<Field>(member), annotation<Bounds>(member), true)) {
                fieldDescription<member>(ref_text, ref_id);
            }
        }
        if (slot) {
            slot->refinement = true;
        }
    }
    // A separate call frame per field bounds Debug registration stack use;
    // template expansion must not retain one set of temporaries per field.
    template<std::meta::info Member>
    void Types::fieldDescription(std::string_view parent, const UA_NodeId& ref_id)
    {
        using Value = typename[:std::meta::type_of(Member):];
        static constexpr auto field{ field_metadata<Member>() };
        constexpr auto title{ ExportedField<Member>::NAME };
        const auto field_text{ path(parent, title) };
        auto attr{ UA_VariableAttributes_default };
        attr.displayName = ua_text(title);
        attr.description = ua_text(field.description);
        attr.dataType = type<Value>()->typeId;
        constexpr auto shape{ value_shape<Value>() };
        attr.valueRank = shape.rank();
        attr.accessLevel = 0;
        UA_UInt32 extent{ shape.maximum };
        if constexpr (shape.array) {
            attr.arrayDimensions = &extent;
            attr.arrayDimensionsSize = 1;
        }
        const auto node{ ua_id(m_namespace, field_text.data()) };
        check(UA_Server_addNode_begin(
          m_server,
          UA_NODECLASS_VARIABLE,
          node,
          ref_id,
          UA_NODEID_NUMERIC(0, schema::HASFIELDDESCRIPTION),
          { m_namespace, ua_string(title) },
          UA_NODEID_NUMERIC(
            0, field.role == Role::Quantity ? schema::ANALOGUNITTYPE : UA_NS0ID_BASEDATAVARIABLETYPE),
          &attr,
          &UA_TYPES[UA_TYPES_VARIABLEATTRIBUTES],
          nullptr,
          nullptr));
        describe<Value>(field_text.data(), field, ExportedField<Member>::BOUNDS, true);
        check(UA_Server_addNode_finish(m_server, node));
    }
    template<class T>
    void Types::argumentDescription(std::string_view parent,
                                    std::string_view title,
                                    Field field,
                                    std::optional<Bounds> bounds)
    {
        field = metadata_for<T>(field);
        if (!needs_metadata<T>(field, bounds)) {
            return;
        }
        const auto text{ path(parent, title) };
        auto a{ UA_VariableAttributes_default };
        a.displayName = ua_text(title);
        a.description = ua_text(field.description);
        a.dataType = type<T>()->typeId;
        a.accessLevel = 0;
        constexpr auto shape{ value_shape<T>() };
        a.valueRank = shape.rank();
        UA_UInt32 extent{ shape.dimension() };
        if constexpr (shape.array) {
            a.arrayDimensionsSize = 1;
            a.arrayDimensions = &extent;
        }
        const auto id{ ua_id(m_namespace, text.data()) };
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
