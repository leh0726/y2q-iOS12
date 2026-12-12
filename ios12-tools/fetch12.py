#!/usr/bin/env python3
"""Fetch one member of the iOS 12.4.1 iPhone X firmware archive without downloading the rest.

usage: fetch12.py                  the root file system: 048-77461-095.dmg -> ./rootfs.dmg (3.4 GB)
       fetch12.py MEMBER OUTPUT    any other member
       fetch12.py -l               list the members

The IPSW is a ZIP64 archive on Apple's CDN; its directory is read with HTTP range requests and
the member is streamed (and inflated, if it is compressed) straight to OUTPUT. A download that
breaks off is taken up again: a member stored without compression (the big disk images are)
continues where it stopped, also when OUTPUT is the partial file of an earlier run; a compressed
one starts over.
"""
import http.client
import os
import struct
import sys
import time
import urllib.request
import zlib

ATTEMPTS = 20

URL = ('https://updates.cdn-apple.com/2019SummerFCS/fullrestores/061-04890/A446E2D6-C4E7-11E9-B6D3-FE600AD8B7A1/'
       'iPhone10,3,iPhone10,6_12.4.1_16G102_Restore.ipsw')
SIZE = 3630252875


def fetch(start, end):
    request = urllib.request.Request(URL, headers={'Range': f'bytes={start}-{end}'})
    return urllib.request.urlopen(request, timeout=120)


def directory():
    tail = fetch(SIZE - 65536, SIZE - 1).read()
    at = tail.rfind(b'PK\x06\x06')
    if at >= 0:
        cd_size, cd_offset = struct.unpack('<QQ', tail[at + 40:at + 56])
    else:  # not ZIP64 (under 4 GB): the plain end-of-directory record
        at = tail.rfind(b'PK\x05\x06')
        cd_size, cd_offset = struct.unpack('<II', tail[at + 12:at + 20])
    cd = fetch(cd_offset, cd_offset + cd_size - 1).read()
    p = 0
    while cd[p:p + 4] == b'PK\x01\x02':
        method, = struct.unpack('<H', cd[p + 10:p + 12])
        csize, usize, nl, el, cl = struct.unpack('<IIHHH', cd[p + 20:p + 34])
        offset, = struct.unpack('<I', cd[p + 42:p + 46])
        name = cd[p + 46:p + 46 + nl].decode()
        extra = cd[p + 46 + nl:p + 46 + nl + el]
        q = 0
        while q + 4 <= len(extra):
            tag, length = struct.unpack('<HH', extra[q:q + 4])
            if tag == 1:
                values = list(struct.unpack('<' + 'Q' * (length // 8), extra[q + 4:q + 4 + length // 8 * 8]))
                if usize == 0xFFFFFFFF:
                    usize = values.pop(0)
                if csize == 0xFFFFFFFF:
                    csize = values.pop(0)
                if offset == 0xFFFFFFFF:
                    offset = values.pop(0)
            q += 4 + length
        yield name, method, csize, usize, offset
        p += 46 + nl + el + cl


def download(data, method, csize, output):
    """One attempt at the member whose bytes start at DATA in the archive; returns the size of OUTPUT."""
    if method == 0:
        have = os.path.getsize(output) if os.path.exists(output) else 0
        if have > csize:
            have = 0
        if have < csize:
            with fetch(data + have, data + csize - 1) as stream, open(output, 'ab' if have else 'wb') as out:
                done = have
                while chunk := stream.read(1 << 20):
                    out.write(chunk)
                    done += len(chunk)
                    if done % (64 << 20) < len(chunk) or done == csize:
                        print(f'\r{output}: {done >> 20} of {csize >> 20} MB', end='', file=sys.stderr, flush=True)
                print(file=sys.stderr)
        return os.path.getsize(output)
    inflater = zlib.decompressobj(-15)
    written = 0
    with fetch(data, data + csize - 1) as stream, open(output, 'wb') as out:
        while chunk := stream.read(1 << 20):
            chunk = inflater.decompress(chunk)
            out.write(chunk)
            written += len(chunk)
        tail = inflater.flush()
        out.write(tail)
    return written + len(tail)


ROOTFS = '048-77461-095.dmg'


def main():
    if len(sys.argv) == 1:
        sys.argv[1:] = [ROOTFS, 'rootfs.dmg']
    elif len(sys.argv) != 3 and sys.argv[1:] != ['-l']:
        sys.exit(__doc__.strip())
    if sys.argv[1] == '-l':
        for e in directory(): print(e[3], e[0])
        return
    member, output = sys.argv[1], sys.argv[2]
    for name, method, csize, usize, offset in directory():
        if name != member:
            continue
        if method not in (0, 8):
            sys.exit(f'{member}: compression method {method} is not supported')
        header = fetch(offset, offset + 29).read()
        nl, el = struct.unpack('<HH', header[26:30])
        data = offset + 30 + nl + el
        written = -1
        for attempt in range(1, ATTEMPTS + 1):
            try:
                written = download(data, method, csize, output)
            except (OSError, http.client.HTTPException, zlib.error) as error:
                print(f'{member}: {error}', file=sys.stderr)
            if written == usize:
                break
            print(f'{member}: the download broke off, trying again ({attempt} of {ATTEMPTS})', file=sys.stderr)
            time.sleep(5)
        print(f'{member}: {written} bytes (expected {usize})')
        sys.exit(0 if written == usize else 1)
    sys.exit(f'{member}: not in the archive')


if __name__ == '__main__':
    main()
