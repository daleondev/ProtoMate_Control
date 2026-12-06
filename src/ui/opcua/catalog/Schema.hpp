#pragma once
#include "Contract.hpp"
#include "ValueShape.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>

namespace ui::opcua::catalog
{
    class Call;
    class CommandCall;
    template<class>
    struct Signature;
    template<class R, class... A>
    struct Signature<R (*)(Call&, A...)>
    {
        using Return = R;
        using Arguments = std::tuple<A...>;
        static constexpr std::size_t COUNT{ sizeof...(A) };
        static constexpr bool CONTROLLED{ false };
    };
    template<class R, class... A>
    struct Signature<R (*)(CommandCall&, A...)>
    {
        using Return = R;
        using Arguments = std::tuple<std::uint64_t, std::uint64_t, A...>;
        static constexpr std::size_t COUNT{ sizeof...(A) + 2 };
        static constexpr bool CONTROLLED{ true };
    };
    void controlled_prefix(
      [[= Field{ "Supervised control generation", Role::Identifier }]] std::uint64_t generation,
      [[= Field{ "Monotonically increasing request identity", Role::Identifier }]] std::uint64_t request);

    template<std::meta::info Function>
    consteval auto wire_parameters()
    {
        using S = Signature<decltype(&[:Function:])>;
        std::vector<std::meta::info> result{};
        if constexpr (S::CONTROLLED) {
            result = std::meta::parameters_of(^^controlled_prefix);
        }
        auto parameters{ std::meta::parameters_of(Function) };
        result.insert(result.end(), parameters.begin() + 1, parameters.end());
        return std::define_static_array(result);
    }

    template<std::meta::info Member>
    consteval auto public_name()
    {
        constexpr auto tag{ [] {
            if constexpr (annotation<Object>(Member)) {
                return required_annotation<Object>(Member).id;
            }
            else if constexpr (annotation<Variable>(Member)) {
                return required_annotation<Variable>(Member).id;
            }
            else {
                return required_annotation<Method>(Member).id;
            }
        }() };
        if constexpr (!tag.empty()) {
            return std::define_static_string(std::string_view(tag));
        }
        std::string name{};
        bool capitalize{ true };
        for (char c : std::meta::identifier_of(Member)) {
            if (c == '_') {
                capitalize = true;
                continue;
            }
            if (capitalize && c >= 'a' && c <= 'z') {
                c -= 'a' - 'A';
            }
            name.push_back(c);
            capitalize = false;
        }
        return std::define_static_string(name);
    }
    template<class T>
    inline constexpr bool NUMERIC{ (std::is_arithmetic_v<T> && !std::same_as<T, bool> &&
                                    !std::same_as<T, char>) ||
                                   pnm::units::IsQuantity<T> };

    template<class T>
    consteval bool has_refinement();

    // StructureField already supplies names, descriptions, types, dimensions
    // and string bounds. Only emit extra nodes for semantics it cannot carry.
    // Method Arguments lack length bounds, so those still need a description.
    template<class T>
    constexpr bool needs_metadata(Field field,
                                  std::optional<Bounds> bounds = {},
                                  bool structure_field = false)
    {
        field = metadata_for<T>(field);
        if (field.role == Role::Quantity || bounds) {
            return true;
        }
        constexpr auto shape{ value_shape<T>() };
        if constexpr (shape.string) {
            return !structure_field;
        }
        else if constexpr (shape.array) {
            return (!structure_field && shape.bounded) || has_refinement<typename Array<T>::Element>();
        }
        else {
            return has_refinement<T>();
        }
    }

    template<class T>
    consteval bool has_refinement()
    {
        if constexpr (annotation<Record>(^^T)) {
            template for (constexpr auto member : fields<T>())
            {
                using Value = typename[:std::meta::type_of(member):];
                if (needs_metadata<Value>(
                      required_annotation<Field>(member), annotation<Bounds>(member), true)) {
                    return true;
                }
            }
        }
        return false;
    }
    template<class Owner, std::meta::info Member>
    consteval Variable variable_metadata()
    {
        constexpr auto a{ required_annotation<Variable>(Member) };
        using Value = typename[:std::meta::type_of(Member):];
        static_assert(!quantity_value<Value>() || a.role != Role::Unspecified,
                      "Quantity variables require an explicit engineering unit");
        if constexpr (a.quality == Quality::AxisFeedback || a.quality == Quality::AxisVelocity ||
                      a.quality == Quality::MotorFeedback || a.quality == Quality::MotorVelocity) {
            if constexpr (requires { Owner::CHANNEL; }) {
                static_assert(std::in_range<std::uint8_t>(Owner::CHANNEL) && Owner::CHANNEL < 3,
                              "Process quality requires a valid axis or motor channel");
                auto bound{ a };
                bound.channel = Owner::CHANNEL;
                return bound;
            }
            else {
                static_assert(false, "Channel-specific quality requires CHANNEL on the owning object");
            }
        }
        return a;
    }
    consteval Field variable_field(Variable a)
    {
        Field field{ a.description };
        field.unit = a.unit;
        field.role = a.role;
        return field;
    }
    inline constexpr std::size_t NODE_PATH_BYTES{ 160 };
    using Path = std::array<char, NODE_PATH_BYTES>;
    inline Path path(std::string_view parent, std::string_view name)
    {
        Path result{};
        if (parent.size() + name.size() + 2 > result.size()) {
            throw std::logic_error("OPC UA node ID exceeds bound");
        }
        auto* next{ std::ranges::copy(parent, result.begin()).out };
        *next++ = '/';
        std::ranges::copy(name, next);
        return result;
    }
    template<class T>
    consteval auto object_fields()
    {
        std::vector<std::meta::info> result{};
        template for (constexpr auto base : std::define_static_array(
                        std::meta::bases_of(^^T, std::meta::access_context::unprivileged())))
        {
            if constexpr (std::meta::is_public(base)) {
                result.append_range(object_fields<typename[:std::meta::type_of(base):]>());
            }
        }
        result.append_range(fields<T>());
        return std::define_static_array(result);
    }
    template<class T>
    consteval auto methods()
    {
        std::vector<std::meta::info> result{};
        for (auto member : std::meta::members_of(^^T, std::meta::access_context::current())) {
            if (std::meta::is_function(member) && annotation<Method>(member)) {
                result.push_back(member);
            }
        }
        return std::define_static_array(result);
    }
    // This is the canonical reachable-type graph. Registration, validation and
    // artifact generation consume it; internal members never become exports.
    struct TypeGraph
    {
        std::vector<std::meta::info> types;
        std::vector<Units> units;
        std::vector<std::string> identities;
        std::vector<std::string_view> enum_names;
        std::size_t variables{}, methods{};
        consteval std::string addNode(std::string_view parent, std::string_view name)
        {
            if (name.empty() || name.find('/') != std::string_view::npos) {
                throw "Export needs a stable local ID without '/'";
            }
            auto id{ node_path(parent, name) };
            if (id.size() + 1 > Path{}.size()) {
                throw "OPC UA node ID exceeds bound";
            }
            if (std::ranges::find(identities, id) != identities.end()) {
                throw "Duplicate OPC UA node identity";
            }
            identities.push_back(id);
            return id;
        }
    };
    consteval void require_identity(std::string_view id)
    {
        if (id.empty() || id.find('/') != std::string_view::npos) {
            throw "Invalid OPC UA type identity";
        }
    }
    template<class T>
    consteval void collect_type(TypeGraph& graph, bool input);
    template<class T>
    consteval void collect_numeric(TypeGraph& graph, Field field, std::optional<Bounds> bounds, bool input)
    {
        if (field.role == Role::Unspecified) {
            throw "Numeric leaf requires quantity/identifier/count/index/flags semantics";
        }
        if (field.role == Role::Quantity) {
            if constexpr (pnm::units::IsQuantity<T>) {
                bool compatible{ false };
                template for (constexpr auto unit : pnm::meta::enumeration::enumerators<Units>())
                {
                    if constexpr (std::same_as<T, typename pnm::units::UnitTraits<unit>::Quantity>) {
                        compatible |= field.unit == unit;
                    }
                }
                if (!compatible) {
                    throw "Quantity type and engineering unit disagree";
                }
            }
            if (std::ranges::find(graph.units, field.unit) == graph.units.end()) {
                graph.units.push_back(field.unit);
            }
        }
        else if constexpr (pnm::units::IsQuantity<T>) {
            throw "Quantity cannot be exported as a nonphysical identifier";
        }
        if (input && (field.role == Role::Quantity || field.role == Role::Index) && !bounds) {
            throw "Numeric command input requires bounds";
        }
        if (bounds &&
            (!(bounds->minimum <= bounds->maximum) || bounds->minimum < -std::numeric_limits<double>::max() ||
             bounds->maximum > std::numeric_limits<double>::max())) {
            throw "Invalid finite numeric bounds";
        }
    }
    template<class T>
    consteval void collect_value(TypeGraph& graph, Field field, std::optional<Bounds> bounds, bool input)
    {
        field = metadata_for<T>(field);
        constexpr auto shape{ value_shape<T>() };
        if (field.description.empty()) {
            throw "Every exported field/argument requires a description";
        }
        if constexpr (shape.string) {
            if (field.role == Role::Quantity || bounds) {
                throw "Units and bounds may only describe numeric leaves";
            }
        }
        else if constexpr (shape.array) {
            collect_value<typename Array<T>::Element>(graph, field, bounds, input);
        }
        else if constexpr (NUMERIC<T>) {
            collect_numeric<T>(graph, field, bounds, input);
        }
        else if (field.role == Role::Quantity || bounds) {
            throw "Units and bounds may only describe numeric leaves";
        }
        collect_type<T>(graph, input);
    }
    template<class T>
    consteval void collect_type(TypeGraph& graph, bool input)
    {
        if constexpr (Array<T>::value) {
            if constexpr (!std::same_as<typename Array<T>::Element, char>) {
                collect_type<typename Array<T>::Element>(graph, input);
            }
        }
        else if constexpr (annotation<Record>(^^T).has_value()) {
            constexpr auto id{ required_annotation<Record>(^^T).id };
            require_identity(id);
            // Always revisit validation: an output record may also appear as an
            // input later. Input requirements propagate through all nesting.
            template for (constexpr auto field : fields<T>())
            {
                constexpr auto a{ annotation<Field>(field) };
                static_assert(a.has_value(), "Native record fields need explicit export annotations");
                collect_value<typename[:std::meta::type_of(field):]>(
                  graph, *a, annotation<Bounds>(field), input);
            }
            if (std::ranges::find(graph.types, ^^T) != graph.types.end()) {
                return;
            }
            for (auto existing : graph.types) {
                const auto record{ annotation<Record>(existing) };
                if (record && std::string_view(record->id) == std::string_view(id)) {
                    throw "Distinct C++ types share a public DataType identity";
                }
            }
            graph.types.push_back(^^T);
        }
        else if constexpr (std::is_enum_v<T>) {
            constexpr auto values{ pnm::meta::enumeration::underlying_enumerators<T>() };
            for (auto value : values) {
                if (!std::in_range<std::int32_t>(value)) {
                    throw "UA enum value exceeds Int32";
                }
            }
            if (std::ranges::find(graph.types, ^^T) == graph.types.end()) {
                require_identity(ENUM_NAME<T>);
                if (std::ranges::find(graph.enum_names, ENUM_NAME<T>) != graph.enum_names.end()) {
                    throw "Distinct C++ types share a public DataType identity";
                }
                graph.enum_names.push_back(ENUM_NAME<T>);
                graph.types.push_back(^^T);
            }
        }
        else {
            static_assert(NUMERIC<T> || std::same_as<T, bool>, "Unsupported OPC UA type");
        }
    }
    template<class T>
    consteval void collect_model(TypeGraph& graph, std::string_view parent)
    {
        template for (constexpr auto member : object_fields<T>())
        {
            using V = typename[:std::meta::type_of(member):];
            constexpr auto object{ annotation<Object>(member) };
            constexpr auto variable{ annotation<Variable>(member) };
            static_assert(!(object && variable), "Member cannot be both object and variable");
            if constexpr (object) {
                const auto id{ graph.addNode(parent, public_name<member>()) };
                collect_model<V>(graph, id);
            }
            else if constexpr (variable) {
                constexpr auto metadata{ variable_metadata<T, member>() };
                static_assert(metadata.access == Access::ReadOnly,
                              "Configuration/motion changes must be methods");
                graph.addNode(parent, public_name<member>());
                ++graph.variables;
                collect_value<V>(graph, variable_field(metadata), annotation<Bounds>(member), false);
            }
        }
        template for (constexpr auto method : methods<T>())
        {
            static_assert(std::meta::is_static_member(method), "Catalog methods are stateless adapters");
            graph.addNode(parent, public_name<method>());
            ++graph.methods;
            using S = Signature<decltype(&[:method:])>;
            constexpr auto result{ annotation<Result>(method) };
            collect_value<typename S::Return>(
              graph, result ? result->field : Field{ "Operation result" }, {}, false);
            constexpr auto parameters{ wire_parameters<method>() };
            std::vector<std::string_view> input_names{};
            template for (constexpr auto i : std::views::iota(0UZ, parameters.size()))
            {
                constexpr auto a{ annotation<Field>(parameters[i]) };
                static_assert(a.has_value());
                static_assert(std::meta::has_identifier(parameters[i]),
                              "Exported method arguments require names");
                constexpr auto name{ std::meta::has_identifier(parameters[i])
                                       ? std::meta::identifier_of(parameters[i])
                                       : std::string_view{} };
                static_assert(name != "result" && name != "InputArguments" && name != "OutputArguments",
                              "Method argument collides with generated metadata identity");
                if (std::ranges::find(input_names, name) != input_names.end()) {
                    throw "Duplicate OPC UA method argument identity";
                }
                input_names.push_back(name);
                collect_value<typename[:std::meta::type_of(parameters[i]):]>(
                  graph, *a, annotation<Bounds>(parameters[i]), true);
            }
        }
    }
    struct Schema
    {
        std::span<const std::meta::info> types;
        std::span<const Units> units;
        std::size_t variables{}, methods{};
    };
    template<class T>
    inline constexpr Schema MODEL_SCHEMA{ [] consteval {
        TypeGraph graph{};
        collect_model<T>(graph, MODEL_ROOT);
        return Schema{ .types = std::define_static_array(graph.types),
                       .units = std::define_static_array(graph.units),
                       .variables = graph.variables,
                       .methods = graph.methods };
    }() };
    template<class T>
    consteval auto reachable_types()
    {
        return MODEL_SCHEMA<T>.types;
    }
    template<class T>
    consteval auto used_units()
    {
        return MODEL_SCHEMA<T>.units;
    }
    template<class T>
    consteval bool valid_schema()
    {
        (void)MODEL_SCHEMA<T>;
        return true;
    }
    struct NodeLocation
    {
        std::string_view id, parent, name;
    };
    template<const char* const& Parent = MODEL_ROOT, class T, class Visitor>
    void visit(T& value, Visitor& visitor)
    {
        constexpr std::string_view parent{ Parent };
        template for (constexpr auto member : object_fields<T>())
        {
            if constexpr (annotation<Object>(member) || annotation<Variable>(member)) {
                constexpr auto name{ public_name<member>() };
                static constexpr auto id{ std::define_static_string(node_path(parent, name)) };
                constexpr NodeLocation location{ .id = id, .parent = parent, .name = name };
                if constexpr (annotation<Object>(member)) {
                    static constexpr auto metadata{ required_annotation<Object>(member) };
                    visitor.object(location, metadata);
                    visit<id>(value.[:member:], visitor);
                }
                else {
                    static constexpr auto metadata{ variable_metadata<T, member>() };
                    constexpr auto bounds{ annotation<Bounds>(member) };
                    visitor.template variable<metadata.unit>(value.[:member:], location, metadata, bounds);
                }
            }
        }
        template for (constexpr auto member : methods<T>())
        {
            constexpr auto name{ public_name<member>() };
            constexpr auto id{ std::define_static_string(node_path(parent, name)) };
            static constexpr auto metadata{ required_annotation<Method>(member) };
            visitor.template method<member>({ .id = id, .parent = parent, .name = name }, metadata);
        }
    }
}
