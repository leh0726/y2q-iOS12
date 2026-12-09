#!/usr/bin/env python3
"""Unpack an APFS image (read with ref/G986N-iOS/tools/apfs/apfs.py) into a directory, and write a
mkapfs.py manifest (mode, uid, gid, path[, link target]; tab-separated) so the owners survive a rebuild.

usage: unpack_apfs.py IMAGE OUTDIR MANIFEST
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                '..', 'ref', 'G986N-iOS', 'tools', 'apfs'))
import apfs  # noqa: E402

image, out, manifest = sys.argv[1:4]
c = apfs.Container(image)
v = apfs.pick_volume(c, None)
os.makedirs(out, exist_ok=False)
lines = []
n = 0
for path, _name, fid, dt in apfs.walk(v, apfs.ROOT_DIR_INO_NUM):
    ino = v.inode(fid)
    dest = out + path
    rel = path.lstrip('/')
    if ino.is_dir:
        os.makedirs(dest, exist_ok=True)
        os.chmod(dest, ino.mode & 0o7777 | 0o700)
        lines.append('%o\t%d\t%d\t%s' % (ino.mode, ino.owner, ino.group, rel))
    elif ino.is_link:
        target = ino.symlink_target_bytes()
        os.symlink(target, dest)
        lines.append('%o\t%d\t%d\t%s\t%s' % (ino.mode, ino.owner, ino.group, rel, target.decode()))
    elif ino.is_reg:
        with open(dest, 'wb') as f:
            f.write(ino.contents())
        os.chmod(dest, ino.mode & 0o7777)
        lines.append('%o\t%d\t%d\t%s' % (ino.mode, ino.owner, ino.group, rel))
    else:
        sys.exit('%s: neither file, directory nor link (mode %o)' % (path, ino.mode))
    n += 1
with open(manifest, 'w') as f:
    f.write('\n'.join(lines) + '\n')
print('%d entries -> %s' % (n, out))
