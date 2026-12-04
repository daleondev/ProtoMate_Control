#pragma once
#include "../schema/Standard.hpp"
#include "../schema/TypeDefinition.h"
#include "../util/Utf8.hpp"
#include "EngineeringUnits.hpp"
#include "Schema.hpp"
#include "UaText.hpp"
#include "Values.hpp"
#include <algorithm>
#include <cmath>
#include <experimental/scope>
#include <limits>
#include <open62541/server.h>
#include <stdexcept>

namespace ui::opcua::catalog
{
    template<class T>
    struct Wire;
    template<class T>
    struct Sequence
    {
        std::size_t size{};
        T* data{};
    };
    template<class T>
        requires(std::is_arithmetic_v<T> || std::is_enum_v<T>)
    struct Wire<T>
    {
        using Type = std::conditional_t<std::is_enum_v<T>, UA_Int32, T>;
    };
    template<pnm::units::IsQuantity T>
    struct Wire<T>
    {
        using Type = UA_Double;
    };
    template<std::size_t N>
    struct Wire<std::array<char, N>>
    {
        using Type = UA_String;
    };
    template<class T, std::size_t N>
        requires(!std::same_as<T, char>)
    struct Wire<std::array<T, N>>
    {
        using Type = Sequence<typename Wire<T>::Type>;
    };
    template<class T, std::size_t N>
    struct Wire<BoundedSequence<T, N>>
    {
        using Type = Sequence<typename Wire<T>::Type>;
    };
    template<class T>
        requires(annotation<Record>(^^T).has_value())
    struct Wire<T>
    {
        struct Type;
        consteval
        {
            static constexpr auto source{ fields<T>() };
            std::vector<std::meta::info> members{};
            template for (constexpr auto field : source)
            {
                static_assert(annotation<Field>(field).has_value(),
                              "Every wire record field must be explicitly exported");
                using Value = typename[:std::meta::type_of(field):];
                constexpr bool numeric{ [] {
                    if constexpr (Array<Value>::value) {
                        return std::is_floating_point_v<typename Array<Value>::Element> ||
                               pnm::units::IsQuantity<typename Array<Value>::Element>;
                    }
                    else {
                        return (std::is_floating_point_v<Value> || pnm::units::IsQuantity<Value>);
                    }
                }() };
                static_assert(!required_annotation<Record>(^^T).input || !numeric ||
                                annotation<Bounds>(field).has_value(),
                              "Input numeric fields require explicit bounds");
                members.push_back(std::meta::data_member_spec(^^typename Wire<Value>::Type,
                                                              {
                                                                .name = std::meta::identifier_of(field) }));
            }
            std::meta::define_aggregate(^^Type, members);
        }
    };
    inline bool missing_array_data(const void* data) noexcept
    {
        // The C library uses a distinguished pointer to represent an empty array.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast)
        return !data || data == UA_EMPTY_ARRAY_SENTINEL;
    }
    class StatusError : public std::exception
    {
      public:
        explicit StatusError(UA_StatusCode value)
          : code{ value }
        {
        }
        const char* what() const noexcept override { return UA_StatusCode_name(code); }
        UA_StatusCode code;
    };
    inline void check(UA_StatusCode code)
    {
        if (code) {
            throw StatusError(code);
        }
    }

    // Separate generated UA layouts are populated field by field. Native
    // application records, pointers and std::array layouts never go on the wire.
    struct RegisteredType
    {
        const void* key{};
        const UA_DataType* descriptor{};
        bool refinement{};
    };

    class Types
    {
      public:
        Types(UA_Server* server,
              UA_UInt16 ns,
              std::span<const EngineeringUnit> units = ENGINEERING_UNITS,
              std::span<RegisteredType> cache = {})
          : m_server{ server }
          , m_namespace{ ns }
          , m_units{ units }
          , m_cache{ cache }
        {
        }
        template<class T>
        const UA_DataType* type()
        {
            constexpr auto shape{ value_shape<T>() };
            if constexpr (shape.array) {
                return type<typename Array<T>::Element>();
            }
            else if constexpr (shape.scalar == Scalar::Double) {
                return &UA_TYPES[UA_TYPES_DOUBLE];
            }
            else if constexpr (shape.scalar == Scalar::Boolean) {
                return &UA_TYPES[UA_TYPES_BOOLEAN];
            }
            else if constexpr (shape.scalar == Scalar::UInt64) {
                return &UA_TYPES[UA_TYPES_UINT64];
            }
            else if constexpr (shape.scalar == Scalar::UInt32) {
                return &UA_TYPES[UA_TYPES_UINT32];
            }
            else if constexpr (shape.scalar == Scalar::Int32) {
                return &UA_TYPES[UA_TYPES_INT32];
            }
            else if constexpr (shape.scalar == Scalar::String) {
                return &UA_TYPES[UA_TYPES_STRING];
            }
            else {
                auto* slot{ cacheSlot<T>() };
                if (slot && slot->descriptor) {
                    return slot->descriptor;
                }
                // DataTypeDefinition readers have no application cache. Resolve their installed
                // descriptors here so a normal read never enters the larger registration frame.
                const auto id{ ua_id(m_namespace, public_type_id<T>()) };
                const auto* descriptor{ UA_Server_findDataType(m_server, &id) };
                if (!descriptor) {
                    if constexpr (shape.scalar == Scalar::Enumeration) {
                        descriptor = enumeration<T>();
                    }
                    else {
                        descriptor = record<T>();
                    }
                }
                if (!descriptor) {
                    throw StatusError(UA_STATUSCODE_BADDATATYPEIDUNKNOWN);
                }
                if (slot) {
                    slot->descriptor = descriptor;
                }
                return descriptor;
            }
        }
        template<class T, Units Unit = value_unit<T>()>
        UA_StatusCode encode(const T& from, typename Wire<T>::Type& to)
        {
            if constexpr (pnm::units::IsQuantity<T>) {
                to = to_wire<Unit>(from);
            }
            else if constexpr (std::is_enum_v<T>) {
                to = static_cast<UA_Int32>(from);
            }
            else if constexpr (std::is_arithmetic_v<T>) {
                to = from;
            }
            else if constexpr (Array<T>::value) {
                return encodeArray<T, Unit>(from, to);
            }
            else {
                static constexpr auto source{ fields<T>() };
                static constexpr auto target{ fields<typename Wire<T>::Type>() };
                template for (constexpr auto i : std::views::iota(0UZ, source.size()))
                {
                    using Value = typename[:std::meta::type_of(source[i]):];
                    constexpr auto field{ field_metadata<source[i]>() };
                    if (auto code{ encode<Value, field.unit>(from.[:source[i]:], to.[:target[i]:]) }; code) {
                        return code;
                    }
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T, Units Unit = value_unit<T>()>
        UA_StatusCode variant(const T& value, UA_Variant& output)
        {
            const auto* descriptor{ type<T>() };
            if constexpr (Array<T>::value) {
                if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                    typename Wire<T>::Type wire{};
                    std::experimental::scope_exit cleanup{ [&] {
                        UA_Array_delete(wire.data, wire.size, descriptor);
                    } };
                    const auto code{ encode<T, Unit>(value, wire) };
                    if (code) {
                        return code;
                    }
                    UA_Variant_setArray(&output, wire.data, wire.size, descriptor);
                    cleanup.release();
                    return UA_STATUSCODE_GOOD;
                }
            }
            auto* wire{ static_cast<typename Wire<T>::Type*>(UA_new(descriptor)) };
            if (!wire) {
                return UA_STATUSCODE_BADOUTOFMEMORY;
            }
            std::experimental::scope_exit cleanup{ [&] { UA_delete(wire, descriptor); } };
            const auto code{ encode<T, Unit>(value, *wire) };
            if (code) {
                return code;
            }
            UA_Variant_setScalar(&output, wire, descriptor);
            cleanup.release();
            return UA_STATUSCODE_GOOD;
        }
        template<class T, Units Unit = value_unit<T>()>
        UA_StatusCode decodeInto(const typename Wire<T>::Type& from, T& to, std::optional<Bounds> bounds = {})
        {
            // Validate the received public number before any change of physical unit.
            if constexpr (NUMERIC<T>) {
                if (bounds && (from < bounds->minimum || from > bounds->maximum)) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
            }
            if constexpr (pnm::units::IsQuantity<T>) {
                if (!std::isfinite(from)) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                to = from_wire<Unit>(from);
            }
            else if constexpr (std::is_enum_v<T>) {
                constexpr auto values{ pnm::meta::enumeration::underlying_enumerators<T>() };
                if (std::ranges::find(values, from) == values.end()) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                to = static_cast<T>(from);
            }
            else if constexpr (std::is_arithmetic_v<T>) {
                if constexpr (std::is_floating_point_v<T>) {
                    if (!std::isfinite(from)) {
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    }
                }
                to = from;
            }
            else if constexpr (Array<T>::value) {
                return decodeArray<T, Unit>(from, to, bounds);
            }
            else {
                static constexpr auto source{ fields<typename Wire<T>::Type>() };
                static constexpr auto target{ fields<T>() };
                template for (constexpr auto i : std::views::iota(0UZ, target.size()))
                {
                    using Field = ExportedField<target[i]>;
                    if (auto code{ decodeInto<typename Field::Value, Field::METADATA.unit>(
                          from.[:source[i]:], to.[:target[i]:], Field::BOUNDS) };
                        code) {
                        return code;
                    }
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T, Units Unit = value_unit<T>()>
        UA_StatusCode decode(const typename Wire<T>::Type& from, T& result, std::optional<Bounds> bounds = {})
        {
            T candidate{};
            const auto status{ decodeInto<T, Unit>(from, candidate, bounds) };
            if (!status) {
                result = candidate;
            }
            return status;
        }
        template<class T, Units Unit = value_unit<T>()>
        UA_StatusCode extract(const UA_Variant& input, T& result, std::optional<Bounds> bounds = {})
        {
            const auto* descriptor{ type<T>() };
            if (input.arrayDimensionsSize > 1 ||
                (input.arrayDimensionsSize && (missing_array_data(input.arrayDimensions) ||
                                               input.arrayDimensions[0] != input.arrayLength))) {
                return UA_STATUSCODE_BADTYPEMISMATCH;
            }
            if constexpr (Array<T>::value) {
                if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                    if (!UA_Variant_hasArrayType(&input, descriptor)) {
                        return UA_STATUSCODE_BADTYPEMISMATCH;
                    }
                    typename Wire<T>::Type array{
                        input.arrayLength,
                        static_cast<typename Wire<typename Array<T>::Element>::Type*>(input.data)
                    };
                    return decode<T, Unit>(array, result, bounds);
                }
            }
            if (input.arrayDimensionsSize || !UA_Variant_hasScalarType(&input, descriptor) || !input.data) {
                return UA_STATUSCODE_BADTYPEMISMATCH;
            }
            return decode<T, Unit>(*static_cast<const typename Wire<T>::Type*>(input.data), result, bounds);
        }
        template<class T>
        void describe(std::string_view id,
                      Field field,
                      std::optional<Bounds> bounds = {},
                      bool structure_field = false);
        template<class T>
        void refinement();
        template<class T>
        void argumentDescription(std::string_view parent,
                                 std::string_view title,
                                 Field field,
                                 std::optional<Bounds> bounds = {});
        template<class T>
        void property(std::string_view parent,
                      std::string_view title,
                      T& value,
                      const UA_DataType* descriptor,
                      bool standard = true);

      private:
        void describeUnit(std::string_view id, Units unit);
        template<class T, Units Unit>
        UA_StatusCode decodeArray(const typename Wire<T>::Type& from, T& to, std::optional<Bounds> bounds)
        {
            using Element = typename Array<T>::Element;
            if constexpr (std::same_as<Element, char>) {
                if (from.length >= to.size() || (from.length && missing_array_data(from.data))) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                if (!::ui::opcua::util::valid_utf8({ from.data, from.length })) {
                    return UA_STATUSCODE_BADINVALIDARGUMENT;
                }
                to.fill(0);
                if (from.length) {
                    std::copy_n(from.data, from.length, to.begin());
                }
            }
            else {
                if constexpr (Array<T>::BOUNDED) {
                    if (from.size > Array<T>::EXTENT) {
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    }
                    to.count = from.size;
                }
                else if (from.size != to.size()) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                if (from.size && missing_array_data(from.data)) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                for (unsigned i{}; i < to.size(); ++i) {
                    if (auto code{ decodeInto<Element, Unit>(from.data[i], to[i], bounds) }; code) {
                        return code;
                    }
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T, Units Unit>
        UA_StatusCode encodeArray(const T& from, typename Wire<T>::Type& to)
        {
            using Element = typename Array<T>::Element;
            if constexpr (std::same_as<Element, char>) {
                const auto end{ std::ranges::find(from, '\0') };
                if (end == from.end()) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                const auto text{ ua_string({ from.data(), static_cast<std::size_t>(end - from.begin()) }) };
                if (!::ui::opcua::util::valid_utf8({ text.data, text.length })) {
                    return UA_STATUSCODE_BADINVALIDARGUMENT;
                }
                return UA_String_copy(&text, &to);
            }
            else {
                if (from.size() > Array<T>::EXTENT) {
                    return UA_STATUSCODE_BADOUTOFRANGE;
                }
                to.data =
                  static_cast<typename Wire<Element>::Type*>(UA_Array_new(from.size(), type<Element>()));
                if (!to.data) {
                    return UA_STATUSCODE_BADOUTOFMEMORY;
                }
                to.size = from.size();
                for (unsigned i{}; i < from.size(); ++i) {
                    if (auto code{ encode<Element, Unit>(from[i], to.data[i]) }; code) {
                        return code;
                    }
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T>
        static constexpr std::byte TYPE_KEY{};
        template<class T>
        RegisteredType* cacheSlot()
        {
            for (auto& entry : m_cache) {
                if (!entry.key) {
                    entry.key = &TYPE_KEY<T>;
                }
                if (entry.key == &TYPE_KEY<T>) {
                    return &entry;
                }
            }
            return nullptr;
        }
        template<std::meta::info Member>
        void fieldDescription(std::string_view parent, const UA_NodeId& ref_id);
        template<class T>
        const UA_DataType* enumeration();
        template<class T>
        static UA_StatusCode definition(UA_Server* /*server*/,
                                        UA_UInt16 /*ns*/,
                                        UA_Variant* /*out*/) noexcept;
        template<class T>
        const UA_DataType* record()
        {
            constexpr auto metadata{ required_annotation<Record>(^^T) };
            constexpr auto id_text{ public_type_id<T>() };
            const auto id{ ua_id(m_namespace, id_text) };
            using Representation = typename Wire<T>::Type;
            static_assert(sizeof(Representation) <= std::numeric_limits<UA_UInt16>::max());
            static constexpr auto native{ fields<T>() };
            static constexpr auto wire{ fields<Representation>() };
            static_assert(native.size() <= std::numeric_limits<UA_Byte>::max());
            std::array<UA_DataTypeMember, native.size()> members{};
            std::size_t preceding{};
            template for (constexpr auto i : std::views::iota(0UZ, native.size()))
            {
                using Value = typename[:std::meta::type_of(native[i]):];
                constexpr auto offset{ std::meta::offset_of(wire[i]).bytes };
                auto& member{ members[i] };
                constexpr auto name{ std::define_static_string(std::meta::identifier_of(native[i])) };
                member.memberName = name;
                member.memberType = type<Value>();
                constexpr unsigned padding_bits{ 6 }; // UA_DataTypeMember::padding bit-field width.
                if (offset - preceding >= (1U << padding_bits)) {
                    throw std::logic_error("Unsupported UA member alignment");
                }
                member.padding = offset - preceding;
                member.isArray = value_shape<Value>().array;
                preceding = offset + sizeof(typename Wire<Value>::Type);
            }
            constexpr auto binary_text{ std::define_static_string(node_path(id_text, "DefaultBinary")) };
            UA_DataType descriptor{};
            descriptor.typeName = std::define_static_string(std::string_view(metadata.id));
            descriptor.typeId = id;
            descriptor.binaryEncodingId = ua_id(m_namespace, binary_text);
            descriptor.memSize = sizeof(Representation);
            descriptor.typeKind = UA_DATATYPEKIND_STRUCTURE;
            descriptor.membersSize = members.size();
            descriptor.members = members.data();
            check(UA_Server_addDataType(m_server, UA_NODEID_NUMERIC(0, UA_NS0ID_STRUCTURE), &descriptor));
            static const ProtoMateTypeDefinition definition_context{ definition<T> };
            auto attributes{ UA_DataTypeAttributes_default };
            attributes.displayName = ua_text(metadata.id);
            check(
              UA_Server_addDataTypeNode(m_server,
                                        id,
                                        UA_NODEID_NUMERIC(0, UA_NS0ID_STRUCTURE),
                                        UA_NODEID_NUMERIC(0, UA_NS0ID_HASSUBTYPE),
                                        { m_namespace, ua_string(metadata.id) },
                                        attributes,
                                        // open62541 retains an opaque pointer; the definition callback only
                                        // reads it. NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
                                        const_cast<ProtoMateTypeDefinition*>(&definition_context),
                                        nullptr));
            auto encoding{ UA_ObjectAttributes_default };
            encoding.displayName = ua_text("Default Binary");
            check(UA_Server_addObjectNode(m_server,
                                          descriptor.binaryEncodingId,
                                          UA_NODEID_NULL,
                                          UA_NODEID_NULL,
                                          { 0, ua_string("Default Binary") },
                                          UA_NODEID_NUMERIC(0, UA_NS0ID_DATATYPEENCODINGTYPE),
                                          encoding,
                                          nullptr,
                                          nullptr));
            UA_ExpandedNodeId encoded{};
            encoded.nodeId = descriptor.binaryEncodingId;
            check(UA_Server_addReference(
              m_server, id, UA_NODEID_NUMERIC(0, UA_NS0ID_HASENCODING), encoded, true));
            return UA_Server_findDataType(m_server, &id);
        }
        UA_Server* m_server;
        UA_UInt16 m_namespace;
        std::span<const EngineeringUnit> m_units;
        std::span<RegisteredType> m_cache;
        UA_UInt16 m_unitNamespace{};
    };
}

#include "Metadata.hpp"
