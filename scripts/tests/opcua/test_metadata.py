"""Browse field and argument semantics through the actual integrated server."""
import asyncio
import json
from pathlib import Path
from asyncua import ua
from scripts.opcua.sdk_client import Client
from test_coexistence import application  # noqa: F401

ROOT=Path(__file__).resolve().parents[3]

def test_live_units_shapes_and_refinements(application):
    schema=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    units={u['unit']:u for u in schema['engineering_units']}
    async def scenario():
        async with Client('opc.tcp://127.0.0.1:4840') as client:
            ns=await client.get_namespace_index(schema['namespace'])
            def node(key):return client.get_node(ua.NodeId(key,ns))
            async def inspect(key,value,info):
                if info.get('role')=='Quantity':
                    eu=await node(key+'/EngineeringUnits').read_value();expected=units[info['engineering_unit']]
                    assert (eu.NamespaceUri,eu.UnitId,eu.DisplayName.Text)==(expected['namespace'],expected['id'],expected['symbol'])
                if 'minimum' in info:
                    limits=await node(key+'/AllowedRange').read_value()
                    assert (limits.Low,limits.High)==(info['minimum'],info['maximum'])
                elem=value.get('element',value)
                if elem['type'].startswith('Types/') and '/Enums/' not in elem['type']:
                    refs=await node(key).get_references(refs=19814,direction=ua.BrowseDirection.Forward)
                    assert [r.NodeId.Identifier for r in refs]==[elem['type']+'/Refinement']
            for typ in schema['types']:
                if typ['kind']!='record':continue
                definition=await node(typ['id']).read_data_type_definition()
                assert [f.Name for f in definition.Fields]==[f['name'] for f in typ['fields']]
                for wire,field in zip(definition.Fields,typ['fields']):
                    assert wire.Description.Text==field['description']
                    value=field['value']
                    if 'array' in value:assert wire.ValueRank==1 and wire.ArrayDimensions==[value['array']]
                    elif value.get('type')=='String':assert wire.MaxStringLength==value['capacity']
                    await inspect(typ['id']+'/Refinement/'+field['name'],value,field)
            for method in (n for n in schema['nodes'] if n['kind']=='method'):
                args=method['inputs']+[{**method['output_metadata'],'value':method['output']}]
                refs=await node(method['id']).get_references(refs=129,direction=ua.BrowseDirection.Forward)
                assert {r.BrowseName.Name for r in refs}=={a['name'] for a in args}
                for title,expected in [('InputArguments',method['inputs']),('OutputArguments',args[-1:])]:
                    if not expected:continue
                    wire=await node(method['id']+'/'+title).read_value()
                    assert [a.Description.Text for a in wire]==[a['description'] for a in expected]
                for arg in args:await inspect(method['id']+'/'+arg['name'],arg['value'],arg)
    asyncio.run(scenario())
