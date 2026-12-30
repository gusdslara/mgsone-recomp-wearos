"""./build-with-rom.sh's checks: which discs it takes, and what may be published."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / 'scripts'))
import find_rom  # noqa: E402
import synthetic_mgs_disc  # noqa: E402

EXE = b'PS-X EXE' + bytes(4088)  # made up


class FindRom(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name) / 'root'
        self.folder.mkdir()
        patch = mock.patch.object(find_rom, 'EXE_SHA256', hashlib.sha256(EXE).hexdigest())
        patch.start()
        self.addCleanup(patch.stop)

    def image(self, name, files, cue=True):
        (self.folder / (name + '.bin')).write_bytes(synthetic_mgs_disc.raw_image(files))
        if cue:
            (self.folder / (name + '.cue')).write_text('FILE "%s.bin" BINARY\n  TRACK 01 MODE2/2352\n' % name)

    def find(self, *files):
        """(status, printed lines, error text) of the tool."""
        printed, errors = [], []
        argv = ['find_rom.py', '--work', str(self.folder.parent / 'work'), '--folder', str(self.folder), *map(str, files)]
        with mock.patch.object(sys, 'argv', argv), \
                mock.patch('builtins.print', lambda *a, file=None: (errors if file else printed).append(a[0])):
            try:
                find_rom.main()
                return 0, printed, '\n'.join(errors)
            except SystemExit as stop:
                return 1, printed, str(stop.code)

    def test_both_discs_by_content(self):
        self.image('second', {'/SLUS_007.76': b'x'})
        self.image('first', {'/SLUS_005.94': EXE}, cue=False)
        status, printed, _ = self.find()
        self.assertEqual(status, 0)
        self.assertTrue(printed[0].startswith('disc1=') and printed[0].endswith('first.cue'))
        self.assertTrue(printed[1].startswith('disc2=') and printed[1].endswith('second.cue'))
        self.assertIn(str(self.folder / 'first.bin'), Path(printed[0][6:]).read_text())

    def test_none(self):
        status, _, error = self.find()
        self.assertEqual(status, 1)
        self.assertIn('no disc found. Put Metal Gear Solid (USA v1.0) disc 1', error)

    def test_two_copies_of_disc_1(self):
        self.image('a', {'/SLUS_005.94': EXE})
        self.image('b', {'/SLUS_005.94': EXE})
        status, _, error = self.find()
        self.assertEqual(status, 1)
        self.assertIn('2 images of disc 1 (a.cue, b.cue)', error)
        self.assertEqual(self.find(self.folder / 'b.cue')[0], 0)

    def test_wrong_discs(self):
        self.image('two', {'/SLUS_007.76': b'x'})
        self.assertIn('only disc 2 is here', self.find()[2])
        self.image('other', {'/SCUS_941.63': b'x'})
        self.assertIn('another disc (SCUS_941.63)', self.find()[2])
        self.image('patched', {'/SLUS_005.94': EXE + b'!'})
        self.assertIn('not the original USA v1.0', self.find()[2])
        (self.folder / 'junk.bin').write_bytes(b'junk' * 100)
        self.assertIn('not a raw PlayStation CD image', self.find()[2])


class NoGameData(unittest.TestCase):
    def check(self, name, data):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / name).write_bytes(data)
            result = subprocess.run([str(ROOT / 'scripts/check-no-game-data.sh'), directory],
                                    capture_output=True, text=True)
            return result.returncode, result.stdout

    def test_personal_marker_is_refused(self):
        marker = (ROOT / 'packaging/personal/PERSONAL_BUILD.txt').read_bytes()
        self.assertEqual(self.check('PERSONAL_BUILD.txt', marker)[0], 1)
        # The library's own marker, whatever the file is called.
        source = (ROOT / 'engine/mgs_embedded_module.c').read_text()
        self.assertIn('"MGS-PERSONAL-BUILD', source)
        self.assertEqual(self.check('libother.so', b'\0MGS-PERSONAL-BUILD: contains\0' + b'ordinary text\0' * 200000)[0], 1)

    def test_game_files_are_refused(self):
        for name, data in (('mgs1.bin', b'x'), ('disc.cue', b'x'), ('SLUS_005.94', b'x'), ('renamed', EXE),
                           ('libx.so', b'\0func_8001A618\0')):
            self.assertEqual(self.check(name, data)[0], 1, name)

    def test_clean(self):
        self.assertEqual(self.check('libmgsnative.so', b'\0nothing of the game\0')[0], 0)


if __name__ == '__main__':
    unittest.main()
