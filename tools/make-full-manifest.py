#!/usr/bin/env python3
"""Make system12-full.manifest: system12-flash.manifest plus every other file of Apple's iOS 12 root file system.

usage: make-full-manifest.py ROOTFS-MOUNT system12/system12-flash.manifest OUT.manifest

The flash manifest was a trimmed list (34,686 files): web pages showed boxes instead of letters and Safari
crashed, for missing framework resources. This adds what the mount has and the list does not (152,643
entries), with Apple's owner, group, mode and link target, except:
  - etc, tmp, var, private, dev, sbin: the port's own (sbin/launchd.ios, /private/var is the data volume);
  - System/Library/LaunchDaemons (the ramdisk's set is used), AppPlaceholders, usr/sbin/fairplayd,
    System/Library/Caches/com.apple.dyld (the cache is in System/Cryptexes/OS already);
  - apps that are not in the flash manifest (private/var/staged_system_apps/X.app goes to Applications/X.app
    for those that are).
build-system-image.py copies the files of the result from the same mount.
"""
import os
import stat
import sys


def skip(p):
    top = p.split('/')[0]
    if top in ('.Trashes', '.file', '.fseventsd', 'etc', 'tmp', 'var', 'sbin', 'private', 'dev'):
        return True
    return p.startswith(('System/Library/LaunchDaemons', 'System/Library/AppPlaceholders', 'usr/sbin/fairplayd',
                         'System/Library/Caches/com.apple.dyld'))


def main():
    mp, src, out = sys.argv[1:4]
    lines = [l.rstrip('\n') for l in open(src)]
    have = {l.split('\t')[3] for l in lines}
    apps = {p.split('/')[1] for p in have if p.startswith('Applications/') and p.count('/') == 1}
    add = []

    def entry(rel, dst):
        st = os.lstat(os.path.join(mp, rel))
        f = ['%o' % st.st_mode, str(st.st_uid), str(st.st_gid), dst]
        if stat.S_ISLNK(st.st_mode):
            f.append(os.readlink(os.path.join(mp, rel)))
        return '\t'.join(f)

    for root, dirs, files in os.walk(mp):
        dirs.sort()
        for name in sorted(dirs + files):
            full = os.path.join(root, name)
            rel = os.path.relpath(full, mp)
            if os.path.isdir(full) and not os.path.islink(full) and name not in dirs:
                continue
            dst = rel
            if rel.startswith('private/var/staged_system_apps/'):
                if rel.split('/')[3] not in apps:
                    continue
                dst = 'Applications/' + rel[len('private/var/staged_system_apps/'):]
                if dst.count('/') == 1:
                    continue
            elif skip(rel):
                continue
            elif rel.startswith('Applications/') and rel.split('/')[1] not in apps:
                continue
            if dst in have:
                continue
            have.add(dst)
            add.append(entry(rel, dst))
    open(out, 'w').write('\n'.join(lines + add) + '\n')
    print('added %d entries; total %d' % (len(add), len(lines) + len(add)))


if __name__ == '__main__':
    main()
