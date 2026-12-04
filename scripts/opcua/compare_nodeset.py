"""Compare the stable nodes, attributes and references of a NodeSet with a running server."""

from collections import defaultdict
from xml.etree import ElementTree

from asyncua import ua

NODESET = "{http://opcfoundation.org/UA/2011/03/UANodeSet.xsd}"
STANDARD = "http://opcfoundation.org/UA/"
UCUM = "https://ucum.org"


async def compare_nodeset(client, path):
    root = ElementTree.parse(path).getroot()
    declared = [STANDARD, *(uri.text for uri in root.find(NODESET + "NamespaceUris"))]
    live = await client.get_namespace_array()

    def id_key(node_id, namespaces):
        return (namespaces[node_id.NamespaceIndex], node_id.Identifier)

    def expected_id(text):
        return id_key(ua.NodeId.from_string(text), declared)

    nodes = {expected_id(n.attrib["NodeId"]): n for n in root if "NodeId" in n.attrib}
    references = defaultdict(set)
    for key, element in nodes.items():
        for ref in element.findall(f"{NODESET}References/{NODESET}Reference"):
            target = expected_id(ref.text)
            relation = expected_id(ref.attrib["ReferenceType"])
            forward = ref.get("IsForward", "true") == "true"
            references[key].add((relation, forward, target))
            if target in nodes:
                references[target].add((relation, not forward, key))

    for (uri, identifier), element in nodes.items():
        key = (uri, identifier)
        node = client.get_node(ua.NodeId(identifier, live.index(uri)))
        # A single bounded Read per node also checks that the stable NodeId resolves.
        attributes = [
            ua.AttributeIds.NodeClass,
            ua.AttributeIds.BrowseName,
            ua.AttributeIds.DisplayName,
            ua.AttributeIds.Description,
        ]
        for name in (
            "AccessLevel",
            "DataType",
            "ValueRank",
            "ArrayDimensions",
            "MinimumSamplingInterval",
            "Executable",
            "UserExecutable",
        ):
            if name in element.attrib:
                attributes.append(ua.AttributeIds[name])
        values = await node.read_attributes(attributes)
        for value in values:
            value.StatusCode.check()
        actual = {attr.name: value.Value.Value for attr, value in zip(attributes, values, strict=True)}
        actual_class = ua.NodeClass(actual["NodeClass"]).name
        assert actual_class == element.tag.removeprefix(NODESET + "UA"), key
        name_ns, name = element.attrib["BrowseName"].split(":", 1)
        qname = actual["BrowseName"]
        assert (live[qname.NamespaceIndex], qname.Name) == (declared[int(name_ns)], name), key
        for attr in ("DisplayName", "Description"):
            assert (actual[attr].Text or "") == (element.findtext(NODESET + attr) or ""), (key, attr)
        for attr in attributes[4:]:
            name, value = attr.name, actual[attr.name]
            expected = element.attrib[name]
            if name == "DataType":
                assert id_key(value, live) == expected_id(expected), (key, name)
            elif name == "ArrayDimensions":
                assert value == [int(x) for x in expected.split(",")], (key, name)
            elif name in ("Executable", "UserExecutable"):
                assert value == (expected == "true"), (key, name)
            else:
                assert value == float(expected), (key, name, value, expected)

        observed = set()
        for ref in await node.get_references(direction=ua.BrowseDirection.Both):
            relation = id_key(ref.ReferenceTypeId, live)
            target = id_key(ref.NodeId, live)
            # open62541 instantiates the standard CommonName Property of SyntaxReferenceEntryType.
            # Its assigned numeric NodeId is local to this server.
            if (
                uri == UCUM
                and relation == (STANDARD, ua.ObjectIds.HasProperty)
                and ref.IsForward
                and ref.NodeClass == ua.NodeClass.Variable
                and target[0] == UCUM
                and isinstance(target[1], int)
                and ref.BrowseName == ua.QualifiedName("CommonName", 0)
            ):
                continue
            observed.add((relation, ref.IsForward, target))
        assert observed == references[key], (
            key,
            "missing",
            references[key] - observed,
            "unexpected",
            observed - references[key],
        )
