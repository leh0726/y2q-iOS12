#!/usr/bin/env python3
"""apfs.py for the iOS 12 root volume: its directory records use the plain key (a 16-bit name length,
then the name) rather than the hashed one apfs.py assumes, because the volume is not
normalization-insensitive (incompat 0x0). Everything else is apfs.py as it is.

usage: ios12cat.py ls|cat|stat|tree IMAGE PATH
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                '..', 'ref', 'G986N-iOS', 'tools', 'apfs'))
import apfs  # noqa: E402

_hashed = apfs.Volume.dir_entries


def dir_entries(self, obj_id):
    if self.incompat & (apfs.INCOMPAT_NORMALIZATION_INSENSITIVE | apfs.INCOMPAT_CASE_INSENSITIVE):
        return _hashed(self, obj_id)
    out = []
    for k, v in self.records(obj_id, apfs.TYPE_DIR_REC):
        name_len = struct.unpack_from("<H", k, 8)[0]
        name = k[10:10 + name_len].split(b"\0", 1)[0]
        file_id, _date, flags = struct.unpack_from("<QQH", v, 0)
        out.append((name.decode("utf-8", "surrogateescape"), file_id, flags & apfs.DREC_TYPE_MASK))
    return out


apfs.Volume.dir_entries = dir_entries

if __name__ == '__main__':
    sys.exit(apfs.main(sys.argv))
