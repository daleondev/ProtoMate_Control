#pragma once
#include <meta>
#include <string>
#include <string_view>

namespace ui::opcua::catalog
{
    inline constexpr std::string_view MODEL_NAMESPACE{ "urn:protomate:control:v1" };
    // The development model stays at 1.0 until the project owner explicitly requests a version change.
    inline constexpr std::string_view MODEL_VERSION{ "1.0" };
    inline constexpr auto MODEL_ROOT{ std::define_static_string("ProtoMate") };

    consteval std::string node_path(std::string_view parent, std::string_view name)
    {
        std::string path{};
        path.reserve(parent.size() + 1 + name.size());
        path += parent;
        path += '/';
        path += name;
        return path;
    }
}
