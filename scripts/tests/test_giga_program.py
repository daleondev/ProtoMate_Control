#!/usr/bin/env python3
"""Exercise the actual halted-target provisioning script against two emulated sectors."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import giga_program as program


@unittest.skipUnless(shutil.which('tclsh') or shutil.which('openocd'), 'Tcl interpreter required')
class ProvisionTests(unittest.TestCase):
    size = 128 << 10
    erased = b'\xff' * size
    factory = bytes(range(256)) * (size // 256)

    def run_provision(self, reference, live, *, unreadable=False, broken_erase=False):
        with tempfile.TemporaryDirectory() as temporary:
            temp = Path(temporary)
            addresses = (0x080C0000, 0x080E0000)
            backup = bytearray(b'\xff' * (2 << 20))
            setup = []
            for address, original, current in zip(addresses, reference, live, strict=True):
                offset = address - 0x08000000
                backup[offset : offset + self.size] = original
                sector = temp / str(address)
                sector.write_bytes(current)
                setup.append(f'set sector({address:#x}) {program.quote(sector)}')
            setup += [
                'proc echo {msg} {puts $msg}',
                'proc dump_image {dest address size} {'
                + ('error "read failed"' if unreadable else 'file copy -force $::sector($address) $dest')
                + '}',
                'proc flash {cmd address size} {'
                'if {$cmd ne "erase_address" || $size != 131072} {error "invalid erase"}; '
                + (
                    'return'
                    if broken_erase
                    else f'file copy -force {program.quote(temp / "erased.bin")} $::sector($address)'
                )
                + '}',
            ]
            script = temp / 'test.tcl'
            script.write_text('\n'.join(setup + program.provision_crash_sectors(backup, temp)))
            if tcl := shutil.which('tclsh'):
                args = [tcl, str(script)]
            else:
                # The interpreter exits before adapter initialization.
                args = ['openocd', '-f', str(script), '-c', 'shutdown']
            subprocess.run(args, capture_output=True, check=True)
            return tuple((temp / str(a)).read_bytes() for a in addresses)

    def test_exact_factory_provisions_only_matching_sector(self):
        changed = self.factory[:-1] + b'\x00'  # difference after binary NULs, at the end of the sector
        self.assertEqual(
            self.run_provision([self.factory] * 2, [self.factory, changed]), (self.erased, changed)
        )
        self.assertEqual(self.run_provision([self.factory] * 2, [self.erased] * 2), (self.erased,) * 2)

    def test_existing_journal_in_backup_or_target_is_preserved(self):
        journal = b'PMR1' + self.erased[4:]
        self.assertEqual(self.run_provision([journal, self.factory], [journal] * 2), (journal,) * 2)
        self.assertEqual(self.run_provision([self.erased] * 2, [journal] * 2), (journal,) * 2)

    def test_io_errors_never_authorize_an_erase(self):
        self.assertEqual(
            self.run_provision([self.factory] * 2, [self.factory] * 2, unreadable=True), (self.factory,) * 2
        )
        with self.assertRaises(subprocess.CalledProcessError):
            self.run_provision([self.factory] * 2, [self.factory] * 2, broken_erase=True)

    def test_backup_tolerates_ecc_fault_only_in_journal_sectors(self):
        with tempfile.TemporaryDirectory() as temporary:
            temp = Path(temporary)
            for index in range(program.INTERNAL_SIZE // program.SECTOR_SIZE):
                address = program.INTERNAL_ORIGIN + index * program.SECTOR_SIZE
                if address == 0x080E0000:
                    continue
                (temp / f'sector-{address:08x}.bin').write_bytes(bytes([index]) * self.size)
            image, unreadable = program.assemble_internal_flash(temp)
            self.assertEqual(len(image), program.INTERNAL_SIZE)
            self.assertEqual(unreadable, ['0x080e0000'])
            offset = 0x080E0000 - program.INTERNAL_ORIGIN
            self.assertEqual(image[offset : offset + self.size], self.erased)
            # An unreadable non-journal sector must still fail backup assembly.
            (temp / 'sector-08000000.bin').unlink()
            with self.assertRaises(ValueError):
                program.assemble_internal_flash(temp)


if __name__ == '__main__':
    unittest.main()
