#include "EngineeringUnits.hpp"
#include "Model.hpp"
#include "Schema.hpp"
#include <iomanip>
#include <iostream>

namespace c = ui::opcua::catalog;
namespace
{
    void text(std::string_view s) { std::cout << std::quoted(std::string(s)); }
    template<class T>
    void type()
    {
        if constexpr (c::Array<T>::value) {
            if constexpr (std::same_as<typename c::Array<T>::Element, char>)
                std::cout << "{\"type\":\"String\",\"capacity\":" << c::Array<T>::extent - 1 << '}';
            else {
                std::cout << "{\"array\":" << (c::Array<T>::bounded ? 0 : c::Array<T>::extent)
                          << ",\"maximum\":" << c::Array<T>::extent << ",\"element\":";
                type<typename c::Array<T>::Element>();
                std::cout << '}';
            }
        }
        else {
            std::cout << "{\"type\":";
            if constexpr (c::annotation<c::Record>(^^T))
                text("Types/" + std::string(c::annotation<c::Record>(^^T)->id));
            else if constexpr (std::is_enum_v<T>)
                text("Types/Enums/" + std::string(std::meta::display_string_of(^^T)));
            else
                text(c::IsMeasure<T>::value || std::same_as<T, double> ? "Double"
                     : std::same_as<T, bool>                           ? "Boolean"
                     : std::same_as<T, std::uint64_t>                  ? "UInt64"
                     : std::same_as<T, std::uint32_t>                  ? "UInt32"
                                                                       : "Int32");
            std::cout << '}';
        }
    }
    template<class T>
    void metadata(c::Field f, std::optional<c::Bounds> bounds = {}, bool structureField = false)
    {
        std::cout << ",\"metadata_node\":"
                  << (c::needs_metadata<T>(f, bounds, structureField) ? "true" : "false");
        std::cout << ",\"description\":";
        text(f.description);
        std::cout << ",\"role\":";
        text(pnm::meta::enumeration::enumerator_name(f.role));
        std::cout << ",\"unit\":";
        text(f.role == c::Role::Quantity ? c::engineering_unit_definition(f.unit).symbol : "");
        if (f.role == c::Role::Quantity) {
            std::cout << ",\"engineering_unit\":";
            text(pnm::meta::enumeration::enumerator_name(f.unit));
        }
        if (bounds)
            std::cout << ",\"minimum\":" << bounds->minimum << ",\"maximum\":" << bounds->maximum;
    }
    struct Manifest
    {
        bool first{ true };
        void separator()
        {
            if (!first)
                std::cout << ',';
            first = false;
            std::cout << '\n';
        }
        void object(std::string_view id, std::string_view, std::string_view, c::Object a)
        {
            separator();
            std::cout << "{\"id\":";
            text(id);
            std::cout << ",\"kind\":\"object\",\"description\":";
            text(a.description);
            std::cout << '}';
        }
        template<class T>
        void variable(T&, std::string_view id, std::string_view, std::string_view, c::Variable a)
        {
            separator();
            std::cout << "{\"id\":";
            text(id);
            std::cout << ",\"kind\":\"variable\",\"access\":\"read\",\"value\":";
            type<T>();
            c::Field f{ a.description };
            f.role = a.role;
            f.unit = a.unit;
            metadata<T>(f);
            std::cout << '}';
        }
        template<std::meta::info Function>
        void method(std::string_view id, std::string_view, std::string_view, c::Method a)
        {
            using S = c::Signature<decltype(&[:Function:])>;
            constexpr auto parameters = std::define_static_array(std::meta::parameters_of(Function));
            separator();
            std::cout << "{\"id\":";
            text(id);
            std::cout << ",\"kind\":\"method\",\"access\":";
            text(a.access == c::Access::ReadOnly  ? "read"
                 : a.access == c::Access::Cleanup ? "cleanup"
                                                  : "command");
            std::cout << ",\"description\":";
            text(a.description);
            std::cout << ",\"inputs\":[";
            template for (constexpr auto i : std::views::iota(1UZ, parameters.size()))
            {
                if constexpr (i > 1)
                    std::cout << ',';
                std::cout << "{\"name\":";
                text(std::meta::identifier_of(parameters[i]));
                std::cout << ",\"value\":";
                type<typename[:std::meta::type_of(parameters[i]):]>();
                metadata<typename[:std::meta::type_of(parameters[i]):]>(
                  *c::annotation<c::Field>(parameters[i]), c::annotation<c::Bounds>(parameters[i]));
                std::cout << '}';
            }
            std::cout << "],\"output\":";
            type<typename S::Return>();
            constexpr auto result = c::annotation<c::Result>(Function);
            std::cout << ",\"output_metadata\":{\"name\":\"result\"";
            metadata<typename S::Return>(result ? result->field : c::Field{ "Operation result" });
            std::cout << "}}";
        }
    };
}
int main()
{
    static_assert(c::valid_schema<c::Model>());
    c::Model model{};
    Manifest visitor;
    std::cout << "{\"namespace\":\"urn:protomate:control:v2\",\"version\":";
    text(c::MODEL_VERSION);
    std::cout << ",\"nodes\":[";
    c::visit(model, "ProtoMate", visitor);
    std::cout << "\n],\"types\":[";
    bool first = true;
    template for (constexpr auto info : c::reachable_types<c::Model>())
    {
        using T = typename[:info:];
        if (!first)
            std::cout << ',';
        first = false;
        std::cout << "\n{\"id\":";
        if constexpr (std::is_enum_v<T>) {
            text("Types/Enums/" + std::string(std::meta::display_string_of(info)));
            std::cout << ",\"kind\":\"enum\",\"values\":[";
            constexpr auto names = pnm::meta::enumeration::enumerator_names<T>();
            constexpr auto values = pnm::meta::enumeration::underlying_enumerators<T>();
            for (unsigned i{}; i < names.size(); ++i) {
                if (i)
                    std::cout << ',';
                std::cout << "{\"name\":";
                text(names[i]);
                std::cout << ",\"value\":" << +values[i] << '}';
            }
            std::cout << "]}";
        }
        else {
            text("Types/" + std::string(c::annotation<c::Record>(info)->id));
            std::cout << ",\"kind\":\"record\",\"refinement\":" << (c::has_refinement<T>() ? "true" : "false")
                      << ",\"fields\":[";
            bool firstField = true;
            template for (constexpr auto field : c::fields<T>())
            {
                if (!firstField)
                    std::cout << ',';
                firstField = false;
                std::cout << "{\"name\":";
                text(std::meta::identifier_of(field));
                std::cout << ",\"value\":";
                type<typename[:std::meta::type_of(field):]>();
                metadata<typename[:std::meta::type_of(field):]>(
                  *c::annotation<c::Field>(field), c::annotation<c::Bounds>(field), true);
                std::cout << '}';
            }
            std::cout << "]}";
        }
    }
    std::cout << "\n],\"engineering_units\":[";
    first = true;
    for (auto id : c::used_units<c::Model>()) {
        const auto& unit = c::engineering_unit_definition(id);
        if (!first)
            std::cout << ',';
        first = false;
        std::cout << "\n{\"unit\":";
        text(pnm::meta::enumeration::enumerator_name(id));
        std::cout << ",\"namespace\":";
        text(unit.namespace_uri);
        std::cout << ",\"id\":";
        text(unit.id);
        std::cout << ",\"symbol\":";
        text(unit.symbol);
        std::cout << ",\"description\":";
        text(unit.description);
        std::cout << '}';
    }
    std::cout << "\n]}\n";
}
