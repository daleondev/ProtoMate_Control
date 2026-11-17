"""Browse field and argument semantics through the actual integrated server."""
import asyncio
import json
import os
import pytest
from pathlib import Path
from asyncua import ua
from scripts.opcua.sdk_client import Client
from test_coexistence import application  # noqa: F401

ROOT=Path(__file__).resolve().parents[3]

def verify_metadata(endpoint):
    schema=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    units={u['unit']:u for u in schema['engineering_units']}
    types={t['id']:t for t in schema['types']}
    async def scenario():
        async with Client(endpoint) as client:
            ns=await client.get_namespace_index(schema['namespace'])
            ucum_ns=await client.get_namespace_index('https://ucum.org')
            def node(key):return client.get_node(ua.NodeId(key,ns))
            assert await node('ProtoMate/Capabilities/ModelVersion').read_value()==schema['version']
            async def inspect(key,value,info):
                if not info['metadata_node']:
                    with pytest.raises(ua.UaStatusCodeError) as error:
                        await node(key).read_node_class()
                    assert error.value.code == ua.StatusCodes.BadNodeIdUnknown
                    return
                if info.get('role')=='Quantity':
                    eu=await node(key+'/EngineeringUnits').read_value();expected=units[info['engineering_unit']]
                    assert (eu.NamespaceUri,eu.UnitId,eu.DisplayName.Text,eu.Description.Text)==(expected['namespace'],-1,expected['symbol'],expected['description'])
                    refs=await node(key+'/EngineeringUnits').get_references(refs=17597,direction=ua.BrowseDirection.Forward)
                    assert [(r.NodeId.NamespaceIndex,r.NodeId.Identifier) for r in refs]==[(ucum_ns,expected['id'])]
                    entry=client.get_node(refs[0].NodeId)
                    assert await entry.read_node_class()==ua.NodeClass.Object
                    assert (await entry.read_browse_name()).Name==expected['id']
                    assert await entry.read_type_definition()==ua.NodeId(32439,0)
                if 'minimum' in info:
                    limits=await node(key+'/AllowedRange').read_value()
                    assert (limits.Low,limits.High)==(info['minimum'],info['maximum'])
                elem=value.get('element',value)
                if types.get(elem['type'],{}).get('refinement',False):
                    refs=await node(key).get_references(refs=19814,direction=ua.BrowseDirection.Forward)
                    assert [r.NodeId.Identifier for r in refs]==[elem['type']+'/Refinement']
            for typ in schema['types']:
                if typ['kind']!='record':continue
                if typ['refinement']:
                    assert (await node(typ['id']+'/Refinement').read_browse_name()).Name==typ['id']+'/Refinement'
                definition=await node(typ['id']).read_data_type_definition()
                assert [f.Name for f in definition.Fields]==[f['name'] for f in typ['fields']]
                for wire,field in zip(definition.Fields,typ['fields']):
                    assert wire.Description.Text==field['description']
                    value=field['value']
                    if 'array' in value:assert wire.ValueRank==1 and wire.ArrayDimensions==[value['maximum']]
                    elif value.get('type')=='String':assert wire.MaxStringLength==value['capacity']
                    await inspect(typ['id']+'/Refinement/'+field['name'],value,field)
            for variable in (n for n in schema['nodes'] if n['kind']=='variable' and n.get('role')=='Quantity'):
                await inspect(variable['id'],variable['value'],{**variable,'metadata_node':True})
            for method in (n for n in schema['nodes'] if n['kind']=='method'):
                args=method['inputs']+[{**method['output_metadata'],'value':method['output']}]
                refs=await node(method['id']).get_references(refs=129,direction=ua.BrowseDirection.Forward)
                assert {r.BrowseName.Name for r in refs}=={a['name'] for a in args if a['metadata_node']}
                for title,expected in [('InputArguments',method['inputs']),('OutputArguments',args[-1:])]:
                    if not expected:continue
                    wire=await node(method['id']+'/'+title).read_value()
                    assert [a.Description.Text for a in wire]==[a['description'] for a in expected]
                for arg in args:await inspect(method['id']+'/'+arg['name'],arg['value'],arg)
    asyncio.run(scenario())


def test_live_units_shapes_and_refinements(application):
    verify_metadata('opc.tcp://127.0.0.1:4840')


@pytest.mark.skipif(not os.environ.get('OPCUA_ENDPOINT'), reason='Set OPCUA_ENDPOINT for hardware metadata validation')
def test_hardware_metadata():
    verify_metadata(os.environ['OPCUA_ENDPOINT'])
