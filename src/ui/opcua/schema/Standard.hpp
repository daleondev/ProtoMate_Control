#pragma once
#include "StandardIds.hpp"
#include <open62541/server.h>
namespace ui::opcua::schema
{
    UA_StatusCode install_standard_metadata(UA_Server* server);
}
