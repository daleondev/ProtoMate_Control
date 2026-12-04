#!/usr/bin/env python3
"""Generate readable documentation from the canonical reflection manifest."""

import argparse
import json
from pathlib import Path


def generate(source, destination):
    schema = json.loads(source.read_text())

    def describe(value):
        if 'array' in value:
            size = value['array'] or '≤' + str(value['maximum'])
            return f'{describe(value["element"])}[{size}]'
        name = value['type']
        return name + (f' (≤{value["capacity"]} UTF-8 bytes)' if 'capacity' in value else '')

    def units(item):
        text = item.get('unit') or item.get('role', '')
        if 'minimum' in item:
            text += f' [{item["minimum"]}, {item["maximum"]}]'
        return text

    lines = [
        '# ProtoMate OPC UA node reference',
        '',
        f'Namespace: `{schema["namespace"]}` · model `{schema["version"]}`.',
        '',
        'Generated from [interface.json](interface.json); [NodeSet2](ProtoMate.NodeSet2.xml) describes the same model.',
        '',
        (
            'Commands require local permission, a supervised control generation and increasing request IDs. '
            'Receipts acknowledge submission, not completed motion. All times without an explicit UTC label are monotonic.'
        ),
        '',
        (
            'EngineeringUnits use reflected pneumo UCUM identities, suffixes and descriptions. Numeric EUInformation.unitId is -1; HasDictionaryEntry points to the exact UCUM string NodeId in https://ucum.org. Ordinary descriptions and size limits use standard DataTypeDefinition/Argument metadata. Shared DataTypeRefinement objects describe only fields with additional semantics; '
            'HasArgumentDescription variables are emitted only for additional argument semantics. '
            'AllowedRange is a hard input-validation range, not the OPC UA EURange used for percent deadband.'
        ),
        '',
    ]
    for node in schema['nodes']:
        lines += ['## `' + node['id'] + '`', '', node['description'], '']
        if node['kind'] == 'variable':
            lines += [f'Read: `{describe(node["value"])}` · {units(node)}.', '']
        elif node['kind'] == 'method':
            lines += [
                f'Access: **{node["access"]}**.',
                '',
                '| Argument | Type | Units / bounds | Description |',
                '|---|---|---|---|',
            ]
            for p in node['inputs'] + [{**node['output_metadata'], 'value': node['output']}]:
                lines += [f'| `{p["name"]}` | `{describe(p["value"])}` | {units(p)} | {p["description"]} |']
            lines += ['']
    for typ in schema['types']:
        lines += ['## `' + typ['id'] + '`', '']
        if typ['kind'] == 'enum':
            lines += ['| Enumerator | Value |', '|---|---:|']
            lines += [f'| {x["name"]} | {x["value"]} |' for x in typ['values']]
        else:
            lines += ['| Field | Type | Units / bounds | Description |', '|---|---|---|---|']
            for f in typ['fields']:
                lines += [f'| `{f["name"]}` | `{describe(f["value"])}` | {units(f)} | {f["description"]} |']
        lines += ['']
    lines += [
        '## Reachable engineering units',
        '',
        'Only units used by exported values, arguments or nested fields are included in the firmware table.',
        '',
        '| pneumo unit | UCUM ID | Symbol | Description |',
        '|---|---|---|---|',
    ]
    for u in schema['engineering_units']:
        lines += [f'| `{u["unit"]}` | `{u["id"]}` | {u["symbol"]} | {u["description"]} |']
    destination.write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(args.manifest, args.output)
