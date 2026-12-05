"""Check the GIGA exception vectors and their linked, fault-time instruction paths."""

import argparse
import re
import struct
import subprocess
from pathlib import Path


def tool(command, *args):
    return subprocess.check_output(["arm-none-eabi-" + command, *args], text=True)


def audit(elf):
    symbols = {
        name: int(address, 16)
        for address, name in re.findall(r"^([0-9a-f]+) \w (.+)$", tool("nm", "-n", elf), re.MULTILINE)
    }
    entry = symbols["giga_exception_entry"]
    vector_dump = tool("objdump", "-s", "-j", ".isr_vector", elf)
    words = re.findall(r"^\s*[0-9a-f]+ ((?:[0-9a-f]{8} ){4})", vector_dump, re.MULTILINE)
    vectors = bytes.fromhex("".join(words[:2]))
    if struct.unpack_from("<4I", vectors, 12) != (entry | 1,) * 4:
        raise ValueError("GIGA Cortex fault vectors do not point to the emergency stack entry")
    instruction_ram = {
        0x10000000: range(0x10000000, 0x10030800),  # M4 SRAM instruction alias
        0x20000000: range(0x00010000),  # M7 ITCM
    }[symbols["g_pfnVectors"]]

    code = {}
    owner = {}
    address = None
    for line in tool("objdump", "-d", "-j", ".fast", elf).splitlines():
        label = re.match(r"^([0-9a-f]+) <.*>:", line)
        if label:
            address = int(label[1], 16)
            code[address] = []
        elif address is not None:
            code[address].append(line)
            instruction = re.match(r"^\s*([0-9a-f]+):", line)
            if instruction:
                owner[int(instruction[1], 16)] = address

    roots = [entry, symbols["giga_exception_capture"], symbols["hal_panic_handler"]]
    roots.extend((symbols["giga_software_capture"], symbols["giga_software_panic"]))
    pending, checked = list(roots), set()
    while pending:
        address = pending.pop()
        if address in checked:
            continue
        checked.add(address)
        if address not in instruction_ram or address not in code:
            raise ValueError(f"Crash path leaves internal instruction RAM at 0x{address:08x}")
        for line in code[address]:
            insn = re.match(r"^\s*[0-9a-f]+:\s+(?:[0-9a-f]{4}\s+){1,2}\s*(\w+(?:\.\w+)?)\s*(.*)", line)
            if insn is None:
                continue
            op, operands = insn.groups()
            pc_write = re.match(r"pc,\s*(\w+)", operands) if op.startswith("mov") else None
            indirect = (op in ("blx", "bx") and "<" not in operands and operands.strip() != "lr") or (
                pc_write and pc_write[1] != "lr"
            )
            if op.startswith("v") or indirect:
                raise ValueError("Unexpected FP instruction or indirect call in crash path: " + line)
            if re.fullmatch(
                r"(?:blx?|b(?:eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)?|cbn?z)(?:\.[nw])?", op
            ):
                dest = re.search(r"\b([0-9a-f]+) <([^>]+)>", operands)
                if dest:
                    target = int(dest[1], 16)
                    pending.append(owner.get(target, target))
        # Thumb veneers jump through a literal address without an explicit BL.
        if any(re.search(r"\bldr(?:\.w)?\s+pc,\s*\[pc", line) for line in code[address]):
            for line in code[address]:
                literal = re.search(r"\.word\s+0x([0-9a-f]+)", line)
                if literal:
                    pending.append(int(literal[1], 16) & ~1)
    print(f"Verified four fault vectors and {len(checked)} internal-RAM crash functions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    audit(parser.parse_args().elf)
