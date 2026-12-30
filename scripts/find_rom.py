#!/usr/bin/env python3
"""Find and identify the player's Metal Gear Solid discs for ./build-with-rom.sh.

usage: scripts/find_rom.py --work DIR [--chd2bin PROGRAM] [FILE ...]

Without FILEs, looks at the .cue/.bin/.chd images in the repository root. Each
image is identified by the executable on it, never by its name. Prints
`disc1=<path of a .cue>` and, when there is one, `disc2=<path>`; on failure one
line on stderr says what to put where. A .chd is converted to .bin in DIR.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
# SLUS_005.94 of the USA v1.0 release, the one the translator knows.
EXE_SHA256 = '3342f75717c5134aec832547691c2354e67a253abfcfa9e0e823e2133bb1fc32'
WANTED = 'Metal Gear Solid (USA v1.0) disc 1, SLUS-00594, as .bin/.cue or .chd'
SYNC = b'\0' + b'\xff' * 10 + b'\0'


class Unusable(Exception):
    pass


class Image:
    """The ISO 9660 root of a raw (2352-byte sectors) MODE2 image."""

    def __init__(self, path):
        self.file = open(path, 'rb')
        head = self.file.read(12)
        if head != SYNC and head[1:11] != SYNC[1:11]:
            raise Unusable('not a raw PlayStation CD image (2352-byte sectors)')
        volume = self.read(16, 2048)
        if volume[1:6] != b'CD001':
            raise Unusable('no ISO 9660 volume (is the first track the data track?)')
        lba, size = struct.unpack_from('<I', volume, 158)[0], struct.unpack_from('<I', volume, 166)[0]
        self.root, data, at = {}, self.read(lba, size), 0
        while at < len(data):
            length = data[at]
            if length == 0:
                at = (at // 2048 + 1) * 2048
                continue
            record = data[at:at + length]
            name = record[33:33 + record[32]].split(b';')[0].decode('latin1')
            self.root[name] = struct.unpack_from('<I', record, 2)[0], struct.unpack_from('<I', record, 10)[0]
            at += length

    def read(self, lba, size):
        out = bytearray()
        for sector in range((size + 2047) // 2048):
            self.file.seek((lba + sector) * 2352 + 24)
            out += self.file.read(2048)
        return bytes(out[:size])


def cue_image(cue):
    match = re.search(r'^\s*FILE\s+(?:"([^"]+)"|(\S+))', cue.read_text(errors='replace'), re.M | re.I)
    if not match:
        raise Unusable('the .cue names no FILE')
    image = cue.parent / (match.group(1) or match.group(2))
    if not image.is_file():
        raise Unusable('its image %s is missing' % image.name)
    return image


def candidates(folder):
    """Images in `folder`; a .bin a .cue names is that .cue, not another disc."""
    found = sorted(p for p in folder.iterdir() if p.is_file() and p.suffix.lower() in ('.cue', '.bin', '.chd'))
    owned = set()
    for cue in (p for p in found if p.suffix.lower() == '.cue'):
        for match in re.finditer(r'^\s*FILE\s+(?:"([^"]+)"|(\S+))', cue.read_text(errors='replace'), re.M | re.I):
            owned.add((cue.parent / (match.group(1) or match.group(2))).resolve())
    return [p for p in found if p.resolve() not in owned]


def as_cue(path, work, chd2bin):
    """The disc as (cue, image), converting a .chd and writing a missing .cue."""
    suffix = path.suffix.lower()
    if suffix == '.cue':
        return path, cue_image(path)
    work.mkdir(parents=True, exist_ok=True)
    if suffix == '.chd':
        if chd2bin is None:
            raise Unusable('a .chd needs --chd2bin')
        stat = path.stat()
        key = hashlib.sha256(('%s %d %d' % (path.resolve(), stat.st_size, stat.st_mtime_ns)).encode()).hexdigest()[:16]
        image = work / ('disc-%s.bin' % key)
        if not image.is_file():
            partial = image.with_suffix('.partial')
            if subprocess.run([str(chd2bin), str(path), str(partial)]).returncode != 0:
                raise Unusable('not a readable .chd of a CD')
            partial.rename(image)
    elif suffix == '.bin':
        image = path.resolve()
    else:
        raise Unusable('not a .cue, .bin or .chd')
    cue = work / (image.stem + '.cue')
    cue.write_text('FILE "%s" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n' % image)
    return cue, image


def identify(path, work, chd2bin):
    """(1 or 2, cue) or Unusable."""
    cue, image = as_cue(path, work, chd2bin)
    disc = Image(image)
    if 'SLUS_007.76' in disc.root:
        return 2, cue
    if 'SLUS_005.94' not in disc.root:
        boot = next((name for name in disc.root if re.match(r'S[A-Z]{3}_\d{3}\.\d\d$', name)), None)
        raise Unusable('it is another disc%s' % (' (%s)' % boot if boot else ''))
    digest = hashlib.sha256(disc.read(*disc.root['SLUS_005.94'])).hexdigest()
    if digest != EXE_SHA256:
        raise Unusable('its SLUS_005.94 is not the original USA v1.0 one (patched or damaged image)')
    return 1, cue


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--chd2bin', type=Path)
    parser.add_argument('--folder', type=Path, default=ROOT)
    parser.add_argument('files', nargs='*', type=Path)
    options = parser.parse_args()
    for file in options.files:
        if not file.is_file():
            sys.exit('error: %s does not exist' % file)
    paths = options.files or candidates(options.folder)
    if not paths:
        sys.exit('error: no disc found. Put %s in %s' % (WANTED, options.folder))
    discs, refused = {1: [], 2: []}, []
    for path in paths:
        try:
            number, cue = identify(path, options.work, options.chd2bin)
            discs[number].append((path, cue))
        except (Unusable, OSError, struct.error, IndexError) as error:
            refused.append('%s: %s' % (path.name, error))
    for number, found in discs.items():
        if len(found) > 1:
            sys.exit('error: %d images of disc %d (%s). Keep one, or choose with --rom FILE'
                     % (len(found), number, ', '.join(path.name for path, _ in found)))
    if not discs[1]:
        reason = '; '.join(refused) or 'only disc 2 is here'
        sys.exit('error: no usable disc 1 (%s). Put %s in %s' % (reason, WANTED, options.folder))
    for reason in refused:
        print('ignored %s' % reason, file=sys.stderr)
    for number, found in discs.items():
        if found:
            print('disc%d=%s' % (number, found[0][1].resolve()))


if __name__ == '__main__':
    main()
