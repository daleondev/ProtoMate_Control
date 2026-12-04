#pragma once
#include <open62541/server.h>
/* Only installed on ProtoMate application DataType nodes. Static lifetime; no owned UA
 * memory. The generated reader returns an owned variant to the SDK. */
struct ProtoMateTypeDefinition
{
    UA_StatusCode (*read)(UA_Server*, UA_UInt16, UA_Variant*);
};
#ifndef __cplusplus
typedef struct ProtoMateTypeDefinition ProtoMateTypeDefinition;
#endif
