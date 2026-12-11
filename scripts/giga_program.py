#!/usr/bin/env python3
"""Atmel-ICE/OpenOCD maintenance for GIGA; factory backup required before flash."""

import argparse
import hashlib
import json
import struct
import subprocess
import tempfile
from pathlib import Path

from giga_images import Elf, pair

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / 'scripts/openocd/arduino_giga.cfg'


def quote(path):
    value = str(Path(path).resolve())
    if any(c in value for c in '{}\\\n\r'):
        raise ValueError('Unsupported character in OpenOCD path')
    return '{' + value + '}'


def run(commands, log):
    with tempfile.TemporaryDirectory(prefix='giga-openocd-') as directory:
        script = Path(directory) / 'session.tcl'
        script.write_text('\n'.join(commands) + '\nshutdown\n')
        log.parent.mkdir(parents=True, exist_ok=True)
        with (
            log.open('w') as output,
            subprocess.Popen(
                ['openocd', '-f', str(CONFIG), '-f', str(script)],
                text=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
            ) as process,
        ):
            for line in process.stdout:
                output.write(line)
                output.flush()
                print(line, end='', flush=True)
            returncode = process.wait()
        if returncode:
            raise RuntimeError(f'OpenOCD failed; see {log}')


def symbols(elf):
    output = subprocess.check_output(['arm-none-eabi-nm', str(elf)], text=True)
    return {
        line.split()[2]: int(line.split()[0], 16) for line in output.splitlines() if len(line.split()) == 3
    }


def helper_commands(helper, *, test_sdram=False, probe_qspi=False):
    names = symbols(helper)
    entry = Elf(helper).entry
    commands = [
        'reset halt',
        'giga_halt_both',
        f'load_image {quote(helper)}',
        f'verify_image {quote(helper)}',
        # Start from the reset register state. The entry stub sets MSP and
        # masks interrupts; avoid writes to OpenOCD's packed special registers.
        f'mww 0x3800F024 {int(test_sdram)}',
        f'mww 0xE000ED08 {names["g_pfnVectors"]:#x}',
        f'resume {entry & ~1:#x}',
        'wait_halt 30000',
        f'set giga_status [mrw {names["giga_boot_status"]:#x}]',
        (
            'if {[mrw 0x3800F024] == 1} {echo [format "SDRAM: phase=%u address=0x%08x expected=0x%08x actual=0x%08x elapsed=%u ms bytes=%u" '
            '[mrw 0x3800F028] [mrw 0x3800F02C] [mrw 0x3800F030] [mrw 0x3800F034] '
            '[mrw 0x3800F038] [mrw 0x3800F03C]]}'
        ),
        'if {$giga_status != 0x600D} {error [format "Memory helper failed: status 0x%03x" $giga_status]}',
        # OpenOCD's flash algorithms execute in the reserved AXI workspace,
        # which is XN in the application MPU. Caches are off in this helper.
        'mww 0xE000ED94 0',
    ]
    if test_sdram:
        commands += ['if {[mrw 0x3800F020] != 1} {error "SDRAM test did not pass"}']
    if probe_qspi:
        commands += ['flash probe giga.qspi', 'flash info giga.qspi']
    return commands


INTERNAL_ORIGIN = 0x08000000
INTERNAL_SIZE = 2 << 20
SECTOR_SIZE = 128 << 10
# Bank 1 M4/M7 crash journals and Bank 2 FileX journal can legitimately hold
# torn ECC flashwords after a power loss or crash-injection test.
JOURNAL_SECTORS = frozenset({0x080C0000, 0x080E0000, 0x08180000, 0x081A0000, 0x081C0000, 0x081E0000})
FLASH_CCR1 = 0x52002014
FLASH_CCR2 = 0x52002114
FLASH_CCR_CLEAR_ECC = 0x06000000


def dump_internal_flash_commands(sector_dir):
    """Dump and verify internal flash sector-by-sector; tolerate ECC faults only in journal sectors."""
    commands = ['echo {Reading internal flash}']
    for index in range(INTERNAL_SIZE // SECTOR_SIZE):
        address = INTERNAL_ORIGIN + index * SECTOR_SIZE
        sector_file = quote(sector_dir / f'sector-{address:08x}.bin')
        if address in JOURNAL_SECTORS:
            ccr = FLASH_CCR1 if address < 0x08100000 else FLASH_CCR2
            commands.append(
                f'if {{[catch {{dump_image {sector_file} {address:#x} {SECTOR_SIZE:#x}; '
                f'verify_image {sector_file} {address:#x} bin}}]}} {{\n'
                f'    mww {ccr:#x} {FLASH_CCR_CLEAR_ECC:#x}\n'
                f'    file delete -force {sector_file}\n'
                f'    echo {{Journal sector {address:#010x} unreadable (ECC fault); recording placeholder}}\n'
                f'}}'
            )
        else:
            commands += [
                f'echo [dump_image {sector_file} {address:#x} {SECTOR_SIZE:#x}]',
                f'echo [verify_image {sector_file} {address:#x} bin]',
            ]
    return commands


def assemble_internal_flash(sector_dir):
    """Reassemble internal.bin from dumped sectors and list any unreadable journal sectors."""
    image = bytearray()
    unreadable = []
    for index in range(INTERNAL_SIZE // SECTOR_SIZE):
        address = INTERNAL_ORIGIN + index * SECTOR_SIZE
        sector_path = sector_dir / f'sector-{address:08x}.bin'
        if sector_path.exists():
            data = sector_path.read_bytes()
            if len(data) != SECTOR_SIZE:
                raise ValueError(f'Incomplete internal sector dump at {address:#010x}: {len(data)} bytes')
            image.extend(data)
        elif address in JOURNAL_SECTORS:
            unreadable.append(f'{address:#010x}')
            image.extend(b'\xff' * SECTOR_SIZE)
        else:
            raise ValueError(f'Missing required internal sector dump at {address:#010x}')
    return bytes(image), unreadable


def validated_backup(directory):
    metadata = json.loads((directory / 'backup.json').read_text())
    verified = {}
    for name, record in metadata['files'].items():
        data = (directory / name).read_bytes()
        if len(data) != record['size'] or hashlib.sha256(data).hexdigest() != record['sha256']:
            raise ValueError(f'Backup verification failed: {name}')
        if name in ('internal.bin', 'uid.bin'):
            verified[name] = data
    for name, length in [('internal.bin', 2 << 20), ('external.bin', 16 << 20), ('uid.bin', 12)]:
        if metadata['files'][name]['size'] != length:
            raise ValueError(f'Incomplete factory backup: {name}')
    return verified['uid.bin'], verified['internal.bin']


def provision_crash_sectors(backup, temporary):
    """Generate halted-target comparisons for the two bank-1 crash sectors only."""
    size = 128 << 10
    erased = b'\xff' * size
    blank = temporary / 'erased.bin'
    blank.write_bytes(erased)
    commands = [
        'proc giga_read_file {path} {set fd [open $path rb]; set data [read $fd]; close $fd; return $data}',
        f'set giga_erased [giga_read_file {quote(blank)}]',
    ]
    for core, address in [(4, 0x080C0000), (7, 0x080E0000)]:
        offset = address - 0x08000000
        factory = backup[offset : offset + size]
        if len(factory) != size:
            raise ValueError('Incomplete factory crash-sector image')
        # A backup made after installing ProtoMate can itself contain a journal.
        # Exclude committed, pending and interrupted journal sectors from provisioning.
        if factory == erased or any(magic in factory for magic in (b'PMR1', b'PMC1', b'PMA1')):
            commands.append(f'echo {{M{core} crash sector preserved (backup erased or contains journal)}}')
            continue
        reference = temporary / f'm{core}-factory.bin'
        reference.write_bytes(factory)
        current = quote(temporary / f'm{core}-current.bin')
        # verify_image alone allows a target checksum match. Compare all bytes,
        # in the same halted session and after matching the board UID.
        read_sector = f'dump_image {current} {address:#x} {size}; set live [giga_read_file {current}]'
        commands.append(
            f'if {{[catch {{{read_sector}}}]}} {{\n'
            f'    echo {{M{core} crash sector unreadable; preserving contents}}\n'
            f'}} elseif {{[string equal $live $giga_erased]}} {{\n'
            f'    echo {{M{core} crash sector already erased}}\n'
            f'}} elseif {{[string equal $live [giga_read_file {quote(reference)}]]}} {{\n'
            f'    echo {{Provisioning M{core} crash sector from verified factory contents}}\n'
            f'    flash erase_address {address:#x} {size:#x}\n'
            f'    {read_sector}\n'
            f'    if {{![string equal $live $giga_erased]}} {{error "M{core} crash sector erase failed"}}\n'
            f'}} else {{\n'
            f'    echo {{M{core} crash sector differs from factory; preserving contents}}\n'
            f'}}'
        )
    return commands


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('operation', choices=['probe', 'backup', 'memory-test', 'flash'])
    parser.add_argument('--build', type=Path, default=ROOT / 'build/giga-debug')
    parser.add_argument('--backup', type=Path, default=ROOT / 'backups/hardware/giga-factory')
    args = parser.parse_args()
    build = args.build.resolve()
    configuration = 'release' if 'release' in build.name else 'debug'
    ui = ROOT / f'build/giga-ui-{configuration}'
    io = ROOT / ('build/giga-io-ram-debug' if 'ram-debug' in build.name else f'build/giga-io-{configuration}')
    if (build / 'firmware-paths.json').exists():
        paths = json.loads((build / 'firmware-paths.json').read_text())
        io, ui = Path(paths['io']), Path(paths['ui'])
    helper = ui / 'memory-helper.elf'
    commands = [
        'init',
        'reset halt',
        'giga_halt_both',
        'echo [targets]',
        'echo [flash banks]',
        'echo [mdw 0x5C001000]',
        'echo [mdw 0x1FF1E800 3]',
        'echo [stm32h7x option_read 0 0x1c]',
        'echo [stm32h7x option_read 0 0x40]',
        'echo [stm32h7x option_read 0 0x48]',
    ]
    if args.operation == 'probe':
        run(commands, build / 'probe.log')
        return
    if args.operation == 'backup':
        if args.backup.exists():
            raise ValueError(
                'Backup directory already exists; choose a new directory to avoid overwriting it'
            )
        args.backup.mkdir(parents=True)
        with tempfile.TemporaryDirectory(prefix='giga-internal-backup-') as sector_temp:
            sector_dir = Path(sector_temp)
            commands += [f'dump_image {quote(args.backup / "uid.bin")} 0x1FF1E800 12']
            commands += dump_internal_flash_commands(sector_dir)
            # Preserve every readable current option register without writing options.
            options = [0x1C, 0x28, 0x30, 0x38, 0x40, 0x48, 0x128, 0x130, 0x138]
            for offset in options:
                commands += [f'set option_{offset:x} [mrw {0x52002000 + offset:#x}]']
                commands += [
                    f'dump_image {quote(args.backup / f"option-{offset:03x}.bin")} {0x52002000 + offset:#x} 4'
                ]
            commands += helper_commands(helper)
            # Read through the initialized mapping, independent of OpenOCD's
            # programming driver. Verify every byte with a second complete read.
            commands += [
                'echo {Reading external flash}',
                f'echo [dump_image {quote(args.backup / "external.bin")} 0x90000000 0x1000000]',
                'echo {Reading external flash a second time}',
                f'echo [dump_image {quote(args.backup / "external-verify.bin")} 0x90000000 0x1000000]',
            ]
            for offset in options:
                commands += [
                    f'if {{[mrw {0x52002000 + offset:#x}] != $option_{offset:x}}} {{error "Option register changed"}}'
                ]
            run(commands, args.backup / 'openocd.log')
            internal, unreadable = assemble_internal_flash(sector_dir)
            (args.backup / 'internal.bin').write_bytes(internal)
        if (args.backup / 'external.bin').read_bytes() != (args.backup / 'external-verify.bin').read_bytes():
            raise ValueError('External-flash repeated read mismatch')
        (args.backup / 'external-verify.bin').unlink()
        metadata = {
            'files': {
                p.name: {'size': p.stat().st_size, 'sha256': hashlib.sha256(p.read_bytes()).hexdigest()}
                for p in args.backup.glob('*.bin')
            }
        }
        if unreadable:
            metadata['unreadable_journal_sectors'] = unreadable
        (args.backup / 'backup.json').write_text(json.dumps(metadata, indent=2) + '\n')
        validated_backup(args.backup)
        print(f'Factory backup verified: {args.backup}. Flash contents and option bytes unchanged.')
        return
    if args.operation == 'memory-test':
        run(commands + helper_commands(helper, test_sdram=True), build / 'memory-test.log')
        return
    uid, factory_internal = validated_backup(args.backup)
    # Match this physical board before any erase/program operation.
    for i, word in enumerate(struct.unpack('<III', uid)):
        commands += [
            f'if {{[mrw {0x1FF1E800 + i * 4:#x}] != {word:#x}}} {{error "Backup belongs to another MCU"}}'
        ]
    commands += [
        'if {[mrw 0x5200201c] & 0x80000000} {error "Unexpected swapped internal banks; inspect option bytes before programming"}'
    ]
    images = build / 'images'
    expected_io, expected_ui, expected_manifest, _ = pair(io / 'io-controller.elf', ui / 'ui-controller.elf')
    for name, expected in [
        ('io.bin', expected_io),
        ('ui.bin', expected_ui),
        ('manifest.bin', expected_manifest),
    ]:
        if (images / name).read_bytes() != expected:
            raise ValueError(
                f'Stale or corrupt {name}; rebuild the combined images target before programming'
            )
    for path in [io / 'bootstrap-io.bin', ui / 'bootstrap-ui.bin']:
        if not 0 < path.stat().st_size <= 128 << 10:
            raise ValueError('Bootstrap exceeds its reserved sector')
    commands += helper_commands(helper, test_sdram=True, probe_qspi=True)
    commands += ['adapter speed 4000', 'echo {Invalidating application activation record}']
    # Invalidate activation first. An interrupted update cannot start a mixed pair.
    commands += ['flash erase_address 0x90E00000 0x10000']
    for name, address in [('io.bin', 0x90100000), ('ui.bin', 0x90400000)]:
        commands += [
            f'echo {{Programming and verifying {name}}}',
            f'echo [flash write_image erase {quote(images / name)} {address:#x} bin]',
            f'echo [verify_image {quote(images / name)} {address:#x} bin]',
        ]
    for path, address in [(io / 'bootstrap-io.bin', 0x08100000), (ui / 'bootstrap-ui.bin', 0x08000000)]:
        commands += [
            f'echo {{Programming and verifying {path.name}}}',
            f'echo [flash write_image erase {quote(path)} {address:#x} bin]',
            f'echo [verify_image {quote(path)} {address:#x} bin]',
        ]
    # Preserve protection/watchdog/calibration settings. Boot0 keeps the M7 ROM
    # loader reachable; both M4 boot choices stay in its inert internal stub.
    activate = [
        'echo {Configuring boot addresses and activating the verified pair}',
        'stm32h7x option_write 0 0x44 0x1FF00800',
        'stm32h7x option_write 0 0x4c 0x08100810',
        'stm32h7x option_write 0 0x20 0x00C00000 0x00C00000',
        f'flash write_image {quote(images / "manifest.bin")} 0x90E00000 bin',
        f'verify_image {quote(images / "manifest.bin")} 0x90E00000 bin',
        'reset run',
    ]
    with tempfile.TemporaryDirectory(prefix='giga-crash-provision-') as directory:
        if all(
            'giga_crash_initialize' in symbols(elf)
            for elf in (io / 'io-controller.elf', ui / 'ui-controller.elf')
        ):
            commands += provision_crash_sectors(factory_internal, Path(directory))
        run(commands + activate, build / 'flash.log')
    print(
        'Both applications and bootstraps verified; activation written last. Power-cycle to verify cold startup.'
    )


if __name__ == '__main__':
    main()
