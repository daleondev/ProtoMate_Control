#include "EngineeringUnits.hpp"
#include "Model.hpp"
#include "Schema.hpp"
#include <iomanip>
#include <iostream>

namespace c = ui::opcua::catalog;
namespace
{
    void text(std::string_view value)
    {
        constexpr std::string_view hex{ "0123456789abcdef" };
        std::cout.put('"');
        for (const unsigned char c : value) {
            switch (c) {
                case '"':
                    std::cout << R"(\")";
                    break;
                case '\\':
                    std::cout << R"(\\)";
                    break;
                case '\n':
                    std::cout << R"(\n)";
                    break;
                case '\r':
                    std::cout << R"(\r)";
                    break;
                case '\t':
                    std::cout << R"(\t)";
                    break;
                default:
                    if (c < 0x20)
                        std::cout << R"(\u00)" << hex[c >> 4] << hex[c & 0xF];
                    else
                        std::cout.put(static_cast<char>(c));
            }
        }
        std::cout.put('"');
    }
    template<class T>
    void type()
    {
        constexpr auto shape = c::value_shape<T>();
        if constexpr (shape.array) {
            std::cout << "{\"array\":" << shape.dimension() << ",\"maximum\":" << shape.maximum
                      << ",\"element\":";
            type<typename c::Array<T>::Element>();
            std::cout << '}';
        }
        else if constexpr (shape.string) {
            std::cout << "{\"type\":\"String\",\"capacity\":" << shape.maximum << '}';
        }
        else {
            std::cout << "{\"type\":";
            if constexpr (shape.scalar == c::Scalar::Structure || shape.scalar == c::Scalar::Enumeration)
                text(c::public_type_id<T>());
            else
                text(pnm::meta::enumeration::enumerator_name<shape.scalar>());
            std::cout << '}';
        }
    }
    template<class T>
    void metadata(c::Field f, std::optional<c::Bounds> bounds = {}, bool structureField = false)
    {
        f = c::metadata_for<T>(f);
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
        template<c::Units Unit, class T>
        void variable(T&,
                      std::string_view id,
                      std::string_view,
                      std::string_view,
                      c::Variable a,
                      std::optional<c::Bounds> bounds)
        {
            separator();
            std::cout << "{\"id\":";
            text(id);
            std::cout << ",\"kind\":\"variable\",\"access\":\"read\",\"value\":";
            type<T>();
            c::Field f{ a.description };
            f.role = a.role;
            f.unit = a.unit;
            metadata<T>(f, bounds);
            std::cout << '}';
        }
        template<std::meta::info Function>
        void method(std::string_view id, std::string_view, std::string_view, c::Method a)
        {
            using S = c::Signature<decltype(&[:Function:])>;
            constexpr auto parameters = c::wire_parameters<Function>();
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
            template for (constexpr auto i : std::views::iota(0UZ, parameters.size()))
            {
                if constexpr (i > 0)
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
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    std::cout << "{\"namespace\":";
    text(c::MODEL_NAMESPACE);
    std::cout << ",\"version\":";
    text(c::MODEL_VERSION);
    std::cout << ",\"nodes\":[";
    c::visit(model, visitor);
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
            text(c::public_type_id<T>());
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
            text(c::public_type_id<T>());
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
