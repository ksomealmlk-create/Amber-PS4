#!/usr/bin/env python3
"""create-gp4 يصرّح بمجلدات ثابتة فقط؛ نضيف كل مجلد يحتويه ملف حتى لا يفشل PkgTool أو المثبّت."""
import sys, xml.etree.ElementTree as ET
p = sys.argv[1]
tree = ET.parse(p); root = tree.getroot()
files = [f.get('targ_path') for f in root.iter('file')]
rd = root.find('rootdir')
if rd is None: rd = ET.SubElement(root, 'rootdir')
def child(parent, name):
    for d in parent.findall('dir'):
        if d.get('targ_name') == name: return d
    return ET.SubElement(parent, 'dir', {'targ_name': name})
n = 0
for f in files:
    cur = rd
    for part in f.split('/')[:-1]: cur = child(cur, part)
print(len(files), 'files in gp4;', sum(1 for _ in rd.iter('dir')), 'dirs declared')
tree.write(p, encoding='utf-8', xml_declaration=True)
