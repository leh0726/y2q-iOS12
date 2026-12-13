#!/usr/bin/env python3
"""Build the iOS 12 system image (darwin's first part) from Apple's own iOS 12.4.1 root file system.

usage: [MANIFEST=system12/system12-flash.manifest] build-system-image.py ROOTFS-MOUNT WORKDIR [OUT.apfs]

ROOTFS-MOUNT  iPhone X (iPhone10,3/10,6) 16G102 rootfs.dmg, mounted read-only:
                python3 ios12-tools/fetch12.py   (only that member of the IPSW, from Apple's CDN)
                hdiutil attach -nobrowse -readonly rootfs.dmg
WORKDIR       gets system12-tree/ (about 4.5 GB of copied files)
OUT.apfs      default WORKDIR/system12-full.apfs (expected sha256 c3f81427..., 935083 blocks)
MANIFEST      default system12/system12-full.manifest (197,446 entries: all of Apple's root file system the
              port uses; tools/make-full-manifest.py). The older, trimmed system12-flash.manifest
              (-> system12-flash.apfs, sha256 c4b56e39..., 548176 blocks) left out framework resources:
              web pages drew boxes instead of letters.

The manifest lists every file, directory and link with owner, group and mode. Every
regular file in it is one of Apple's, taken from the mount unchanged:
  - at the same path;
  - Applications/X.app/... from private/var/staged_system_apps/X.app/... (apps iOS installs at its first
    start; here they are ordinary system apps);
  - sbin/launchd.ios = sbin/launchd; System/Cryptexes/OS/<path> = <path> (the dyld shared cache);
except system12/extra/ (the port's demo app RedwoodTriangle.app).
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MANIFEST = os.environ.get('MANIFEST') or os.path.join(REPO, 'system12', 'system12-full.manifest')
EXTRA = os.path.join(REPO, 'system12', 'extra')


def source(mp, p):
    for cand in (os.path.join(EXTRA, p), os.path.join(mp, p)):
        if os.path.lexists(cand):
            return cand
    if p.startswith('Applications/'):
        c = os.path.join(mp, 'private/var/staged_system_apps', p[len('Applications/'):])
        if os.path.exists(c):
            return c
    if p == 'sbin/launchd.ios':
        return os.path.join(mp, 'sbin/launchd')
    if p.startswith('System/Cryptexes/OS/'):
        return os.path.join(mp, p[len('System/Cryptexes/OS/'):])
    sys.exit('build-system-image: no source for %s' % p)


def main():
    mp, work = sys.argv[1:3]
    out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(work, os.path.basename(MANIFEST).replace('.manifest', '.apfs'))
    tree = os.path.join(work, 'system12-tree')
    n = 0
    for line in open(MANIFEST):
        f = line.rstrip('\n').split('\t')
        mode, p = int(f[0], 8), f[3]
        dst = os.path.join(tree, p)
        kind = mode & 0o170000
        if kind == 0o040000:
            os.makedirs(dst, exist_ok=True)
        elif kind == 0o120000:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.lexists(dst):
                os.symlink(f[4], dst)
        elif kind == 0o100000:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.exists(dst):
                shutil.copyfile(source(mp, p), dst)
                n += 1
    print('%d files copied into %s' % (n, tree))
    subprocess.check_call([sys.executable, os.path.join(HERE, 'apfs', 'mkapfs.py'), '-z', '-o', out,
                           'System=%s,manifest=%s' % (tree, MANIFEST)])
    print('%s: done; compare: shasum -a 256 %s' % (out, out))


if __name__ == '__main__':
    main()
