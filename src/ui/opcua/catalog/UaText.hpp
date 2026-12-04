#pragma once
#include <open62541/types.h>
#include <string_view>

namespace ui::opcua::catalog
{
    inline UA_String ua_string(std::string_view value)
    {
        // open62541 models borrowed and owned strings with the same mutable byte pointer.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast,cppcoreguidelines-pro-type-reinterpret-cast)
        return { value.size(), reinterpret_cast<UA_Byte*>(const_cast<char*>(value.data())) };
    }
    inline UA_NodeId ua_id(UA_UInt16 ns, std::string_view value)
    {
        UA_NodeId id{};
        id.namespaceIndex = ns;
        id.identifierType = UA_NODEIDTYPE_STRING;
        // The identifier type above selects the string member of the open62541 union.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access)
        id.identifier.string = ua_string(value);
        return id;
    }
    inline UA_LocalizedText ua_text(std::string_view value) { return { ua_string("en"), ua_string(value) }; }
}
