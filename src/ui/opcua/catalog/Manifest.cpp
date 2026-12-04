#include "EngineeringUnits.hpp"
#include "Model.hpp"
#include "Schema.hpp"
#include <cstdlib>
#include <iomanip>
#include <iostream>

namespace c = ui::opcua::catalog;
namespace
{
    void text(std::string_view value)
    {
        constexpr unsigned control_limit{ 0x20U };
        constexpr unsigned nibble_mask{ 0xFU };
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
                    if (c < control_limit) {
                        std::cout << R"(\u00)" << hex[c >> 4] << hex[c & nibble_mask];
                    }
                    else {
                        std::cout.put(static_cast<char>(c));
                    }
            }
        }
        std::cout.put('"');
    }
    template<class T>
    void type()
    {
        constexpr auto shape{ c::value_shape<T>() };
        if constexpr (shape.array) {
            std::cout << "{\"array\":" << shape.dimension() << ",\"maximum\":" << shape.maximum
                      << ",\"element\":";
            type<typename c::Array<T>::Element>();
            std::cout << '}';
        }
        else if constexpr (shape.string) {
            std::cout << R"({"type":"String","capacity":)" << shape.maximum << '}';
        }
        else {
            std::cout << "{\"type\":";
            if constexpr (shape.scalar == c::Scalar::Structure || shape.scalar == c::Scalar::Enumeration) {
                text(c::public_type_id<T>());
            }
            else {
                text(pnm::meta::enumeration::enumerator_name<shape.scalar>());
            }
            std::cout << '}';
        }
    }
    template<class T>
    void metadata(c::Field f, std::optional<c::Bounds> bounds = {}, bool structure_field = false)
    {
        f = c::metadata_for<T>(f);
        std::cout << ",\"metadata_node\":"
                  << (c::needs_metadata<T>(f, bounds, structure_field) ? "true" : "false");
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
        if (bounds) {
            std::cout << ",\"minimum\":" << bounds->minimum << ",\"maximum\":" << bounds->maximum;
        }
    }
    template<std::meta::info Member>
    void write_field(bool structure_field)
    {
        using Field = c::ExportedField<Member>;
        std::cout << R"({"name":)";
        text(Field::NAME);
        std::cout << R"(,"value":)";
        type<typename Field::Value>();
        metadata<typename Field::Value>(Field::METADATA, Field::BOUNDS, structure_field);
        std::cout << '}';
    }
    struct Manifest
    {
        bool first{ true };
        void separator()
        {
            if (!first) {
                std::cout << ',';
            }
            first = false;
            std::cout << '\n';
        }
        void object(c::NodeLocation location, c::Object a)
        {
            separator();
            std::cout << "{\"id\":";
            text(location.id);
            std::cout << R"(,"kind":"object","description":)";
            text(a.description);
            std::cout << '}';
        }
        template<c::Units Unit, class T>
        void variable(T& /*unused*/, c::NodeLocation location, c::Variable a, std::optional<c::Bounds> bounds)
        {
            separator();
            std::cout << "{\"id\":";
            text(location.id);
            std::cout << R"(,"kind":"variable","access":"read","value":)";
            type<T>();
            c::Field f{ a.description };
            f.role = a.role;
            f.unit = a.unit;
            metadata<T>(f, bounds);
            std::cout << '}';
        }
        template<std::meta::info Function>
        void method(c::NodeLocation location, c::Method a)
        {
            using S = c::Signature<decltype(&[:Function:])>;
            constexpr auto parameters{ c::wire_parameters<Function>() };
            separator();
            std::cout << "{\"id\":";
            text(location.id);
            std::cout << R"(,"kind":"method","access":)";
            switch (a.access) {
                case c::Access::ReadOnly:
                    text("read");
                    break;
                case c::Access::Cleanup:
                    text("cleanup");
                    break;
                case c::Access::Command:
                    text("command");
                    break;
            }
            std::cout << ",\"description\":";
            text(a.description);
            std::cout << ",\"inputs\":[";
            template for (constexpr auto i : std::views::iota(0UZ, parameters.size()))
            {
                if constexpr (i > 0) {
                    std::cout << ',';
                }
                write_field<parameters[i]>(false);
            }
            std::cout << "],\"output\":";
            type<typename S::Return>();
            constexpr auto result{ c::annotation<c::Result>(Function) };
            std::cout << R"(,"output_metadata":{"name":"result")";
            metadata<typename S::Return>(result ? result->field : c::Field{ "Operation result" });
            std::cout << "}}";
        }
    };
}
int main()
try {
    static_assert(c::valid_schema<c::Model>());
    c::Model model{};
    Manifest visitor{};
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    std::cout << "{\"namespace\":";
    text(c::MODEL_NAMESPACE);
    std::cout << ",\"version\":";
    text(c::MODEL_VERSION);
    std::cout << ",\"nodes\":[";
    c::visit(model, visitor);
    std::cout << "\n],\"types\":[";
    bool first{ true };
    template for (constexpr auto info : c::reachable_types<c::Model>())
    {
        using T = typename[:info:];
        if (!first) {
            std::cout << ',';
        }
        first = false;
        std::cout << "\n{\"id\":";
        if constexpr (std::is_enum_v<T>) {
            text(c::public_type_id<T>());
            std::cout << R"(,"kind":"enum","values":[)";
            constexpr auto names{ pnm::meta::enumeration::enumerator_names<T>() };
            constexpr auto values{ pnm::meta::enumeration::underlying_enumerators<T>() };
            for (unsigned i{}; i < names.size(); ++i) {
                if (i) {
                    std::cout << ',';
                }
                std::cout << "{\"name\":";
                text(names[i]);
                std::cout << ",\"value\":" << +values[i] << '}';
            }
            std::cout << "]}";
        }
        else {
            text(c::public_type_id<T>());
            std::cout << R"(,"kind":"record","refinement":)" << (c::has_refinement<T>() ? "true" : "false")
                      << ",\"fields\":[";
            bool first_field{ true };
            template for (constexpr auto field : c::fields<T>())
            {
                if (!first_field) {
                    std::cout << ',';
                }
                first_field = false;
                write_field<field>(true);
            }
            std::cout << "]}";
        }
    }
    std::cout << "\n],\"engineering_units\":[";
    first = true;
    for (auto id : c::used_units<c::Model>()) {
        const auto& unit{ c::engineering_unit_definition(id) };
        if (!first) {
            std::cout << ',';
        }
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
    return std::cout ? EXIT_SUCCESS : EXIT_FAILURE;
} catch (const std::exception& error) {
    std::cerr << "OPC UA manifest generation failed: " << error.what() << '\n';
    return EXIT_FAILURE;
} catch (...) {
    std::cerr << "OPC UA manifest generation failed\n";
    return EXIT_FAILURE;
}
