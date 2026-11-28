#!/usr/bin/env python3
"""Kirikiri XP3 index parser + YuzuSoft cxdec extraction-filter emulator.

Verified against the real game `open` (千恋＊万花 / Senren*Banka):
- index: standard ZLIB index behind a CONTINUE chain (byte32 points to real index)
- content: cxdec VM filter registered via Storages.setXP3ArchiveExtractionFilter

Usage:
  python xp3_cxdec.py <data.xp3> --list [pattern]
  python xp3_cxdec.py <data.xp3> --extract <name> [--out FILE]
  python xp3_cxdec.py <data.xp3> --probe <name>       # show hash/segments/raw head
"""
import sys, os, re, struct, zlib, json, argparse

MASK32 = 0xFFFFFFFF

# ---- ECB table (1024 u32) extracted from 千恋＊万花/xp3filter.tjs tempBlock ----
_ECB_JSON = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cxdec_ecb.json")
def load_ecb(path=_ECB_JSON):
    if os.path.exists(path):
        return json.load(open(path))
    return None
ECB = load_ecb()

# ---- cxdec VM: faithful port of xp3filter.tjs ----
class CXDec:
    OPS = dict(mov_val=0, load_arg=16, mov_reg=1, not_=2, neg=3, inc=4, dec=5,
               add_val=6, sub_val=7, xor_val=8, add_reg=9, sub_reg=10,
               push=11, pop=12, shr_reg=13, shl_reg=14, imul_reg=15,
               table_ECB=80, interlace=79)
    def __init__(self, ecb):
        self.ECB = ecb
        self.address_list = [None] * 128
        self.seed = 0

    def rand(self):
        seed = self.seed
        self.seed = (1103515245 * seed + 12345) & MASK32
        return (self.seed ^ ((seed << 16) & MASK32) ^ (seed >> 16)) & MASK32

    def execute(self, xcode, arg):
        reg = 0; reg2 = 0; stack = []
        for inst in xcode[1:]:
            op = inst[0]
            if op == 0:   reg = inst[1]
            elif op == 16: reg = arg
            elif op == 1:  reg2 = reg
            elif op == 2:  reg ^= MASK32
            elif op == 3:  reg = (-reg) & MASK32
            elif op == 4:  reg = (reg + 1) & MASK32
            elif op == 5:  reg = (reg - 1) & MASK32
            elif op == 6:  reg = (reg + inst[1]) & MASK32
            elif op == 7:  reg = (reg - inst[1]) & MASK32
            elif op == 8:  reg ^= inst[1]
            elif op == 9:  reg = (reg + reg2) & MASK32
            elif op == 10: reg = (reg - reg2) & MASK32
            elif op == 11: stack.append(reg2)
            elif op == 12: reg2 = stack.pop()
            elif op == 13: reg >>= (reg2 & 0xF)
            elif op == 14: reg = (reg << (reg2 & 0xF)) & MASK32
            elif op == 15: reg = (reg * reg2) & MASK32
            elif op == 80: reg = self.ECB[reg & 0x3FF]
            elif op == 79: reg = ((reg & 0xAAAAAAAA) >> 1) | ((reg & 0x55555555) << 1)
        return reg & MASK32

    def _push(self, xcode, n, inst):
        xcode[0] += n
        if xcode[0] > 128: return False
        xcode.append(inst)
        return True

    def first_stage(self, xcode):
        c = self.rand() % 3
        if c == 2:
            xcode[0] += 7
            if xcode[0] > 128: return False
            return self._push(xcode, 4, [0, self.ECB[self.rand() & 0x3FF]])
        elif c == 1:
            xcode[0] += 1
            if xcode[0] > 128: return False
            return self._push(xcode, 4, [0, self.rand()])
        else:
            return self._push(xcode, 2, [16])

    def stage0(self, xcode, stage):
        stage -= 1
        if stage == 0: return self.first_stage(xcode)
        if self.rand() & 1:
            if not self.stage1(xcode, stage): return False
        else:
            if not self.stage0(xcode, stage): return False
        c = self.rand() & 7
        if c == 5:   return self._push(xcode, 2, [2])
        elif c == 4: return self._push(xcode, 2, [3])
        elif c == 2: return self._push(xcode, 1, [4])
        elif c == 6: return self._push(xcode, 1, [5])
        elif c == 7: return self._push(xcode, 21, [79])
        elif c == 3:
            xcode[0] += 1
            if xcode[0] > 128: return False
            return self._push(xcode, 4, [8, self.rand()])
        elif c == 0:
            xcode[0] += 1
            if xcode[0] > 128: return False
            if self.rand() & 1: return self._push(xcode, 4, [6, self.rand()])
            else:               return self._push(xcode, 4, [7, self.rand()])
        elif c == 1:
            return self._push(xcode, 13, [80])
        return True

    def stage1(self, xcode, stage):
        stage -= 1
        if stage == 0: return self.first_stage(xcode)
        if not self._push(xcode, 1, [11]): return False
        if self.rand() & 1:
            if not self.stage1(xcode, stage): return False
        else:
            if not self.stage0(xcode, stage): return False
        if not self._push(xcode, 2, [1]): return False
        if self.rand() & 1:
            if not self.stage1(xcode, stage): return False
        else:
            if not self.stage0(xcode, stage): return False
        c = self.rand() % 6
        if c == 2:   ok = self._push(xcode, 2, [9])
        elif c == 5: ok = self._push(xcode, 2, [10])
        elif c == 0: ok = self._push(xcode, 2, [3]) and self._push(xcode, 2, [9])
        elif c == 3: ok = self._push(xcode, 3, [15])
        elif c == 1: ok = self._push(xcode, 9, [14])
        elif c == 4: ok = self._push(xcode, 9, [13])
        else: ok = True
        if not ok: return False
        return self._push(xcode, 1, [12])

    def build(self, seed):
        self.seed = seed
        for s in range(5, 0, -1):
            xcode = [9]
            if self.stage1(xcode, s) and xcode[0] + 6 <= 128:
                return xcode
        return None

    def execute_xcode(self, hash_):
        index = hash_ & 0x7F
        h = hash_ >> 7
        if not self.address_list[index]:
            self.address_list[index] = self.build(index)
        xc = self.address_list[index]
        return [self.execute(xc, h), self.execute(xc, h ^ MASK32)]

    def _decode_block(self, hash_, offset, buf, length):
        ret = self.execute_xcode(hash_)
        key_8 = (ret[0] >> 8) & 0xFF
        key_9 = (ret[0] >> 16) & 0xFF
        key_10 = ret[0] & 0xFF
        key1 = ret[1] >> 16
        key2 = ret[1] & 0xFFFF
        if key1 == key2: key2 += 1
        if not key_10: key_10 = 1
        if key2 >= offset and key2 < offset + length:
            buf[key2 - offset] ^= key_9
        if key1 >= offset and key1 < offset + length:
            buf[key1 - offset] ^= key_8
        for i in range(length):
            buf[i] ^= key_10

    def decode(self, hash_, offset, buf, length):
        boundary = (hash_ & 0x134) + 0x736
        if offset < boundary:
            dlen = min(length, boundary - offset)
            self._decode_block(hash_, offset, buf, dlen)
            offset += dlen
            sub = buf[dlen:]
            rest = length - dlen
            if rest:
                self._decode_block((hash_ >> 16) ^ hash_, offset, sub, rest)
        else:
            self._decode_block((hash_ >> 16) ^ hash_, offset, buf, length)


# ---- XP3 index parser (faithful to Kirikiroid2 XP3Archive.cpp) ----
def u64(b, p): return struct.unpack_from('<Q', b, p)[0]
def u32(b, p): return struct.unpack_from('<I', b, p)[0]
def u16(b, p): return struct.unpack_from('<H', b, p)[0]

def chunks(b, start, end):
    cur = start
    while cur + 12 <= end:
        tag = b[cur:cur+4]
        sz = u64(b, cur+4)
        if sz > end - cur - 12: break
        yield tag, cur+12, cur+12+sz
        cur += 12 + sz

def parse_index(path):
    data = open(path, 'rb').read()
    size = len(data)
    pos = 11
    entries = []
    for _ in range(16):
        idx_ofs = u64(data, pos)
        if idx_ofs > size: break
        flag = data[idx_ofs]
        method = flag & 0x07
        cont = bool(flag & 0x80)
        if method == 0:   # RAW
            isize = u64(data, idx_ofs+1)
            idx = data[idx_ofs+9:idx_ofs+9+isize]
            nxt = idx_ofs + 9 + isize
        elif method == 1: # ZLIB
            csize = u64(data, idx_ofs+1)
            rsize = u64(data, idx_ofs+9)
            idx = zlib.decompress(data[idx_ofs+17:idx_ofs+17+csize])
            nxt = idx_ofs + 17 + csize
        else:
            break
        for tag, cs, ce in chunks(idx, 0, len(idx)):
            if tag != b'File': continue
            name = ''; org = arc = 0; h = 0; segs = []
            for t2, s2, e2 in chunks(idx, cs, ce):
                if t2 == b'info':
                    org = u64(idx, s2+4); arc = u64(idx, s2+12)
                    nl = u16(idx, s2+20)
                    name = idx[s2+22:s2+22+nl*2].decode('utf-16-le', errors='replace')
                elif t2 == b'segm':
                    for i in range((e2-s2)//28):
                        b = s2 + i*28
                        fl = u32(idx, b); st = u64(idx, b+4)
                        so = u64(idx, b+12); sa = u64(idx, b+20)
                        segs.append((fl & 1, st, so, sa))
                elif t2 == b'adlr':
                    h = u32(idx, s2)
            entries.append(dict(name=name, org=org, arc=arc, hash=h, segs=segs,
                                base_offset=(0 if method == 0 else 0)))
        if not cont: break
        pos = nxt
    return data, entries

def read_entry(cx, data, ent, decrypt=False):
    """Read one entry, concatenating segments.

    NOTE (verified on 千恋＊万花 data.xp3): the main archive's segments are
    plain zlib; applying the cxdec filter CORRUPTS them. cxdec is registered
    by the game's filter script but evidently targets other archives / build.
    So by default we only zlib-decompress; --decrypt opts into the VM filter.
    """
    out = bytearray()
    for i, (compressed, start, orgsize, arcsize) in enumerate(ent['segs']):
        raw = bytearray(data[start:start+arcsize])
        if decrypt:
            off_in_storage = sum(s[2] for s in ent['segs'][:i])
            cx.decode(ent['hash'], off_in_storage, raw, len(raw))
        if compressed:
            try:
                raw = bytearray(zlib.decompress(bytes(raw)))
            except Exception:
                pass
        out.extend(raw[:orgsize])
    return bytes(out)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('xp3')
    ap.add_argument('--list', nargs='?', const='', help='list entries (optional name filter)')
    ap.add_argument('--extract', help='entry name to extract')
    ap.add_argument('--out', help='output path')
    ap.add_argument('--probe', help='probe one entry (hash/segments/raw vs decrypted head)')
    ap.add_argument('--decrypt', action='store_true', help='apply cxdec VM filter (NOT needed for data.xp3)')
    args = ap.parse_args()
    if ECB is None:
        print('ERROR: cxdec_ecb.json missing'); return 1
    data, ents = parse_index(args.xp3)
    print(f'entries: {len(ents)}')
    if args.list is not None:
        pat = args.list.lower()
        shown = 0
        for e in ents:
            if pat in e['name'].lower():
                print(f"  {e['org']:>12,} h={e['hash']:<10} segs={len(e['segs'])} {e['name']}")
                shown += 1
                if shown >= 200: print('  (truncated at 200)'); break
        print(f'matched: {shown}')
    cx = CXDec(ECB)
    if args.probe:
        for e in ents:
            if e['name'].lower() == args.probe.lower():
                print(f"name={e['name']} org={e['org']} arc={e['arc']} hash={e['hash']} segs={e['segs']}")
                s = e['segs'][0]
                raw = bytearray(data[s[1]:s[1]+s[3]])
                print('raw head     :', bytes(raw[:48]).hex(' '))
                dec = bytearray(raw)
                cx.decode(e['hash'], 0, dec, len(dec))
                print('decrypted head:', bytes(dec[:48]).hex(' '))
                print('decrypted ascii:', ''.join(chr(c) if 32<=c<127 else '.' for c in dec[:64]))
                if s[0]:
                    try:
                        out = zlib.decompress(bytes(dec))
                        print('zlib OK, out len', len(out))
                        print('zlib head:', out[:200].decode('utf-16-le', errors='replace'))
                    except Exception as ex:
                        print('zlib FAIL', ex)
                break
        else:
            print('not found')
    if args.extract:
        for e in ents:
            if e['name'].lower() == args.extract.lower():
                out = read_entry(cx, data, e, decrypt=args.decrypt)
                path = args.out or (e['name'].replace('\\', '_'))
                open(path, 'wb').write(out)
                print(f'extracted {len(out)} bytes -> {path}')
                print('head:', out[:48].hex(' '))
                break
        else:
            print('not found')
    return 0

if __name__ == '__main__':
    sys.exit(main())
