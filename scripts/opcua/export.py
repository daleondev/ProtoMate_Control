#!/usr/bin/env python3
"""Export all public interface artifacts from one compiled reflection graph."""

import argparse
import json
import subprocess
from pathlib import Path

import nodeset
import reference

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('generator', type=Path)
parser.add_argument('output', type=Path)
args = parser.parse_args()
schema = json.loads(subprocess.check_output([args.generator.resolve()], text=True))
args.output.mkdir(parents=True, exist_ok=True)
manifest = args.output / 'interface.json'
manifest.write_text(json.dumps(schema, indent=2, ensure_ascii=False) + '\n')
reference.generate(manifest, args.output / 'nodes.md')
nodeset.generate(schema, args.output / 'ProtoMate.NodeSet2.xml')
