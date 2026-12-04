"""Browse field and argument semantics through the actual integrated server."""

import asyncio
import json
import os
from pathlib import Path

import pytest
from asyncua import ua

from scripts.opcua.compare_nodeset import compare_nodeset
from scripts.opcua.sdk_client import Client

ROOT = Path(__file__).resolve().parents[3]


def verify_metadata(endpoint):
    schema = json.loads((ROOT / 'docs/opcua/interface.json').read_text())
    units = {u['unit']: u for u in schema['engineering_units']}
    types = {t['id']: t for t in schema['types']}

    async def scenario():
        async with Client(endpoint) as client:
            await compare_nodeset(client, ROOT / 'docs/opcua/ProtoMate.NodeSet2.xml')
            ns = await client.get_namespace_index(schema['namespace'])
            ucum_ns = await client.get_namespace_index('https://ucum.org')

            def node(key):
                return client.get_node(ua.NodeId(key, ns))

            def shape(value, field=False):
                types = {'Int32': 6, 'UInt32': 7, 'UInt64': 9, 'Boolean': 1, 'String': 12, 'Double': 11}
                tag = value.get('element', value)['type']
                dtype = ua.NodeId(types[tag], 0) if tag in types else ua.NodeId(tag, ns)
                dimensions = [value['maximum' if field else 'array']] if 'array' in value else []
                return dtype, 1 if 'array' in value else -1, dimensions

            assert await node('ProtoMate/Capabilities/ModelVersion').read_value() == schema['version']

            async def inspect(key, value, info, structure_field=False):
                if not info['metadata_node']:
                    with pytest.raises(ua.UaStatusCodeError) as error:
                        await node(key).read_node_class()
                    assert error.value.code == ua.StatusCodes.BadNodeIdUnknown
                    return
                if info.get('role') == 'Quantity':
                    eu = await node(key + '/EngineeringUnits').read_value()
                    expected = units[info['engineering_unit']]
                    assert (eu.NamespaceUri, eu.UnitId, eu.DisplayName.Text, eu.Description.Text) == (
                        expected['namespace'],
                        -1,
                        expected['symbol'],
                        expected['description'],
                    )
                    refs = await node(key + '/EngineeringUnits').get_references(
                        refs=17597, direction=ua.BrowseDirection.Forward
                    )
                    assert [(r.NodeId.NamespaceIndex, r.NodeId.Identifier) for r in refs] == [
                        (ucum_ns, expected['id'])
                    ]
                    entry = client.get_node(refs[0].NodeId)
                    assert await entry.read_node_class() == ua.NodeClass.Object
                    assert (await entry.read_browse_name()).Name == expected['id']
                    assert await entry.read_type_definition() == ua.NodeId(32439, 0)
                if 'minimum' in info:
                    limits = await node(key + '/AllowedRange').read_value()
                    assert (limits.Low, limits.High) == (info['minimum'], info['maximum'])
                if not structure_field and value.get('type') == 'String':
                    assert await node(key + '/MaxStringLength').read_value() == value['capacity']
                if not structure_field and 'array' in value and value['array'] == 0:
                    assert await node(key + '/MaxArrayLength').read_value() == value['maximum']
                elem = value.get('element', value)
                if types.get(elem['type'], {}).get('refinement', False):
                    refs = await node(key).get_references(refs=19814, direction=ua.BrowseDirection.Forward)
                    assert [r.NodeId.Identifier for r in refs] == [elem['type'] + '/Refinement']

            for typ in schema['types']:
                definition = await node(typ['id']).read_data_type_definition()
                if typ['kind'] == 'enum':
                    assert [(f.Name, f.Value) for f in definition.Fields] == [
                        (f['name'], f['value']) for f in typ['values']
                    ], typ['id']
                    continue
                assert definition.DefaultEncodingId == ua.NodeId(typ['id'] + '/DefaultBinary', ns)
                if typ['refinement']:
                    assert (await node(typ['id'] + '/Refinement').read_browse_name()).Name == typ[
                        'id'
                    ] + '/Refinement'
                assert [f.Name for f in definition.Fields] == [f['name'] for f in typ['fields']]
                for wire, field in zip(definition.Fields, typ['fields']):
                    assert wire.Description.Text == field['description']
                    value = field['value']
                    assert (wire.DataType, wire.ValueRank, wire.ArrayDimensions or []) == shape(value, True)
                    assert not wire.IsOptional
                    if 'array' in value:
                        assert wire.ValueRank == 1 and wire.ArrayDimensions == [value['maximum']]
                    elif value.get('type') == 'String':
                        assert wire.MaxStringLength == value['capacity']
                    await inspect(typ['id'] + '/Refinement/' + field['name'], value, field, True)
            for variable in (n for n in schema['nodes'] if n['kind'] == 'variable'):
                await inspect(variable['id'], variable['value'], {**variable, 'metadata_node': True})
            permission = await node('ProtoMate/System/RemotePermission').read_value()
            for method in (n for n in schema['nodes'] if n['kind'] == 'method'):
                executable = await node(method['id']).read_attribute(ua.AttributeIds.UserExecutable)
                assert executable.Value.Value == (permission or method['access'] != 'command'), method['id']
                args = method['inputs'] + [{**method['output_metadata'], 'value': method['output']}]
                refs = await node(method['id']).get_references(refs=129, direction=ua.BrowseDirection.Forward)
                assert {r.BrowseName.Name for r in refs} == {a['name'] for a in args if a['metadata_node']}
                for title, expected in [('InputArguments', method['inputs']), ('OutputArguments', args[-1:])]:
                    if not expected:
                        continue
                    wire = await node(method['id'] + '/' + title).read_value()
                    assert [a.Description.Text for a in wire] == [a['description'] for a in expected]
                    for actual, item in zip(wire, expected, strict=True):
                        assert actual.Name == item['name']
                        assert (actual.DataType, actual.ValueRank, actual.ArrayDimensions or []) == shape(
                            item['value']
                        )
                for arg in args:
                    await inspect(method['id'] + '/' + arg['name'], arg['value'], arg)

    asyncio.run(scenario())


def test_live_units_shapes_and_refinements(application):
    verify_metadata('opc.tcp://127.0.0.1:4840')


@pytest.mark.skipif(
    not os.environ.get('OPCUA_ENDPOINT'), reason='Set OPCUA_ENDPOINT for hardware metadata validation'
)
def test_hardware_metadata():
    verify_metadata(os.environ['OPCUA_ENDPOINT'])
