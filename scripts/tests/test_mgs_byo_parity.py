"""The device pipeline (engine/mgsByo, C++) against the desktop scripts.

Runs scripts/prepare_native.py and install_decomp_bridges.py and the mgsPrepare
tool on the same synthetic disc and compares every output byte. The only
retail input is the player's own SLUS_005.94 (test skipped without it); the
synthetic overlays stand in for the verified ones through a digest shim in the
Python run and --accept-unverified-overlays in the C++ run.
"""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import synthetic_mgs_disc  # noqa: E402

PREPARE = ROOT / 'build/mgsByo/mgsPrepare'
ANALYZER = ROOT / 'build/ps1Analyzer/ps1Analyzer'
RECOMP = ROOT / 'build/ps1Recomp/ps1Recomp'
EXPECTED = {'d00a': '8d69b08b378fd6124a1390e82097477fde4b71c9161a7d27cdfdb93b422dfb38',
            's00a': '0162b192109171aa249343e10340f0756efe2f03694f51b5844cbb20797be96f',
            's01a': 'bd046ff36bc34bb60f845d6139be04ac0c000e0f526746209acbeb4fa354e84b',
            'title': '8a909480158d16c1f6849df915751ce927335d0d6df5a7849a5bc20fdd042c71',
            'opening': '359a5fffcf6555bb40861beea2d576691770fbe015d524d1395b2101c1884db8'}


def local_exe():
    for candidate in (os.environ.get('MGS_USA_EXE'),
                      ROOT / 'data/assets/usa/disc1/SLUS_005.94',
                      ROOT.parent / 'mgsone-recomp-wearos/data/assets/usa/disc1/SLUS_005.94'):
        if candidate and Path(candidate).is_file():
            return Path(candidate).resolve()
    return None


EXE = local_exe()


def python_root(directory):
    """A private project root so the scripts write nowhere in the checkout."""
    root = Path(directory) / 'py'
    shutil.copytree(ROOT / 'scripts', root / 'scripts',
                    ignore=shutil.ignore_patterns('tests', '__pycache__'))
    (root / 'build/ps1Analyzer').mkdir(parents=True)
    (root / 'build/ps1Analyzer/ps1Analyzer').symlink_to(ANALYZER)
    (root / '.local').mkdir()
    (root / 'data').mkdir()
    return root


def run_python_prepare(root, exe, cue, payloads, campaign):
    sys.path.insert(0, str(root / 'scripts'))
    try:
        for name in ('prepare_native', 'mgs_assets', 'mgs_overlay_catalog'):
            sys.modules.pop(name, None)
        import prepare_native
        real = hashlib.sha256
        substitutes = {payloads[name]: digest for name, digest in EXPECTED.items()}

        class Shim:
            def __init__(self, data):
                self.data = bytes(data)

            def hexdigest(self):
                return substitutes.get(self.data) or real(self.data).hexdigest()

        argv = ['prepare_native.py', '--exe', str(exe), '--cue', str(cue)]
        if campaign:
            argv.append('--campaign')
        # Only prepare_native's identity checks; the catalog keeps real digests.
        with mock.patch.object(prepare_native, 'hashlib', SimpleNamespace(sha256=Shim)), \
                mock.patch.object(sys, 'argv', argv), \
                mock.patch('builtins.print'):
            prepare_native.main()
    finally:
        sys.path.remove(str(root / 'scripts'))
        for name in ('prepare_native', 'mgs_assets', 'mgs_overlay_catalog'):
            sys.modules.pop(name, None)


def tree(directory):
    return {p.relative_to(directory).as_posix(): p.read_bytes()
            for p in sorted(Path(directory).rglob('*')) if p.is_file()}


@unittest.skipUnless(PREPARE.exists() and ANALYZER.exists(), 'Build mgsPrepare and ps1Analyzer first')
@unittest.skipUnless(EXE is not None, 'USA SLUS_005.94 not available (bring your own ROM)')
class PrepareNativeParity(unittest.TestCase):
    def compare(self, campaign):
        with tempfile.TemporaryDirectory() as directory:
            disc = Path(directory) / 'disc'
            disc.mkdir()
            exe = EXE.read_bytes()
            cue, payloads = synthetic_mgs_disc.write_disc(disc, exe, campaign)
            root = python_root(directory)
            run_python_prepare(root, EXE, cue, payloads, campaign)
            native = Path(directory) / 'native'
            command = [str(PREPARE), 'native', '--exe', str(EXE), '--cue', str(cue),
                       '--data-dir', str(native), '--accept-unverified-overlays']
            if campaign:
                command.append('--campaign')
            subprocess.run(command, check=True, capture_output=True)
            expected = tree(root / 'data')
            actual = tree(native)
            self.assertEqual(sorted(expected), sorted(actual))
            for name in expected:
                self.assertEqual(expected[name], actual[name], name)
            text = actual['mgs.usa.native.toml'].decode()
            self.assertIn('name = "usa_title"\nadditional_functions = [', text)
            if campaign:
                self.assertIn('name = "usa_s02a"\nadditional_identity_offsets = [', text)
                self.assertNotIn('usa_vr01', text)
                self.assertNotIn('usa_camera', text)
            return text

    def test_boot_overlays(self):
        text = self.compare(campaign=False)
        self.assertIn('translation_units = 32', text)

    def test_campaign(self):
        text = self.compare(campaign=True)
        self.assertIn('translation_units = 160', text)

    def test_tampered_overlay_is_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            cue, _ = synthetic_mgs_disc.write_disc(directory, EXE.read_bytes(), False)
            result = subprocess.run([str(PREPARE), 'native', '--exe', str(EXE), '--cue', str(cue),
                                     '--data-dir', str(Path(directory) / 'out')],
                                    capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('Unexpected USA d00a overlay', result.stderr)


@unittest.skipUnless(PREPARE.exists() and RECOMP.exists(), 'Build mgsPrepare and ps1Recomp first')
@unittest.skipUnless(EXE is not None, 'USA SLUS_005.94 not available (bring your own ROM)')
class DecompBridgeParity(unittest.TestCase):
    def test_same_edits_on_the_c_translation(self):
        with tempfile.TemporaryDirectory() as directory:
            disc = Path(directory) / 'disc'
            disc.mkdir()
            cue, _ = synthetic_mgs_disc.write_disc(disc, EXE.read_bytes(), False)
            data = Path(directory) / 'data'
            subprocess.run([str(PREPARE), 'native', '--exe', str(EXE), '--cue', str(cue),
                            '--data-dir', str(data), '--accept-unverified-overlays'],
                           check=True, capture_output=True)
            first = Path(directory) / 'cpp'
            first.mkdir()
            subprocess.run([str(RECOMP), str(data / 'mgs.usa.native.toml'),
                            str(first / 'recompiled_out.c')],
                           cwd=data, check=True, capture_output=True)
            second = Path(directory) / 'py'
            shutil.copytree(first, second)
            subprocess.run([str(PREPARE), 'bridges', '--directory', str(first),
                            '--executable', str(EXE), '--overlay-dir', str(data / 'overlays/usa')],
                           check=True, capture_output=True)
            sys.path.insert(0, str(ROOT / 'scripts'))
            try:
                import install_decomp_bridges
                changed = install_decomp_bridges.install(second, EXE, None, data / 'overlays/usa')
            finally:
                sys.path.remove(str(ROOT / 'scripts'))
            self.assertGreater(changed, 0)
            self.assertEqual(tree(second), tree(first))
            joined = b''.join(tree(first).values())
            self.assertIn(b'RECOMP_HOOK_MGS_TRY_FAST_STAGE_SYNC', joined)
            self.assertEqual(joined.count(b'RECOMP_HOOK_MGS_TRY_DECOMPILED'), 4)
            # Idempotent, like the script.
            out = subprocess.run([str(PREPARE), 'bridges', '--directory', str(first),
                                  '--executable', str(EXE), '--overlay-dir', str(data / 'overlays/usa')],
                                 check=True, capture_output=True, text=True)
            self.assertIn('changed 0 files', out.stdout)


if __name__ == '__main__':
    unittest.main()
