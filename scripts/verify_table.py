#!/usr/bin/env python3
"""Verify the MBR or GPT that f3fix wrote on a raw disk.

usage: verify_table.py mbr|gpt DEV BLOCK_SIZE TOTAL_512B_SECTORS
                       FIRST_512B_SEC LAST_512B_SEC BOOT(0|1) fat32|exfat
"""
import os
import struct
import sys
import zlib

mode, dev, bs, total512, s512, e512, boot, fs = sys.argv[1:9]
bs, total512, s512, e512, boot = (int(x) for x in
                                  (bs, total512, s512, e512, boot))
r = bs // 512
total = total512 // r
start = s512 // r
end = e512 // r

fd = os.open(dev, os.O_RDONLY)
errs = []


def rd(lba, n=1):
    return os.pread(fd, n * bs, lba * bs)


def chk(cond, msg):
    if not cond:
        errs.append(msg)


mbr = rd(0)
chk(mbr[510:512] == b'\x55\xaa', 'bad MBR signature')

if mode == 'mbr':
    e = mbr[446:462]
    chk(e[4] == (0x07 if fs == 'exfat' else 0x0C),
        'partition type 0x%02x' % e[4])
    chk(e[0] == (0x80 if boot else 0x00), 'boot flag 0x%02x' % e[0])
    s, n = struct.unpack('<II', e[8:16])
    chk(s == start, 'start %d, expected %d' % (s, start))
    chk(n == end - start + 1, 'size %d, expected %d' % (n, end - start + 1))
    chk(mbr[462:510] == bytes(48), 'other partition entries are not empty')
else:
    chk(mbr[450] == 0xEE, 'protective MBR type 0x%02x' % mbr[450])
    ent_blocks = (128 * 128 + bs - 1) // bs
    first_usable = 2 + ent_blocks
    last_usable = total - 2 - ent_blocks

    def header(lba, name):
        h = rd(lba)[:92]
        chk(h[0:8] == b'EFI PART', name + ': bad signature')
        crc = struct.unpack('<I', h[16:20])[0]
        calc = zlib.crc32(h[:16] + bytes(4) + h[20:92]) & 0xffffffff
        chk(calc == crc, name + ': header CRC mismatch')
        return h

    ph = header(1, 'primary')
    bh = header(total - 1, 'backup')
    p_my, p_alt, p_fu, p_lu = struct.unpack('<QQQQ', ph[24:56])
    b_my, b_alt, b_fu, b_lu = struct.unpack('<QQQQ', bh[24:56])
    p_ent = struct.unpack('<Q', ph[72:80])[0]
    b_ent = struct.unpack('<Q', bh[72:80])[0]
    p_n, p_sz, p_ecrc = struct.unpack('<III', ph[80:92])
    b_n, b_sz, b_ecrc = struct.unpack('<III', bh[80:92])

    chk((p_my, p_alt) == (1, total - 1), 'primary LBAs')
    chk((b_my, b_alt) == (total - 1, 1), 'backup LBAs')
    chk(p_fu == first_usable and b_fu == first_usable, 'first usable LBA')
    chk(p_lu == last_usable and b_lu == last_usable, 'last usable LBA')
    chk(p_ent == 2, 'primary entries LBA')
    chk(b_ent == total - 1 - ent_blocks, 'backup entries LBA')
    chk((p_n, p_sz) == (128, 128) and (b_n, b_sz) == (128, 128),
        'entry count or size')
    chk(ph[56:72] == bh[56:72], 'disk GUID differs between headers')

    pe = rd(2, ent_blocks)[:16384]
    be = rd(total - 1 - ent_blocks, ent_blocks)[:16384]
    chk(zlib.crc32(pe) & 0xffffffff == p_ecrc, 'primary entries CRC')
    chk(zlib.crc32(be) & 0xffffffff == b_ecrc, 'backup entries CRC')
    chk(pe == be, 'primary and backup entries differ')

    chk(pe[0:16] == bytes.fromhex('a2a0d0ebe5b9334487c068b6b72699c7'),
        'partition type GUID is not Basic Data')
    s, e = struct.unpack('<QQ', pe[32:48])
    attr = struct.unpack('<Q', pe[48:56])[0]
    chk(s == start, 'start %d, expected %d' % (s, start))
    chk(e == end, 'end %d, expected %d' % (e, end))
    chk(attr == (4 if boot else 0), 'attributes 0x%x' % attr)
    chk(pe[128:] == bytes(len(pe) - 128), 'other entries are not empty')

if errs:
    for m in errs:
        print('ERR: ' + m)
    sys.exit(1)
print('OK %s table: blocks %d..%d of %d (block size %d)' %
      (mode, start, end, total, bs))
