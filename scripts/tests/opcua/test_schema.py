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
            assert unit['namespace'] == 'urn:protomate:units'
            assert unit['id'] >= 1000  # Do not reuse the retired custom enum's IDs.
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
            assert key in identifiers
            if field['role']=='Quantity':assert key+'/EngineeringUnits' in identifiers
    # Every project reference resolves inside this exact artifact.
    for target in doc.xpath('//n:Reference/text()',namespaces=ns):
        assert not target.startswith('ns=1;') or target in identifiers,target
