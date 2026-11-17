#pragma once
#include "../schema/Standard.hpp"
#include "../schema/TypeDefinition.h"
#include "../util/Utf8.hpp"
#include "EngineeringUnits.hpp"
#include "Schema.hpp"
#include "Values.hpp"
#include <algorithm>
#include <cmath>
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
    template<Units U>
    struct Wire<Measure<U>>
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
            std::vector<std::meta::info> members;
            template for (constexpr auto field : source)
            {
                static_assert(annotation<Field>(field).has_value(),
                              "Every wire record field must be explicitly exported");
                using Value = typename[:std::meta::type_of(field):];
                constexpr bool numeric{ [] {
                    if constexpr (Array<Value>::value)
                        return std::is_floating_point_v<typename Array<Value>::Element> ||
                               IsMeasure<typename Array<Value>::Element>::value;
                    else
                        return (std::is_floating_point_v<Value> || IsMeasure<Value>::value);
                }() };
                static_assert(!annotation<Record>(^^T)->input || !numeric ||
                                annotation<Bounds>(field).has_value(),
                              "Input numeric fields require explicit bounds");
                members.push_back(std::meta::data_member_spec(^^typename Wire<Value>::Type,
                                                              {
                                                                .name = std::meta::identifier_of(field) }));
            }
            std::meta::define_aggregate(^^Type, members);
        }
    };
    inline UA_String ua_string(std::string_view value)
    {
        return { value.size(), reinterpret_cast<UA_Byte*>(const_cast<char*>(value.data())) };
    }
    inline UA_NodeId ua_id(UA_UInt16 ns, std::string_view value)
    {
        UA_NodeId id{};
        id.namespaceIndex = ns;
        id.identifierType = UA_NODEIDTYPE_STRING;
        id.identifier.string = ua_string(value);
        return id;
    }
    inline UA_LocalizedText ua_text(std::string_view value) { return { ua_string("en"), ua_string(value) }; }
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
        if (code)
            throw StatusError(code);
    }

    // Separate generated UA layouts are populated field by field. Native
    // application records, pointers and std::array layouts never go on the wire.
    class Types
    {
      public:
        Types(UA_Server* server, UA_UInt16 ns, std::span<const EngineeringUnit> units = ENGINEERING_UNITS)
          : m_server{ server }
          , m_namespace{ ns }
          , m_units{ units }
        {
        }
        template<class T>
        const UA_DataType* type()
        {
            if constexpr (IsMeasure<T>::value)
                return &UA_TYPES[UA_TYPES_DOUBLE];
            else if constexpr (std::same_as<T, bool>)
                return &UA_TYPES[UA_TYPES_BOOLEAN];
            else if constexpr (std::same_as<T, double>)
                return &UA_TYPES[UA_TYPES_DOUBLE];
            else if constexpr (std::same_as<T, std::uint64_t>)
                return &UA_TYPES[UA_TYPES_UINT64];
            else if constexpr (std::same_as<T, std::uint32_t>)
                return &UA_TYPES[UA_TYPES_UINT32];
            else if constexpr (std::same_as<T, std::int32_t>)
                return &UA_TYPES[UA_TYPES_INT32];
            else if constexpr (std::is_enum_v<T>)
                return enumeration<T>();
            else if constexpr (Array<T>::value) {
                if constexpr (std::same_as<typename Array<T>::Element, char>)
                    return &UA_TYPES[UA_TYPES_STRING];
                else
                    return type<typename Array<T>::Element>();
            }
            else
                return record<T>();
        }
        template<class T>
        UA_StatusCode encode(const T& from, typename Wire<T>::Type& to)
        {
            if constexpr (IsMeasure<T>::value)
                to = from.value();
            else if constexpr (std::is_enum_v<T>)
                to = static_cast<UA_Int32>(from);
            else if constexpr (std::is_arithmetic_v<T>)
                to = from;
            else if constexpr (Array<T>::value) {
                using Element = typename Array<T>::Element;
                if constexpr (std::same_as<Element, char>) {
                    const auto end{ std::ranges::find(from, '\0') };
                    if (end == from.end())
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    const auto text{ ua_string(
                      { from.data(), static_cast<std::size_t>(end - from.begin()) }) };
                    if (!::ui::opcua::util::valid_utf8({ text.data, text.length }))
                        return UA_STATUSCODE_BADINVALIDARGUMENT;
                    return UA_String_copy(&text, &to);
                }
                else {
                    if (from.size() > Array<T>::extent)
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    to.data =
                      static_cast<typename Wire<Element>::Type*>(UA_Array_new(from.size(), type<Element>()));
                    if (!to.data)
                        return UA_STATUSCODE_BADOUTOFMEMORY;
                    to.size = from.size();
                    for (unsigned i{}; i < from.size(); ++i)
                        if (auto code{ encode(from[i], to.data[i]) }; code)
                            return code;
                }
            }
            else {
                static constexpr auto source{ fields<T>() };
                static constexpr auto target{ fields<typename Wire<T>::Type>() };
                template for (constexpr auto i : std::views::iota(0UZ, source.size()))
                {
                    if (auto code{ encode(from.[:source[i]:], to.[:target[i]:]) }; code)
                        return code;
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T>
        UA_StatusCode variant(const T& value, UA_Variant& output)
        {
            if constexpr (Array<T>::value) {
                if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                    typename Wire<T>::Type wire{};
                    const auto code{ encode(value, wire) };
                    if (code) {
                        UA_Array_delete(wire.data, wire.size, type<T>());
                        return code;
                    }
                    UA_Variant_setArray(&output, wire.data, wire.size, type<T>());
                    return UA_STATUSCODE_GOOD;
                }
            }
            const auto* descriptor{ type<T>() };
            auto* wire{ static_cast<typename Wire<T>::Type*>(UA_new(descriptor)) };
            if (!wire)
                return UA_STATUSCODE_BADOUTOFMEMORY;
            const auto code{ encode(value, *wire) };
            if (code) {
                UA_delete(wire, descriptor);
                return code;
            }
            UA_Variant_setScalar(&output, wire, descriptor);
            return UA_STATUSCODE_GOOD;
        }
        template<class T>
        UA_StatusCode decodeInto(const typename Wire<T>::Type& from, T& to)
        {
            if constexpr (IsMeasure<T>::value) {
                if (!std::isfinite(from))
                    return UA_STATUSCODE_BADOUTOFRANGE;
                to = from;
            }
            else if constexpr (std::is_enum_v<T>) {
                constexpr auto values{ pnm::meta::enumeration::underlying_enumerators<T>() };
                if (std::ranges::find(values, from) == values.end())
                    return UA_STATUSCODE_BADOUTOFRANGE;
                to = static_cast<T>(from);
            }
            else if constexpr (std::is_arithmetic_v<T>) {
                if constexpr (std::is_floating_point_v<T>)
                    if (!std::isfinite(from))
                        return UA_STATUSCODE_BADOUTOFRANGE;
                to = from;
            }
            else if constexpr (Array<T>::value) {
                using Element = typename Array<T>::Element;
                if constexpr (std::same_as<Element, char>) {
                    if (from.length >= to.size() || (from.length && !from.data))
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    if (!::ui::opcua::util::valid_utf8({ from.data, from.length }))
                        return UA_STATUSCODE_BADINVALIDARGUMENT;
                    to.fill(0);
                    for (unsigned i{}; i < from.length; ++i) {
                        if (!from.data[i])
                            return UA_STATUSCODE_BADINVALIDARGUMENT;
                        to[i] = static_cast<char>(from.data[i]);
                    }
                }
                else {
                    if constexpr (Array<T>::bounded) {
                        if (from.size > Array<T>::extent)
                            return UA_STATUSCODE_BADOUTOFRANGE;
                        to.count = from.size;
                    }
                    else if (from.size != to.size())
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    if (from.size && (!from.data || from.data == UA_EMPTY_ARRAY_SENTINEL))
                        return UA_STATUSCODE_BADOUTOFRANGE;
                    for (unsigned i{}; i < to.size(); ++i)
                        if (auto code{ decodeInto(from.data[i], to[i]) }; code)
                            return code;
                }
            }
            else {
                static constexpr auto source{ fields<typename Wire<T>::Type>() };
                static constexpr auto target{ fields<T>() };
                template for (constexpr auto i : std::views::iota(0UZ, target.size()))
                {
                    if (auto code{ decodeInto(from.[:source[i]:], to.[:target[i]:]) }; code)
                        return code;
                    if constexpr (constexpr auto bounds = annotation<Bounds>(target[i]); bounds) {
                        const auto valid{ [&](auto value) {
                            return value >= bounds->minimum && value <= bounds->maximum;
                        } };
                        if constexpr (Array<std::remove_cvref_t<decltype(to.[:target[i]:])>>::value) {
                            if (!std::ranges::all_of(to.[:target[i]:], valid))
                                return UA_STATUSCODE_BADOUTOFRANGE;
                        }
                        else if (!valid(to.[:target[i]:]))
                            return UA_STATUSCODE_BADOUTOFRANGE;
                    }
                }
            }
            return UA_STATUSCODE_GOOD;
        }
        template<class T>
        UA_StatusCode decode(const typename Wire<T>::Type& from, T& result)
        {
            T candidate{};
            const auto status{ decodeInto(from, candidate) };
            if (!status)
                result = candidate;
            return status;
        }
        template<class T>
        UA_StatusCode extract(const UA_Variant& input, T& result)
        {
            const auto* descriptor{ type<T>() };
            if (input.arrayDimensionsSize > 1 ||
                (input.arrayDimensionsSize &&
                 (!input.arrayDimensions || input.arrayDimensions[0] != input.arrayLength)))
                return UA_STATUSCODE_BADTYPEMISMATCH;
            if constexpr (Array<T>::value) {
                if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                    if (!UA_Variant_hasArrayType(&input, descriptor))
                        return UA_STATUSCODE_BADTYPEMISMATCH;
                    typename Wire<T>::Type array{
                        input.arrayLength,
                        static_cast<typename Wire<typename Array<T>::Element>::Type*>(input.data)
                    };
                    return decode(array, result);
                }
            }
            if (input.arrayDimensionsSize || !UA_Variant_hasScalarType(&input, descriptor) || !input.data)
                return UA_STATUSCODE_BADTYPEMISMATCH;
            return decode(*static_cast<const typename Wire<T>::Type*>(input.data), result);
        }
        template<class T>
        void describe(std::string_view id,
                      Field field,
                      std::optional<Bounds> bounds = {},
                      bool structureField = false);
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
                      const T& value,
                      const UA_DataType* descriptor,
                      bool standard = true);

      private:
        template<std::meta::info Member>
        void fieldDescription(std::string_view parent, const UA_NodeId& refId);
        template<class T>
        const UA_DataType* enumeration();
        template<class T>
        static UA_StatusCode definition(UA_Server*, UA_UInt16, UA_Variant*) noexcept;
        template<class T>
        const UA_DataType* record()
        {
            constexpr auto annotationValue{ annotation<Record>(^^T) };
            static_assert(annotationValue.has_value(), "Unsupported unannotated OPC UA record");
            const auto idText{ path("Types", annotationValue->id) };
            const auto id{ ua_id(m_namespace, idText.data()) };
            if (const auto* existing{ UA_Server_findDataType(m_server, &id) })
                return existing;
            using Representation = typename Wire<T>::Type;
            static_assert(sizeof(Representation) < 65536);
            static constexpr auto native{ fields<T>() }, wire{ fields<Representation>() };
            static_assert(native.size() < 256);
            std::array<UA_DataTypeMember, native.size()> members{};
            std::size_t preceding{};
            template for (constexpr auto i : std::views::iota(0UZ, native.size()))
            {
                using Value = typename[:std::meta::type_of(native[i]):];
                constexpr auto offset{ std::meta::offset_of(wire[i]).bytes };
                auto& member{ members[i] };
                member.memberName = std::meta::identifier_of(native[i]).data();
                member.memberType = type<Value>();
                if (offset - preceding >= 64)
                    throw std::logic_error("Unsupported UA member alignment");
                member.padding = offset - preceding;
                if constexpr (Array<Value>::value)
                    member.isArray = !std::same_as<typename Array<Value>::Element, char>;
                preceding = offset + sizeof(typename Wire<Value>::Type);
            }
            const auto binaryText{ path(idText.data(), "DefaultBinary") };
            UA_DataType descriptor{};
            descriptor.typeName = std::define_static_string(std::string_view(annotationValue->id));
            descriptor.typeId = id;
            descriptor.binaryEncodingId = ua_id(m_namespace, binaryText.data());
            descriptor.memSize = sizeof(Representation);
            descriptor.typeKind = UA_DATATYPEKIND_STRUCTURE;
            descriptor.membersSize = members.size();
            descriptor.members = members.data();
            check(UA_Server_addDataType(m_server, UA_NODEID_NUMERIC(0, UA_NS0ID_STRUCTURE), &descriptor));
            static const ProtoMateTypeDefinition definitionContext{ definition<T> };
            auto attributes{ UA_DataTypeAttributes_default };
            attributes.displayName = ua_text(annotationValue->id);
            check(UA_Server_addDataTypeNode(m_server,
                                            id,
                                            UA_NODEID_NUMERIC(0, UA_NS0ID_STRUCTURE),
                                            UA_NODEID_NUMERIC(0, UA_NS0ID_HASSUBTYPE),
                                            { m_namespace, ua_string(annotationValue->id) },
                                            attributes,
                                            const_cast<ProtoMateTypeDefinition*>(&definitionContext),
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
        UA_UInt16 m_unit_namespace{};
    };
}

#include "Metadata.hpp"
