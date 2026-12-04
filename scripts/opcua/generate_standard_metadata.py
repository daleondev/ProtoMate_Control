"""Generate the small standard metadata dependency set from the pinned UA NodeSet.

Only declaration dependencies are traversed; unrelated subtype trees are omitted.
The existing reduced namespace supplies the fundamental nodes below.
"""

import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

source, output = map(Path, sys.argv[1:])
root = ET.parse(source).getroot()
ns = {'u': root.tag.partition('}')[0][1:]}
aliases = {n.attrib['Alias']: n.text for n in root.findall('u:Aliases/u:Alias', ns)}
nodes = {n.attrib['NodeId']: n for n in root if 'NodeId' in n.attrib}


def number(value):
    value = aliases.get(value, value)
    if not value.startswith('i='):
        raise ValueError(value)
    return int(value[2:])


base = {
    1,
    2,
    3,
    4,
    5,
    6,
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    15,
    16,
    17,
    18,
    19,
    20,
    21,
    22,
    23,
    24,
    26,
    27,
    28,
    29,
    30,
    31,
    32,
    33,
    34,
    35,
    36,
    37,
    38,
    39,
    40,
    41,
    44,
    45,
    46,
    47,
    48,
    49,
    50,
    51,
    52,
    53,
    54,
    56,
    58,
    62,
    63,
    68,
    69,
    72,
    76,
    77,
    78,
    80,
    90,
}
selected = {}


def visit(identifier):
    if identifier in base or identifier in selected:
        return
    n = nodes[f'i={identifier}']
    selected[identifier] = n
    if 'DataType' in n.attrib:
        visit(number(n.attrib['DataType']))
    for ref in n.findall('u:References/u:Reference', ns):
        rt = number(ref.attrib['ReferenceType'])
        forward = ref.get('IsForward', 'true') == 'true'
        if (rt == 45 and not forward) or (forward and rt in (46, 19815, 38, 40, 37)):
            visit(number(ref.text))


for identifier in (129, 19814, 19815, 19846, 19820, 17497, 887, 884, 889, 886, 17597, 32439):
    visit(identifier)
# Registration dependencies precede declarations. Forward children follow parents.
ordered = []
done = set(base)


def order(identifier):
    if identifier in done:
        return
    n = selected[identifier]
    refs = n.findall('u:References/u:Reference', ns)
    for ref in refs:
        rt = number(ref.attrib['ReferenceType'])
        forward = ref.get('IsForward', 'true') == 'true'
        if (rt == 45 and not forward) or (rt in (40, 37) and forward):
            order(number(ref.text))
    if 'DataType' in n.attrib:
        order(number(n.attrib['DataType']))
    parent = n.get('ParentNodeId')
    if parent:
        order(number(parent))
    done.add(identifier)
    ordered.append(identifier)


for identifier in selected:
    order(identifier)
rows = []
for i in ordered:
    n = selected[i]
    refs = n.findall('u:References/u:Reference', ns)
    parent = 0
    relation = 0
    definition = 0
    rule = 0
    for ref in refs:
        rt = number(ref.attrib['ReferenceType'])
        forward = ref.get('IsForward', 'true') == 'true'
        if not forward and rt in (45, 46, 19815, 38, 47):
            parent, relation = number(ref.text), rt
        if forward and rt == 40:
            definition = number(ref.text)
        if forward and rt == 37:
            rule = number(ref.text)
    kind = n.tag.partition('}')[2]
    desc = n.findtext('u:Description', '', ns)
    inverse = n.findtext('u:InverseName', '', ns)
    fields = {
        'name': json.dumps(n.get('BrowseName')),
        'description': json.dumps(desc),
        'inverse': json.dumps(inverse),
        'id': i,
        'parent': parent,
        'relation': relation,
        'data_type': number(n.get('DataType', 'i=24')),
        'rank': n.get('ValueRank', '-1'),
        'definition': definition,
        'rule': rule,
        'kind': f'StandardKind::{kind}',
        'abstract': str(n.get('IsAbstract', 'false')).lower(),
    }
    rows.append('    {' + ', '.join(f'.{name} = {value}' for name, value in fields.items()) + '},')
text = (
    '// Generated from the pinned OPC Foundation NodeSet; do not edit.\ninline constexpr StandardNode STANDARD_NODES[]{\n'
    + '\n'.join(rows)
    + '\n};\n'
)
output.parent.mkdir(parents=True, exist_ok=True)
if not output.exists() or output.read_text() != text:
    output.write_text(text)

constants = '#pragma once\nnamespace ui::opcua::schema {\n'
for i in (129, 19814, 19815, 19846, 19820, 17497, 17597, 32439):
    constants += f'inline constexpr unsigned {selected[i].get("BrowseName").upper()} = {i}u;\n'
constants += '}\n'
ids = output.with_name('StandardIds.hpp')
if not ids.exists() or ids.read_text() != constants:
    ids.write_text(constants)
