"""Checks shared by the main module and Zygisk companion shell harnesses."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build import write_manifest


class InstallerChecks:
    def test_unfinished_unpacking_aborts(self):
        # Magisk needs an explicit abort to discard an incomplete update.
        for name in ('payload.sha256', 'config.sh', *self.payload_files):
            path = self.module/name
            original = path.read_bytes()
            cases = {'missing': None, 'damaged': bytes([original[0] ^ 0x20]) + original[1:]}
            if name in ('payload.sha256', 'config.sh'):
                # A manifest ending on a complete entry can still pass sha256sum -c.
                cases['truncated'] = original.splitlines(keepends=True)[0]
                cases['empty'] = b''
            for damage, data in cases.items():
                with self.subTest(file=name, damage=damage):
                    try:
                        if data is None:
                            path.unlink()
                        else:
                            path.write_bytes(data)
                        result = self.install()
                    finally:
                        path.write_bytes(original)
                    self.assertEqual((result.returncode, result.stderr), (1, 'Module payload checksum mismatch.\n'))
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stderr)
