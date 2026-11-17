"""The reviewed public interface must not silently change on refactoring."""
import csv
import json
import os
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[3]

def test_frozen_reflection_manifest():
    binary=Path(os.environ.get('PROTOMATE_OPCUA_MANIFEST', ROOT/'build/debug-linux/opcua/opcua-model-manifest'))
    actual=json.loads(subprocess.check_output([binary],text=True))
    expected=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    assert actual==expected, 'Regenerate and review the interface manifest before changing the public model'
    ids=[node['id'] for node in actual['nodes']]
    assert len(set(ids))==len(ids)
    assert all('Password' not in identity and 'Credential' not in identity for identity in ids)
    assert 'ProtoMate/System/RemotePermission' in ids
    assert all(node.get('access')=='read' for node in actual['nodes'] if node['kind']=='variable')


def test_engineering_units_match_pinned_opc_foundation_definitions():
    schema = json.loads((ROOT/'docs/opcua/interface.json').read_text())
    source = ROOT/'external/open62541/deps/ua-nodeset/Schema/UNECE_to_OPCUA.csv'
    with source.open(encoding='utf-8-sig', newline='') as stream:
        standard = {int(row['UnitId']): row for row in csv.DictReader(stream)}
    units = schema['engineering_units']
    assert len({unit['unit'] for unit in units}) == len(units)
    custom_ids = set()
    for unit in units:
        if unit['namespace'] == 'http://www.opcfoundation.org/UA/units/un/cefact':
            reference = standard[unit['id']]
            # Symbols deliberately use pneumo's suffix(), checked for every
            # unit by OpcUaUnits.SymbolsMatchPneumoSuffixForEveryQuantity.
            assert unit['description'] == reference['Description']
        else:
            assert unit['namespace'] == 'urn:pneumo:units'
            # Independent implementation of pneumo's documented name-based ID.
            expected = 2166136261
            for byte in unit['unit'].encode('ascii'):
                expected = ((expected ^ byte) * 16777619) & 0xffffffff
            assert unit['id'] == expected & 0x7fffffff
            assert unit['id'] not in custom_ids
            custom_ids.add(unit['id'])


def test_all_numeric_leaves_have_explicit_semantics_and_used_units_only():
    schema=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    types={t['id']:t for t in schema['types']}
    used=set()
    def check(item):
        value=item['value'].get('element',item['value'])
        if value['type'] in ('Double','Int32','UInt32','UInt64'):
            assert item['role'] in ('Quantity','Identifier','Count','Index','Flags'),item
        if item['role']=='Quantity':
            assert value['type'] in ('Double','Int32','UInt32','UInt64'),item
            used.add(item['engineering_unit'])
    for typ in types.values():
        for f in typ.get('fields',[]):check(f)
    for node in schema['nodes']:
        if node['kind']=='variable':check(node)
        if node['kind']=='method':
            for arg in node['inputs']:check(arg)
            check({**node['output_metadata'],'value':node['output']})
    assert used=={u['unit'] for u in schema['engineering_units']}
    assert len(used)<30
    for name in ('JointPosition','CartesianPosition','MotorMove','MotorHome','MotorSpeed','MotorDynamics','HeapSnapshot','StackPage'):
        assert 'Types/'+name in types
    assert 'Types/RobotMove' not in types


def test_nodeset_matches_manifest_and_official_schema():
    from lxml import etree
    ns={'n':'http://opcfoundation.org/UA/2011/03/UANodeSet.xsd'}
    path=ROOT/'docs/opcua/ProtoMate.NodeSet2.xml'
    doc=etree.parse(str(path))
    xsd=etree.XMLSchema(etree.parse(str(ROOT/'external/open62541/deps/ua-nodeset/Schema/UANodeSet.xsd')))
    xsd.assertValid(doc)
    identifiers=doc.xpath('/*/*/@NodeId')
    assert len(identifiers)==len(set(identifiers))
    schema=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    assert all('ns=1;s='+n['id'] in identifiers for n in schema['nodes']+schema['types'])
    for typ in schema['types']:
        if typ['kind']!='record':continue
        for field in typ['fields']:
            key='ns=1;s='+typ['id']+'/Refinement/'+field['name']
            assert (key in identifiers) == field['metadata_node']
            if field['role']=='Quantity':assert key+'/EngineeringUnits' in identifiers
    # Every project reference resolves inside this exact artifact.
    for target in doc.xpath('//n:Reference/text()',namespaces=ns):
        assert not target.startswith('ns=1;') or target in identifiers,target


def test_sparse_metadata_preserves_semantics_without_repeating_definitions():
    schema=json.loads((ROOT/'docs/opcua/interface.json').read_text())
    types={t['id']:t for t in schema['types']}
    def meaningful(value, info, field=False):
        element=value.get('element',value)
        nested=types.get(element['type'],{}).get('refinement',False)
        length=not field and (element['type']=='String' or ('array' in value and not value['array']))
        return info['role']=='Quantity' or 'minimum' in info or nested or length
    for typ in types.values():
        if typ['kind']!='record':continue
        assert typ['refinement']==any(f['metadata_node'] for f in typ['fields'])
        for field in typ['fields']:
            assert field['metadata_node']==meaningful(field['value'],field,True)
    for node in schema['nodes']:
        if node['kind']!='method':continue
        for arg in node['inputs']+[{**node['output_metadata'],'value':node['output']}]:
            assert arg['metadata_node']==meaningful(arg['value'],arg)
    # No field unit or bound was removed to obtain a smaller model.
    assert sum(f['role']=='Quantity' for t in types.values() for f in t.get('fields',[]))==125
    from lxml import etree
    tree=etree.parse(str(ROOT/'docs/opcua/ProtoMate.NodeSet2.xml'))
    ns={'n':'http://opcfoundation.org/UA/2011/03/UANodeSet.xsd'}
    refinements=tree.xpath('//n:UAObject[n:References/n:Reference[@ReferenceType="i=40"]="i=19820"]',namespaces=ns)
    names=[r.get('BrowseName') for r in refinements]
    assert len(names)==len(set(names))
    assert len(tree.xpath('/*/*/@NodeId'))<=850, 'Unexpected address-space expansion'
