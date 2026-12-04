#!/usr/bin/env python3
"""Export the canonical reflection manifest as OPC UA NodeSet2.

Namespace-zero metadata types/references are dependencies from the pinned OPC
Foundation NodeSet, not locally invented definitions. Runtime values and service
callbacks are installed by the application; this file is the public schema.
"""

import argparse
import json
import xml.etree.ElementTree as ET
from pathlib import Path

NS = 'http://opcfoundation.org/UA/2011/03/UANodeSet.xsd'
UAX = 'http://opcfoundation.org/UA/2008/02/Types.xsd'
ET.register_namespace('', NS)
ET.register_namespace('uax', UAX)
BUILTIN = {'Boolean': 1, 'Int32': 6, 'UInt32': 7, 'UInt64': 9, 'Double': 11, 'String': 12}


def generate(schema, destination):
    root = ET.Element(f'{{{NS}}}UANodeSet')

    def sub(parent, name, value=None, uax=False, **attrs):
        item = ET.SubElement(parent, f'{{{UAX if uax else NS}}}{name}', {k: str(v) for k, v in attrs.items()})
        if value is not None:
            item.text = str(value)
        return item

    namespace_uris = sub(root, 'NamespaceUris')
    sub(namespace_uris, 'Uri', schema['namespace'])
    sub(namespace_uris, 'Uri', 'https://ucum.org')
    model = sub(sub(root, 'Models'), 'Model', ModelUri=schema['namespace'], Version=schema['version'])
    sub(model, 'RequiredModel', ModelUri='http://opcfoundation.org/UA/', Version='1.05.06')
    types = {t['id']: t for t in schema['types']}
    units = {u['unit']: u for u in schema['engineering_units']}
    ids = {}

    def identity(value):
        if isinstance(value, int):
            return f'i={value}'
        if isinstance(value, tuple):
            return f'ns={value[0]};s={value[1]}'
        return 'ns=1;s=' + value

    def reference(node, kind, target, forward=True):
        refs = node.find(f'{{{NS}}}References')
        if refs is None:
            refs = sub(node, 'References')
        attrs = {'ReferenceType': identity(kind)}
        if not forward:
            attrs['IsForward'] = 'false'
        sub(refs, 'Reference', identity(target), **attrs)

    def node(kind, key, name=None, description='', browse_ns=1, **attrs):
        assert key not in ids, key
        item = sub(
            root,
            kind,
            NodeId=identity(key),
            BrowseName=f'{browse_ns}:{name or key.rsplit("/", 1)[-1]}',
            **attrs,
        )
        ids[key] = item
        sub(item, 'DisplayName', name or key.rsplit('/', 1)[-1])
        if description:
            sub(item, 'Description', description)
        return item

    def shape(v):
        scalar = v.get('element', v)
        dtype = scalar['type']
        return identity(BUILTIN.get(dtype, dtype)), (1 if 'array' in v else -1), v.get('array')

    def localized(parent, name, text):
        value = sub(parent, name, uax=True)
        sub(value, 'Locale', 'en', uax=True)
        sub(value, 'Text', text, uax=True)

    def extension(parent, name, encoding):
        ex = sub(parent, 'ExtensionObject', uax=True)
        sub(sub(ex, 'TypeId', uax=True), 'Identifier', f'i={encoding}', uax=True)
        return sub(sub(ex, 'Body', uax=True), name, uax=True)

    def prop(parent, name, dtype, ns=0):
        p = node(
            'UAVariable',
            parent + '/' + name,
            name,
            browse_ns=ns,
            DataType=identity(dtype),
            ValueRank=-1,
            AccessLevel=1,
        )
        reference(p, 46, parent, False)
        reference(p, 40, 68)
        return sub(p, 'Value')

    def metadata(parent, value, info, structure_field=False):
        if 'engineering_unit' in info:
            u = units[info['engineering_unit']]
            value_node = prop(parent, 'EngineeringUnits', 887)
            property_node = ids[parent + '/EngineeringUnits']
            eu = extension(value_node, 'EUInformation', 888)
            sub(eu, 'NamespaceUri', u['namespace'], uax=True)
            sub(eu, 'UnitId', -1, uax=True)
            localized(eu, 'DisplayName', u['symbol'])
            localized(eu, 'Description', u['description'])
            entry_key = (2, u['id'])
            if entry_key not in ids:
                entry = node('UAObject', entry_key, u['id'], browse_ns=2)
                reference(entry, 40, 32439)
            reference(property_node, 17597, entry_key)
        if 'minimum' in info:
            r = extension(prop(parent, 'AllowedRange', 884, ns=1), 'Range', 885)
            sub(r, 'Low', info['minimum'], uax=True)
            sub(r, 'High', info['maximum'], uax=True)
        if not structure_field and value.get('type') == 'String':
            sub(prop(parent, 'MaxStringLength', 7), 'UInt32', value['capacity'], uax=True)
        if not structure_field and 'array' in value and not value['array']:
            sub(prop(parent, 'MaxArrayLength', 7), 'UInt32', value['maximum'], uax=True)

    def variable(key, parent, relation, value, info, live=False, structure_field=False):
        dtype, rank, dimensions = shape(value)
        if structure_field and dimensions is not None:
            dimensions = value['maximum']
        attrs = {'DataType': dtype, 'ValueRank': rank, 'AccessLevel': int(live)}
        if dimensions is not None:
            attrs['ArrayDimensions'] = dimensions
        if live:
            attrs['MinimumSamplingInterval'] = 50
        v = node('UAVariable', key, description=info.get('description', ''), **attrs)
        reference(v, relation, parent, False)
        reference(v, 40, 17497 if 'engineering_unit' in info else 63)
        elem = value.get('element', value)
        if elem['type'] in types and types[elem['type']].get('refinement', False):
            reference(v, 19814, elem['type'] + '/Refinement')
        metadata(key, value, info, structure_field)
        return v

    root_node = node('UAObject', 'ProtoMate', description='ProtoMate control v1')
    reference(root_node, 35, 85, False)
    reference(root_node, 40, 58)
    for t in schema['types']:
        d = node('UADataType', t['id'])
        reference(d, 45, 29 if t['kind'] == 'enum' else 22, False)
        definition = sub(d, 'Definition', Name=t['id'].rsplit('/', 1)[-1])
        if t['kind'] == 'enum':
            for f in t['values']:
                sub(definition, 'Field', Name=f['name'], Value=f['value'])
            continue
        encoding = node('UAObject', t['id'] + '/DefaultBinary', 'Default Binary', browse_ns=0)
        reference(encoding, 38, t['id'], False)
        reference(encoding, 40, 76)
        if t['refinement']:
            refinement = node('UAObject', t['id'] + '/Refinement', t['id'] + '/Refinement')
            refinement.find(f'{{{NS}}}DisplayName').text = 'Refinement'
            reference(refinement, 19846, t['id'], False)
            reference(refinement, 40, 19820)
        for f in t['fields']:
            dtype, rank, dimensions = shape(f['value'])
            attrs = {'Name': f['name'], 'DataType': dtype, 'ValueRank': rank}
            if dimensions is not None:
                attrs['ArrayDimensions'] = f['value']['maximum']
            if f['value'].get('type') == 'String':
                attrs['MaxStringLength'] = f['value']['capacity']
            item = sub(definition, 'Field', **attrs)
            sub(item, 'Description', f['description'])
            if f['metadata_node']:
                variable(
                    t['id'] + '/Refinement/' + f['name'],
                    t['id'] + '/Refinement',
                    19815,
                    f['value'],
                    f,
                    structure_field=True,
                )

    def arguments(parent, title, args):
        if not args:
            return
        a = node(
            'UAVariable',
            parent + '/' + title,
            title,
            browse_ns=0,
            DataType='i=296',
            ValueRank=1,
            ArrayDimensions=len(args),
            AccessLevel=1,
        )
        reference(a, 46, parent, False)
        reference(a, 40, 68)
        seq = sub(sub(a, 'Value'), 'ListOfExtensionObject', uax=True)
        for arg in args:
            b = extension(seq, 'Argument', 297)
            sub(b, 'Name', arg['name'], uax=True)
            dtype, rank, dims = shape(arg['value'])
            sub(sub(b, 'DataType', uax=True), 'Identifier', dtype, uax=True)
            sub(b, 'ValueRank', rank, uax=True)
            ds = sub(b, 'ArrayDimensions', uax=True)
            if dims is not None:
                sub(ds, 'UInt32', dims, uax=True)
            localized(b, 'Description', arg.get('description', ''))

    for n in schema['nodes']:
        key = n['id']
        parent = key.rsplit('/', 1)[0]
        if n['kind'] == 'object':
            o = node('UAObject', key, description=n['description'])
            reference(o, 47, parent, False)
            reference(o, 40, 58)
        elif n['kind'] == 'variable':
            variable(key, parent, 47, n['value'], n, True)
        else:
            m = node('UAMethod', key, description=n['description'], Executable='true')
            reference(m, 47, parent, False)
            outputs = [{**n['output_metadata'], 'value': n['output']}]
            arguments(key, 'InputArguments', n['inputs'])
            arguments(key, 'OutputArguments', outputs)
            for arg in n['inputs'] + outputs:
                if arg['metadata_node']:
                    variable(key + '/' + arg['name'], key, 129, arg['value'], arg)
    ET.indent(root)
    ET.ElementTree(root).write(destination, encoding='utf-8', xml_declaration=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(json.loads(args.manifest.read_text()), args.output)
