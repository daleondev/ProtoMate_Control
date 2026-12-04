"""Preserve generated application DataTypeDefinition metadata in open62541 1.5.10.

The upstream layout descriptor cannot retain descriptions, fixed dimensions or
string bounds. On our namespace's types only, use the application-generated
reader. All other attributes and namespaces retain the upstream implementation.
"""

import sys
from pathlib import Path

source, output = map(Path, sys.argv[1:])
version = (source.parents[2] / "CMakeLists.txt").read_text()
for component, expected in (("MAJOR", 1), ("MINOR", 5), ("PATCH", 10)):
    if f"set(OPEN62541_VER_{component} {expected})" not in version:
        raise SystemExit("Review the DataTypeDefinition adapter for this open62541 version")
text = source.read_text()
anchor = '''    case UA_ATTRIBUTEID_DATATYPEDEFINITION: {
        CHECK_NODECLASS(UA_NODECLASS_DATATYPE);
#ifdef UA_ENABLE_TYPEDESCRIPTION
'''
if text.count(anchor) != 1:
    raise SystemExit('open62541 attribute reader changed; review the application definition adapter')
replacement = (
    anchor
    + '''        if(node->head.context && node->head.nodeId.namespaceIndex > 0) {
            size_t protoNamespace = 0;
            UA_String uri = UA_STRING("urn:protomate:control:v1");
            if(UA_Server_getNamespaceByName(server, uri, &protoNamespace) == UA_STATUSCODE_GOOD &&
               protoNamespace == node->head.nodeId.namespaceIndex) {
                const ProtoMateTypeDefinition *definition =
                    (const ProtoMateTypeDefinition*)node->head.context;
                retval = definition->read(server, node->head.nodeId.namespaceIndex, &v->value);
                break;
            }
        }
'''
)
text = '#include "TypeDefinition.h"\n' + text.replace(anchor, replacement)
if not output.exists() or output.read_text() != text:
    output.write_text(text)
