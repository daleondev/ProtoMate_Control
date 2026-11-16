"""The reviewed public interface must not silently change on refactoring."""
import csv
import json
import os
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[4]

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
            assert unit['symbol'] == reference['DisplayName']
            assert unit['description'] == reference['Description']
        else:
            assert unit['namespace'] == 'urn:protomate:units'
            assert unit['id'] >= 1000  # Do not reuse the retired custom enum's IDs.
            assert unit['id'] not in custom_ids
            custom_ids.add(unit['id'])
