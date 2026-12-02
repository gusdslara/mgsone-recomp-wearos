"""Synthetic MODE2 disc with an MGS-shaped STAGE.DIR, for pipeline parity tests.

Every byte is made up here: actor tables, returns and callback references
are placed where the USA layout expects them, the rest is zero (MIPS NOP).
No retail data is read or reproduced.
"""
from pathlib import Path
import struct

BASE = 0x800C5968
JR_RA_NOP = struct.pack('<II', 0x03E00008, 0)
# (name, code_end) of the boot stages prepare_native.py verifies by digest.
BOOT = (('d00a', 0x800e3a8c), ('s00a', 0x800e3688), ('s01a', 0x800e74b4),
        ('title', 0x800d60fc), ('opening', 0x800cff24))
CALLBACKS = {
    'title': [0x800d5f30], 'opening': [0x800c7f6c],
    'd00a': [0x800c850c, 0x800c8bb4, 0x800c9abc, 0x800d29ac, 0x800d4210,
             0x800d634c, 0x800db2c0, 0x800db7c8, 0x800dd940, 0x800e38e4],
    's01a': [0x800c7574, 0x800cb6c0, 0x800cbd68, 0x800ccc70, 0x800d5b60,
             0x800d73c4, 0x800de990, 0x800dec84, 0x800e0804, 0x800e5b08,
             0x800e63bc, 0x800e6f0c, 0x800e7110],
    's00a': [0x800c6120, 0x800c896c, 0x800c9014, 0x800c9f1c, 0x800d2e0c,
             0x800d4670, 0x800d6328, 0x800d661c, 0x800daf60, 0x800db464,
             0x800ddc40, 0x800e22dc, 0x800e2db8, 0x800e3060, 0x800e3264],
}


def overlay(code_end, seed, callbacks=(), shared_prefix=None):
    """Actor table, returns before each callback, LUI/ADDIU and pointer refs."""
    code_size = code_end - BASE
    data = bytearray(code_size + 96)
    constructor = BASE + 0x200 + seed * 0x10
    table = struct.pack('<IIII', 0x1000 + seed, constructor, 0x2000 + seed, constructor + 0x40)
    data[:len(table)] = shared_prefix or table
    data[len(table):len(table) + 8] = bytes(8)
    for address in (*callbacks, constructor, constructor + 0x40):
        offset = address - BASE
        data[offset - 8:offset] = JR_RA_NOP
    # A callback only reachable through LUI/ADDIU constant propagation.
    target = BASE + 0x400 + seed * 0x20
    data[target - BASE - 8:target - BASE] = JR_RA_NOP
    hi, lo = (target + 0x8000) >> 16, target & 0xFFFF
    struct.pack_into('<II', data, 0x300, 0x3C040000 | hi, 0x24840000 | lo)
    # And one stored in a pointer table after the code.
    pointer = BASE + 0x500 + seed * 0x20
    data[pointer - BASE - 8:pointer - BASE] = JR_RA_NOP
    struct.pack_into('<I', data, code_size + 16, pointer)
    # Distinct code per stage so identities can separate them.
    struct.pack_into('<I', data, 0x340 + (seed % 8) * 4, 0x24020000 | seed)
    data[code_size - 8:code_size] = JR_RA_NOP
    return bytes(data)


def stage(members):
    """Stage config (version 1) plus members; includes a cached group."""
    header = bytearray(2048)
    header[0] = 1
    body = bytearray()
    tags = []
    for identity, ext, payload in members:
        tags.append(struct.pack('<HBBI', identity, ord('n'), ord(ext), len(payload)))
        body += payload + bytes(-len(payload) % 2048)
    cached = b'cached-resource!'
    tags += [struct.pack('<HBBI', 0x77, ord('c'), ord('k'), 0),
             struct.pack('<HBBI', 0x78, ord('c'), ord('o'), len(cached)),
             struct.pack('<HBBI', 0, ord('c'), 255, len(cached) + 8)]
    body += cached + bytes(8) + bytes(-(len(cached) + 8) % 2048)
    for i, tag in enumerate(tags):
        header[4 + i * 8:12 + i * 8] = tag
    struct.pack_into('<H', header, 2, (2048 + len(body)) // 2048)
    return bytes(header + body)


def archive(stages):
    table = b''.join(struct.pack('<8sI', name.encode(), 0) for name, _ in stages)
    cursor = (4 + len(table) + 2047) & ~2047
    entries, blobs = [], []
    for name, blob in stages:
        entries.append(struct.pack('<8sI', name.encode(), cursor // 2048))
        blobs.append(blob + bytes(-len(blob) % 2048))
        cursor += len(blobs[-1])
    head = struct.pack('<I', len(table)) + b''.join(entries)
    return head + bytes(-len(head) % 2048) + b''.join(blobs)


def stages(campaign=True):
    result = []
    for seed, (name, code_end) in enumerate(BOOT):
        result.append((name, stage([(0x10, 'k', b'model'), (0x11, 'b',
                       overlay(code_end, seed, CALLBACKS[name]))])))
    if campaign:
        twin = struct.pack('<IIII', 0x3333, BASE + 0x200, 0x3334, BASE + 0x240)
        for seed, name in enumerate(('s02a', 's02b', 's03a'), start=20):
            prefix = twin if name != 's03a' else None
            result.append((name, stage([(0x12, 'b', overlay(BASE + 0x4000, seed, (), prefix))])))
        result.append(('vr01', stage([(0x13, 'b', overlay(BASE + 0x1000, 40))])))
        result.append(('camera', stage([(0x14, 'b', overlay(BASE + 0x1000, 41))])))
    return result


def directory_record(name, lba, size, is_dir):
    raw = name if isinstance(name, bytes) else name.encode()
    length = 33 + len(raw) + (len(raw) + 1) % 2
    record = bytearray(length)
    record[0] = length
    struct.pack_into('<I', record, 2, lba)
    struct.pack_into('>I', record, 6, lba)
    struct.pack_into('<I', record, 10, size)
    struct.pack_into('>I', record, 14, size)
    record[25] = 2 if is_dir else 0
    record[32] = len(raw)
    record[33:33 + len(raw)] = raw
    return bytes(record)


def raw_image(files):
    """files: {'/NAME': bytes} in the root or '/DIR/NAME'. MODE2/Form1 sectors."""
    sectors = {}
    next_lba = 24
    placed = {}
    for path, data in files.items():
        placed[path] = (next_lba, len(data))
        for i in range(0, max(len(data), 1), 2048):
            sectors[next_lba] = data[i:i + 2048]
            next_lba += 1
    dirs = sorted({p.rsplit('/', 1)[0] for p in files if p.count('/') == 2})
    dir_lba = {'': 18}
    for i, d in enumerate(dirs):
        dir_lba[d] = 19 + i

    def listing(prefix):
        rows = [directory_record(b'\0', dir_lba[prefix], 2048, True),
                directory_record(b'\1', 18, 2048, True)]
        for d in dirs:
            if prefix == '':
                rows.append(directory_record(d[1:], dir_lba[d], 2048, True))
        for path, (lba, size) in placed.items():
            parent, name = path.rsplit('/', 1)
            if parent == prefix:
                rows.append(directory_record(name + ';1', lba, size, False))
        return b''.join(rows)

    pvd = bytearray(2048)
    pvd[:7] = b'\x01CD001\x01'
    pvd[156:156 + 34] = directory_record(b'\0', 18, 2048, True)
    sectors[16] = bytes(pvd)
    sectors[17] = b'\xffCD001\x01'
    sectors[18] = listing('')
    for d in dirs:
        sectors[dir_lba[d]] = listing(d)
    image = bytearray()
    for lba in range(next_lba):
        sector = bytearray(2352)
        sector[0] = 0
        sector[1:11] = b'\xff' * 10
        sector[15] = 2
        sector[18] = 0x08
        user = sectors.get(lba, b'')
        sector[24:24 + len(user)] = user
        image += sector
    return bytes(image)


def write_disc(directory, exe, campaign=True):
    """Writes synthetic.bin/.cue; returns (cue, {stage: payload of its .b})."""
    directory = Path(directory)
    stage_list = stages(campaign)
    payloads = {}
    for name, blob in stage_list:
        # The .b member of each synthetic stage, for digest substitution.
        start = 2048
        tag = 4
        while blob[tag + 2]:
            _, mode, ext, size = struct.unpack_from('<HBBI', blob, tag)
            if chr(mode) == 'n':
                if chr(ext) == 'b':
                    payloads[name] = blob[start:start + size]
                start += (size + 2047) & ~2047
            tag += 8
    image = raw_image({'/SLUS_005.94': exe, '/MGS/STAGE.DIR': archive(stage_list)})
    (directory / 'synthetic.bin').write_bytes(image)
    cue = directory / 'synthetic.cue'
    cue.write_text('FILE "synthetic.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')
    return cue, payloads
