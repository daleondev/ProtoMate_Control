#pragma once
#include <open62541/server.h>
#include "StandardIds.hpp"
namespace ui::opcua::schema
{
    UA_StatusCode install_standard_metadata(UA_Server* server);
}
