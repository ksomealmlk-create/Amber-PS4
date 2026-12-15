#!/usr/bin/env python3
"""ينشئ pkg.gp4 يصف كل ملفات وفولدرات مجلد التجهيز (PkgTool يحتاج كل فولدر مصرّحاً به)."""
import os, sys, time
root = sys.argv[1]; cid = 'IV0000-AMBR00001_00-AMBEREMBER000000'
files = []; dirs = set()
for dp, dn, fn in os.walk(root):
    for f in fn:
        if f == 'pkg.gp4': continue
        rel = os.path.relpath(os.path.join(dp, f), root).replace(os.sep, '/')
        files.append(rel)
        d = os.path.dirname(rel)
        while d: dirs.add(d); d = os.path.dirname(d)
files.sort()
def tree():
    top = {}
    for d in sorted(dirs):
        node = top
        for part in d.split('/'): node = node.setdefault(part, {})
    return top
def emit(node, ind):
    s = ''
    for k in sorted(node):
        if node[k]: s += f'{ind}<dir targ_name="{k}">\n' + emit(node[k], ind + '  ') + f'{ind}</dir>\n'
        else: s += f'{ind}<dir targ_name="{k}" />\n'
    return s
ts = time.strftime('%Y-%m-%d %H:%M:%S')
x = f'''<?xml version="1.0"?>
<psproject xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" fmt="gp4" version="1000">
  <volume>
    <volume_type>pkg_ps4_app</volume_type>
    <volume_id>PS4VOLUME</volume_id>
    <volume_ts>{ts}</volume_ts>
    <package content_id="{cid}" passcode="00000000000000000000000000000000" storage_type="digital50" app_type="full" />
    <chunk_info chunk_count="1" scenario_count="1">
      <chunks>
        <chunk id="0" layer_no="0" label="Chunk #0" />
      </chunks>
      <scenarios default_id="0">
        <scenario id="0" type="sp" initial_chunk_count="1" label="Scenario #0">0</scenario>
      </scenarios>
    </chunk_info>
  </volume>
  <files img_no="0">
''' + ''.join(f'    <file targ_path="{f}" orig_path="{f}" />\n' for f in files) + '''  </files>
  <rootdir>
''' + emit(tree(), '    ') + '''  </rootdir>
</psproject>
'''
open(os.path.join(root, 'pkg.gp4'), 'w', encoding='utf-8').write(x)
print(len(files), 'files,', len(dirs), 'dirs')
