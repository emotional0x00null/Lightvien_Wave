#!/usr/bin/env python3
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
"""Prepend the LightOS copyright line to every source file (idempotent).

usage: python3 tools/add_copyright.py        (run from anywhere; operates on the repo root)
"""
import os, sys

TEXT = "Copyright \u00a9 2026 exaspot\u2122 LightOS\u2122.  All Rights Reserved."
BLOCK = {'.c', '.cpp', '.h', '.ld'}          # /* ... */
SEMI  = {'.asm'}                              # ; ...
HASH  = {'.sh', '.py', '.ps1', '.yml', '.yaml', '.inf', '.dec', '.dsc'}  # # ...
HASH_NAMES = {'grub.cfg'}
SKIP_DIRS = {'build', '.git', '__pycache__', 'iso_root'}

root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

def style(path):
    name = os.path.basename(path); ext = os.path.splitext(name)[1].lower()
    if name in HASH_NAMES or ext in HASH: return '#'
    if ext in SEMI: return ';'
    if ext in BLOCK: return '/*'
    return None

def line_for(st):
    return {'#': '# ' + TEXT, ';': '; ' + TEXT, '/*': '/* ' + TEXT + ' */'}[st]

added = skipped = 0
for dp, dirs, files in os.walk(root):
    dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
    for f in files:
        p = os.path.join(dp, f); st = style(p)
        if not st: continue
        data = open(p, 'rb').read()
        if b'exaspot' in data[:600]:
            skipped += 1; continue
        nl = b'\r\n' if b'\r\n' in data[:4096] else b'\n'
        header = (line_for(st)).encode('utf-8') + nl
        bom = b''
        if data.startswith(b'\xef\xbb\xbf'): bom, data = data[:3], data[3:]
        # keep a shebang (and a python coding cookie) as the first line(s)
        keep = b''
        if data.startswith(b'#!'):
            i = data.find(b'\n') + 1 or len(data)
            keep, data = data[:i], data[i:]
            if f.endswith('.py') and data[:20].lstrip().startswith(b'# -*-'):
                j = data.find(b'\n') + 1 or len(data); keep += data[:j]; data = data[j:]
        open(p, 'wb').write(bom + keep + header + data)
        added += 1
print(f"copyright added to {added} files, {skipped} already had it")
