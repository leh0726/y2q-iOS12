#!/usr/bin/env python3
"""Copy languages back into the unpacked system tree (system12-tree + its manifest).

usage: add-localizations.py ROOTFS-MOUNT TREE MANIFEST [LANG.lproj ...]   (default: ko.lproj ko_KR.lproj ko-KR.lproj)

The system image was first cut down to English (select-system.py, to fit in RAM). From the flash there is
room for everything: this copies the named .lproj folders of every bundle that is in the tree from the
mounted iOS 12.4.1 root (hdiutil attach -readonly rootfs.dmg) and appends their manifest lines, owner and
group taken from the bundle folder. Then rebuild the image with mkapfs.py.
"""
import os
import shutil
import stat
import sys


def main():
    mp, tree, man = sys.argv[1:4]
    langs = tuple(sys.argv[4:]) or ('ko.lproj', 'ko_KR.lproj', 'ko-KR.lproj')
    lines = open(man).read().splitlines()
    own = {}
    for l in lines:
        f = l.split('\t')
        own[f[3]] = (f[1], f[2])
    add, nbytes = [], 0
    for root, dirs, _ in os.walk(mp):
        rel = os.path.relpath(root, mp)
        for d in [d for d in dirs if d in langs]:
            dirs.remove(d)
            if rel not in own:
                continue                      # a bundle the image does not have
            u, g = own[rel]
            for r2, ds2, fs2 in os.walk(os.path.join(root, d)):
                for p in [r2] + [os.path.join(r2, x) for x in ds2 + fs2]:
                    rp = os.path.relpath(p, mp)
                    if rp in own:
                        continue
                    st, dst = os.lstat(p), os.path.join(tree, rp)
                    if stat.S_ISDIR(st.st_mode):
                        os.makedirs(dst, exist_ok=True)
                        add.append('%o\t%s\t%s\t%s' % (st.st_mode, u, g, rp))
                    elif stat.S_ISLNK(st.st_mode):
                        t = os.readlink(p)
                        if not os.path.lexists(dst):
                            os.symlink(t, dst)
                        add.append('%o\t%s\t%s\t%s\t%s' % (st.st_mode, u, g, rp, t))
                    else:
                        shutil.copyfile(p, dst)
                        nbytes += st.st_size
                        add.append('%o\t%s\t%s\t%s' % (st.st_mode, u, g, rp))
                    own[rp] = (u, g)
    open(man, 'w').write('\n'.join(lines + add) + '\n')
    print('added %d entries, %.1f MB' % (len(add), nbytes / 2**20))


if __name__ == '__main__':
    main()
