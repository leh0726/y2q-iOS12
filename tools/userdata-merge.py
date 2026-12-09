#!/usr/bin/env python3
"""Give the port's own partition (darwin) back to Android's userdata: the reverse of userdata-carve.py.

usage: userdata-merge.py DIR [NAME]
  DIR   what was saved from the phone (TWRP's root shell), read only:
          gpt-head.bin   the first 8 blocks of LUN 0 (dd if=/dev/block/sda bs=4096 count=8)
          gpt-tail.bin   its last 8 blocks (... skip=BLOCKS-8 count=8)
  NAME  the partition to remove (default darwin)

The new table: the NAME entry emptied (all zeros) and userdata ending where NAME ended (the last usable
block of the unit). Nothing else changes -- no other entry, no GUID, no name, no attribute. Both copies
(primary at the start of LUN 0, backup at its end) are made with their CRC-32s, read back here and checked.
It refuses unless the table checks out, NAME is the last partition reaching the end of the unit, and
nothing but the gap userdata-carve.py left lies between userdata and NAME.

userdata's f2fs is not touched here: Android's fs_mgr runs resize.f2fs on userdata at every boot and
grows the filesystem to its partition (userdata-carve.py's notes: "seen on this phone").
"""
import struct
import sys
import zlib

BS = 4096


def crc(b):
    return zlib.crc32(b) & 0xffffffff


def header_of(block):
    if block[:8] != b'EFI PART':
        sys.exit('userdata-merge.py: no GPT header where one should be')
    size = struct.unpack_from('<I', block, 12)[0]
    h = bytearray(block[:size])
    want = struct.unpack_from('<I', h, 16)[0]
    struct.pack_into('<I', h, 16, 0)
    return {
        'size': size, 'crc_right': crc(bytes(h)) == want,
        'my': struct.unpack_from('<Q', block, 24)[0], 'alternate': struct.unpack_from('<Q', block, 32)[0],
        'first_usable': struct.unpack_from('<Q', block, 40)[0], 'last_usable': struct.unpack_from('<Q', block, 48)[0],
        'entries_lba': struct.unpack_from('<Q', block, 72)[0], 'count': struct.unpack_from('<I', block, 80)[0],
        'entry_size': struct.unpack_from('<I', block, 84)[0], 'entries_crc': struct.unpack_from('<I', block, 88)[0],
    }


def seal(block, entries):
    b = bytearray(block)
    h = header_of(b)
    struct.pack_into('<I', b, 88, crc(entries))
    struct.pack_into('<I', b, 16, 0)
    struct.pack_into('<I', b, 16, crc(bytes(b[:h['size']])))
    return bytes(b)


def entries_of(blob, h, base):
    at = (h['entries_lba'] - base) * BS
    raw = blob[at:at + h['count'] * h['entry_size']]
    if len(raw) != h['count'] * h['entry_size']:
        sys.exit('userdata-merge.py: the partition table is not within the saved blocks')
    parsed = []
    for i in range(h['count']):
        e = raw[i * h['entry_size']:(i + 1) * h['entry_size']]
        parsed.append({
            'type': e[:16], 'guid': e[16:32],
            'first': struct.unpack_from('<Q', e, 32)[0], 'last': struct.unpack_from('<Q', e, 40)[0],
            'attrs': struct.unpack_from('<Q', e, 48)[0],
            'name': e[56:128].decode('utf-16le').split('\0', 1)[0],
        })
    return raw, parsed, at


def check(name, head, tail, disk):
    ph = header_of(head[BS:2 * BS])
    bh = header_of(tail[7 * BS:8 * BS])
    praw, pe, _ = entries_of(head, ph, 0)
    braw, be, _ = entries_of(tail, bh, disk - 8)
    ok = (ph['crc_right'] and bh['crc_right'] and crc(praw) == ph['entries_crc'] and crc(braw) == bh['entries_crc']
          and ph['my'] == 1 and ph['alternate'] == disk - 1 and bh['my'] == disk - 1 and bh['alternate'] == 1
          and praw == braw and ph['last_usable'] == bh['last_usable'] and ph['first_usable'] == bh['first_usable'])
    print(f'{name}: primary header crc {"right" if ph["crc_right"] else "WRONG"}, table crc '
          f'{"right" if crc(praw) == ph["entries_crc"] else "WRONG"}; backup header crc '
          f'{"right" if bh["crc_right"] else "WRONG"}, table crc {"right" if crc(braw) == bh["entries_crc"] else "WRONG"}; '
          f'the two tables {"the same" if praw == braw else "DIFFER"} -> {"good" if ok else "BAD"}')
    return ok, ph, bh, pe


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    d = sys.argv[1]
    name = sys.argv[2] if len(sys.argv) > 2 else 'darwin'
    head = open(f'{d}/gpt-head.bin', 'rb').read()
    tail = open(f'{d}/gpt-tail.bin', 'rb').read()
    if len(head) != 8 * BS or len(tail) != 8 * BS:
        sys.exit('userdata-merge.py: gpt-head.bin and gpt-tail.bin are to be 8 blocks each')
    disk = header_of(tail[7 * BS:8 * BS])['my'] + 1
    ok, ph, bh, entries = check('the table now', head, tail, disk)
    if not ok:
        sys.exit('userdata-merge.py: the table on the phone does not check out; nothing made')

    used = [i for i, e in enumerate(entries) if any(e['type'])]
    ud = [i for i in used if entries[i]['name'] == 'userdata']
    dw = [i for i in used if entries[i]['name'] == name]
    if len(ud) != 1 or len(dw) != 1:
        sys.exit(f'userdata-merge.py: not exactly one userdata and one {name}')
    u, w = ud[0], dw[0]
    U, W = entries[u], entries[w]
    if W['last'] != ph['last_usable'] or any(entries[i]['last'] > W['last'] for i in used):
        sys.exit(f'userdata-merge.py: {name} is not the last partition, reaching to the end of the unit')
    if not (U['last'] < W['first']) or W['first'] - U['last'] - 1 > 512:
        sys.exit(f'userdata-merge.py: {name} does not follow userdata closely (a gap of more than 2 MB)')
    between = [i for i in used if i not in (u, w) and entries[i]['last'] >= U['last'] and entries[i]['first'] <= W['last']]
    if between:
        sys.exit(f'userdata-merge.py: other partitions lie between userdata and {name}: {between}')
    print(f'userdata: entry {u}, lba {U["first"]}..{U["last"]} ({(U["last"] - U["first"] + 1) * BS / 2**30:.2f} GiB)')
    print(f'{name}: entry {w}, lba {W["first"]}..{W["last"]} ({(W["last"] - W["first"] + 1) * BS / 2**30:.2f} GiB)')
    print(f'new userdata: lba {U["first"]}..{W["last"]} ({(W["last"] - U["first"] + 1) * BS / 2**30:.2f} GiB); '
          f'{name} removed')

    praw, _, pat = entries_of(head, ph, 0)
    es = ph['entry_size']
    table = bytearray(praw)
    struct.pack_into('<Q', table, u * es + 40, W['last'])
    table[w * es:(w + 1) * es] = bytes(es)
    table = bytes(table)

    new_head = bytearray(head)
    new_head[pat:pat + len(table)] = table
    new_head[BS:2 * BS] = seal(head[BS:2 * BS], table)
    _, _, bat = entries_of(tail, bh, disk - 8)
    new_tail = bytearray(tail)
    new_tail[bat:bat + len(table)] = table
    new_tail[7 * BS:8 * BS] = seal(tail[7 * BS:8 * BS], table)
    new_head, new_tail = bytes(new_head), bytes(new_tail)

    ok, _, _, new_entries = check('the new table', new_head, new_tail, disk)
    changed = [i for i in range(len(entries)) if entries[i] != new_entries[i]]
    changed_head = [i for i in range(8) if head[i * BS:(i + 1) * BS] != new_head[i * BS:(i + 1) * BS]]
    changed_tail = [i for i in range(8) if tail[i * BS:(i + 1) * BS] != new_tail[i * BS:(i + 1) * BS]]
    print(f'entries that differ: {changed}; head blocks {changed_head}; tail blocks {changed_tail} '
          f'(lba {[disk - 8 + i for i in changed_tail]})')
    if (not ok or changed != sorted({u, w}) or new_entries[u]['last'] != W['last'] or any(new_entries[w]['type'])
            or new_entries[u]['guid'] != U['guid'] or new_entries[u]['first'] != U['first']):
        sys.exit('userdata-merge.py: the new table is not what it should be; nothing made')
    open(f'{d}/gpt-head.new', 'wb').write(new_head)
    open(f'{d}/gpt-tail.new', 'wb').write(new_tail)
    tl, tn = ph['entries_lba'], (ph['count'] * ph['entry_size'] + BS - 1) // BS
    print(f'\nmade {d}/gpt-head.new and {d}/gpt-tail.new')
    print('on the phone (TWRP root shell), each copy its table first and then its header:')
    print(f'  dd if=gpt-head.new of=/dev/block/sda bs={BS} skip={tl} seek={tl} count={tn} conv=notrunc,fsync')
    print(f'  dd if=gpt-head.new of=/dev/block/sda bs={BS} skip=1 seek=1 count=1 conv=notrunc,fsync')
    print(f'  dd if=gpt-tail.new of=/dev/block/sda bs={BS} skip={changed_tail[0]} seek={disk - 8 + changed_tail[0]} '
          f'count={changed_tail[-1] - changed_tail[0] + 1} conv=notrunc,fsync')
    return 0


if __name__ == '__main__':
    sys.exit(main())
