#pragma once
#include "Values.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>

namespace ui::opcua::catalog
{
    class Call;
    template<class>
    struct Signature;
    template<class R, class... A>
    struct Signature<R (*)(Call&, A...)>
    {
        using Return = R;
        using Arguments = std::tuple<A...>;
        static constexpr std::size_t count{ sizeof...(A) };
    };
    template<class T>
    inline constexpr bool numeric =
      (std::is_arithmetic_v<T> && !std::same_as<T, bool> && !std::same_as<T, char>) || IsMeasure<T>::value;

    template<class T>
    consteval bool has_refinement();

    // StructureField already supplies names, descriptions, types, dimensions
    // and string bounds. Only emit extra nodes for semantics it cannot carry.
    // Method Arguments lack length bounds, so those still need a description.
    template<class T>
    constexpr bool needs_metadata(Field field, std::optional<Bounds> bounds = {}, bool structureField = false)
    {
        if (field.role == Role::Quantity || bounds)
            return true;
        if constexpr (Array<T>::value) {
            using E = typename Array<T>::Element;
            if constexpr (std::same_as<E, char>)
                return !structureField;
            else
                return (!structureField && Array<T>::bounded) || has_refinement<E>();
        }
        else
            return has_refinement<T>();
    }

    template<class T>
    consteval bool has_refinement()
    {
        if constexpr (annotation<Record>(^^T)) {
            template for (constexpr auto member : fields<T>())
            {
                using Value = typename[:std::meta::type_of(member):];
                if (needs_metadata<Value>(*annotation<Field>(member), annotation<Bounds>(member), true))
                    return true;
            }
        }
        return false;
    }
    template<class T>
    consteval Field variable_field(Variable a)
    {
        Field field{ a.description };
        field.unit = a.unit;
        field.role = a.role;
        return field;
    }
    using Path = std::array<char, 160>;
    inline Path path(std::string_view parent, std::string_view name)
    {
        Path result{};
        if (parent.size() + name.size() + 2 > result.size())
            throw std::logic_error("OPC UA node ID exceeds bound");
        auto next{ std::copy(parent.begin(), parent.end(), result.begin()) };
        *next++ = '/';
        std::copy(name.begin(), name.end(), next);
        return result;
    }
    template<class T>
    consteval auto methods()
    {
        std::vector<std::meta::info> result;
        for (auto member : std::meta::members_of(^^T, std::meta::access_context::current()))
            if (std::meta::is_function(member) && annotation<Method>(member))
                result.push_back(member);
        return std::define_static_array(result);
    }
    template<class T>
    consteval void identities(std::string parent, std::vector<std::string>& result)
    {
        static constexpr auto members{ fields<T>() };
        static_assert(members.size() == pnm::meta::structural::field_count<T>());
        template for (constexpr auto member : members)
        {
            constexpr auto object{ annotation<Object>(member) };
            constexpr auto variable{ annotation<Variable>(member) };
            static_assert(!(object && variable), "Member cannot be both object and variable");
            if constexpr (object || variable) {
                constexpr auto name{ object ? object->id : variable->id };
                static_assert(!name.empty() && name.find('/') == std::string_view::npos,
                              "Export needs a stable local ID without '/'");
                const auto id{ parent + '/' + std::string(name) };
                if (std::ranges::find(result, id) != result.end())
                    throw "Duplicate OPC UA node identity";
                result.push_back(id);
                if constexpr (object)
                    identities<typename[:std::meta::type_of(member):]>(id, result);
                else
                    static_assert(variable->access == Access::ReadOnly,
                                  "Configuration/motion changes must be methods");
            }
        }
        template for (constexpr auto member : methods<T>())
        {
            if constexpr (constexpr auto method = annotation<Method>(member); method) {
                static_assert(std::meta::is_static_member(member), "Catalog methods are stateless adapters");
                static_assert(!method->id.empty() && method->id.find('/') == std::string_view::npos);
                const auto id{ parent + '/' + std::string(method->id) };
                if (std::ranges::find(result, id) != result.end())
                    throw "Duplicate OPC UA node identity";
                result.push_back(id);
            }
        }
    }
    // This is the canonical reachable-type graph. Registration, validation and
    // artifact generation consume it; internal members never become exports.
    struct TypeGraph
    {
        std::vector<std::meta::info> types;
        std::vector<Units> units;
    };
    consteval void require_identity(std::string_view id)
    {
        if (id.empty() || id.find('/') != std::string_view::npos)
            throw "Invalid OPC UA type identity";
    }
    template<class T>
    consteval void collect_type(TypeGraph& graph, bool input);
    template<class T>
    consteval void collect_value(TypeGraph& graph, Field field, std::optional<Bounds> bounds, bool input)
    {
        if (field.description.empty())
            throw "Every exported field/argument requires a description";
        if constexpr (Array<T>::value) {
            static_assert(Array<T>::extent > 0);
            using E = typename Array<T>::Element;
            if constexpr (!std::same_as<E, char>)
                collect_value<E>(graph, field, bounds, input);
        }
        else if constexpr (numeric<T>) {
            if (field.role == Role::Unspecified)
                throw "Numeric leaf requires quantity/identifier/count/index/flags semantics";
            if (field.role == Role::Quantity) {
                if constexpr (IsMeasure<T>::value) {
                    if (field.unit != T::UNIT)
                        throw "Quantity type and engineering unit disagree";
                }
                if (std::ranges::find(graph.units, field.unit) == graph.units.end())
                    graph.units.push_back(field.unit);
            }
            else if constexpr (IsMeasure<T>::value)
                throw "Quantity cannot be exported as a nonphysical identifier";
            if (input && (field.role == Role::Quantity || field.role == Role::Index) && !bounds)
                throw "Numeric command input requires bounds";
            if (bounds && (!(bounds->minimum <= bounds->maximum) ||
                           bounds->minimum < -std::numeric_limits<double>::max() ||
                           bounds->maximum > std::numeric_limits<double>::max()))
                throw "Invalid finite numeric bounds";
        }
        else if (field.role == Role::Quantity)
            throw "Units may only describe numeric leaves";
        collect_type<T>(graph, input);
    }
    template<class T>
    consteval void collect_type(TypeGraph& graph, bool input)
    {
        if constexpr (Array<T>::value) {
            if constexpr (!std::same_as<typename Array<T>::Element, char>)
                collect_type<typename Array<T>::Element>(graph, input);
        }
        else if constexpr (annotation<Record>(^^T).has_value()) {
            require_identity(annotation<Record>(^^T)->id);
            // Always revisit validation: an output record may also appear as an
            // input later. Input requirements propagate through all nesting.
            template for (constexpr auto field : fields<T>())
            {
                constexpr auto a = annotation<Field>(field);
                static_assert(a.has_value(), "Native record fields need explicit export annotations");
                collect_value<typename[:std::meta::type_of(field):]>(
                  graph, *a, annotation<Bounds>(field), input);
            }
            if (std::ranges::find(graph.types, ^^T) != graph.types.end())
                return;
            for (auto existing : graph.types) {
                const auto record = annotation<Record>(existing);
                if (record && std::string_view(record->id) == std::string_view(annotation<Record>(^^T)->id))
                    throw "Distinct C++ types share a public DataType identity";
            }
            graph.types.push_back(^^T);
        }
        else if constexpr (std::is_enum_v<T>) {
            constexpr auto values = pnm::meta::enumeration::underlying_enumerators<T>();
            for (auto value : values)
                if (!std::in_range<std::int32_t>(value))
                    throw "UA enum value exceeds Int32";
            if (std::ranges::find(graph.types, ^^T) == graph.types.end())
                graph.types.push_back(^^T);
        }
        else
            static_assert(numeric<T> || std::same_as<T, bool>, "Unsupported OPC UA type");
    }
    template<class T>
    consteval void collect_model(TypeGraph& graph)
    {
        template for (constexpr auto member : fields<T>())
        {
            using V = typename[:std::meta::type_of(member):];
            if constexpr (annotation<Object>(member))
                collect_model<V>(graph);
            else if constexpr (constexpr auto a = annotation<Variable>(member); a)
                collect_value<V>(graph, variable_field<V>(*a), annotation<Bounds>(member), false);
        }
        template for (constexpr auto method : methods<T>())
        {
            using S = Signature<decltype(&[:method:])>;
            constexpr auto result = annotation<Result>(method);
            collect_value<typename S::Return>(
              graph, result ? result->field : Field{ "Operation result" }, {}, false);
            constexpr auto parameters = std::define_static_array(std::meta::parameters_of(method));
            template for (constexpr auto i : std::views::iota(1UZ, parameters.size()))
            {
                constexpr auto a = annotation<Field>(parameters[i]);
                static_assert(a.has_value());
                static_assert(std::meta::has_identifier(parameters[i]),
                              "Exported method arguments require names");
                constexpr auto name = std::meta::has_identifier(parameters[i])
                                        ? std::meta::identifier_of(parameters[i])
                                        : std::string_view{};
                static_assert(name != "result" && name != "InputArguments" && name != "OutputArguments",
                              "Method argument collides with generated metadata identity");
                collect_value<typename[:std::meta::type_of(parameters[i]):]>(
                  graph, *a, annotation<Bounds>(parameters[i]), true);
            }
        }
    }
    template<class T>
    consteval auto reachable_types()
    {
        TypeGraph graph;
        collect_model<T>(graph);
        return std::define_static_array(graph.types);
    }
    template<class T>
    consteval auto used_units()
    {
        TypeGraph graph;
        collect_model<T>(graph);
        return std::define_static_array(graph.units);
    }
    template<class T>
    consteval bool valid_schema()
    {
        std::vector<std::string> ids;
        identities<T>("ProtoMate", ids);
        TypeGraph graph;
        collect_model<T>(graph);
        return true;
    }
    struct SchemaSize
    {
        std::size_t variables{}, methods{};
    };
    template<class T>
    consteval SchemaSize schema_size()
    {
        SchemaSize size{ .methods = methods<T>().size() };
        template for (constexpr auto member : fields<T>())
        {
            if constexpr (annotation<Object>(member)) {
                constexpr auto child{ schema_size<typename[:std::meta::type_of(member):]>() };
                size.variables += child.variables;
                size.methods += child.methods;
            }
            else if constexpr (annotation<Variable>(member))
                ++size.variables;
        }
        return size;
    }
    template<class T, class Visitor>
    void visit(T& value, std::string_view parent, Visitor& visitor)
    {
        static constexpr auto members{ fields<T>() };
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            ([&] {
                constexpr auto member{ members[I] };
                constexpr auto object{ annotation<Object>(member) };
                constexpr auto variable{ annotation<Variable>(member) };
                if constexpr (object || variable) {
                    constexpr auto name{ object ? object->id : variable->id };
                    constexpr auto fallback{ pnm::meta::structural::field_name<I, T>() };
                    const auto id{ path(parent, name) };
                    if constexpr (object) {
                        visitor.object(id.data(), parent, name.empty() ? fallback : name, *object);
                        visit(value.[:member:], id.data(), visitor);
                    }
                    else
                        visitor.variable(
                          value.[:member:], id.data(), parent, name.empty() ? fallback : name, *variable);
                }
            }(), ...);
        }(std::make_index_sequence<members.size()>{});
        template for (constexpr auto member : methods<T>())
        {
            if constexpr (constexpr auto method = annotation<Method>(member); method) {
                const auto id{ path(parent, method->id) };
                visitor.template method<member>(id.data(), parent, method->id, *method);
            }
        }
    }
}
