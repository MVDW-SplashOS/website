#!/usr/bin/env python3
"""cargo metadata | crate.py <name>: the folder of a crate."""
import json, os, sys

print(next(os.path.dirname(p['manifest_path']) for p in json.load(sys.stdin)['packages'] if p['name'] == sys.argv[1]))
