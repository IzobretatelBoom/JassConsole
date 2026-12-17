#!/usr/bin/env python3
"""Regenerate src/ujapi_generated.h from a UjAPI.dll build.

Optional developer tool. The generated header is already checked in, so a
normal build does not need UjAPI.dll or objdump.

Usage:
    python tools/gen_ujapi.py --dll "path\\to\\UjAPI.dll"
    python tools/gen_ujapi.py --dll UjAPI.dll --disasm ujapi_disasm.txt
    python tools/gen_ujapi.py --dll UjAPI.dll --out src/ujapi_generated.h

If --disasm is omitted, the script runs `objdump -d <dll>` and reads its
output. The registration function RVA is 0xA1520 (UjAPI 1.1.40.x); override
with --reg-rva if a future UjAPI build changes it.
"""

import argparse
import os
import re
import struct
import subprocess
import sys

DEFAULT_REG_RVA = 0xA1520


def parse_pe(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    machine, nsec = struct.unpack_from("<HH", data, pe + 4)
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    if magic == 0x10B:          # PE32
        image_base = struct.unpack_from("<I", data, opt + 28)[0]
    elif magic == 0x20B:        # PE32+
        image_base = struct.unpack_from("<Q", data, opt + 24)[0]
    else:
        raise ValueError("unknown PE optional header magic")
    sections = []
    sec = opt + opt_size
    for i in range(nsec):
        off = sec + i * 40
        vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append((vaddr, rawptr, max(vsize, rawsize)))
    return image_base, sections


def normalize_disasm(text, base):
    """Accept objdump AT&T output; normalize absolute addresses to compare."""
    return text


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description="Generate ujapi_generated.h from UjAPI.dll")
    ap.add_argument("--dll", required=True, help="path to UjAPI.dll")
    ap.add_argument("--disasm", default="", help="pre-generated objdump -d text file")
    ap.add_argument("--out", default=os.path.join(root, "src", "ujapi_generated.h"))
    ap.add_argument("--reg-rva", default=hex(DEFAULT_REG_RVA),
                    help="registration function RVA (default 0xA1520)")
    args = ap.parse_args()

    reg_rva = int(args.reg_rva, 0)
    data = open(args.dll, "rb").read()
    image_base, sections = parse_pe(data)

    if args.disasm:
        disasm = open(args.disasm, "r", encoding="utf-8", errors="replace").read()
    else:
        try:
            disasm = subprocess.check_output(["objdump", "-d", args.dll],
                                              text=True, errors="replace")
        except (OSError, subprocess.CalledProcessError) as exc:
            print("ERROR: cannot run objdump -d; pass --disasm <file> or install binutils")
            print(exc)
            return 1

    def rva_to_off(rva):
        for vaddr, rawptr, size in sections:
            if vaddr <= rva < vaddr + size:
                off = rawptr + (rva - vaddr)
                if 0 <= off < len(data):
                    return off
        return None

    def cstr_at_rva(rva):
        off = rva_to_off(rva)
        if off is None:
            return None
        end = data.find(b"\0", off)
        if end < 0:
            return None
        try:
            return data[off:end].decode("ascii")
        except UnicodeDecodeError:
            return None

    lines = disasm.splitlines()
    call_pat = re.compile(r"call\s+0x%x\b" % (image_base + reg_rva))
    regs = []
    for i, line in enumerate(lines):
        if not call_pat.search(line):
            continue
        name = sig = func = None
        for j in range(i - 1, max(-1, i - 50), -1):
            l = lines[j]
            m = re.search(r"mov\s+\$(0x[0-9a-fA-F]+),%edx", l)
            if m and name is None:
                name = int(m.group(1), 16)
            m = re.search(r"push\s+\$(0x[0-9a-fA-F]+)", l)
            if m and sig is None:
                sig = int(m.group(1), 16)
            m = re.search(r"mov\s+\$(0x[0-9a-fA-F]+),%eax", l)
            if m and func is None:
                func = int(m.group(1), 16)
        if name and sig and func:
            ns = cstr_at_rva(name - image_base)
            sg = cstr_at_rva(sig - image_base)
            if ns and sg:
                regs.append((ns, sg, func - image_base))

    seen = {}
    for ns, sg, rva in regs:
        if ns not in seen:
            seen[ns] = (sg, rva)

    def parse_sig(sig):
        m = re.match(r"^\((.*)\)(.*)$", sig)
        if not m:
            return None
        args_s, ret = m.group(1), m.group(2)
        types = []
        i = 0
        while i < len(args_s):
            c = args_s[i]
            if c in "IRBSC":
                types.append(c)
                i += 1
            elif c == "H":
                types.append("H")
                i += 1
                while i < len(args_s) and args_s[i] != ";":
                    i += 1
                if i < len(args_s) and args_s[i] == ";":
                    i += 1
            elif c in "V \t":
                i += 1
            else:
                i += 1
        r = ret[0] if ret and ret[0] in "IRBSCH" else 0
        return types, r

    items = []
    for name, (sig, rva) in sorted(seen.items()):
        p = parse_sig(sig)
        if not p:
            continue
        types, ret = p
        if len(types) > 12:
            print("skip >12 args:", name, sig)
            continue
        tl = ",".join("'%s'" % t for t in types)
        items.append((name, sig, rva, len(types), ret, tl))

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("// AUTO-GENERATED from UjAPI.dll native registrations (UjAPI release).\n")
        f.write("#pragma once\nnamespace db {\n")
        f.write("const NativeDef g_ujapiNatives[] = {\n")
        for name, sig, rva, argc, ret, tl in items:
            rs = ("'%s'" % ret) if ret else "0"
            f.write('    {"%s", "%s", 0x%X, %d, %s, {%s}},\n' % (
                name.replace('"', '\\"'), sig.replace('"', '\\"'), rva, argc, rs, tl))
        f.write("};\nconst int g_ujapiNativeCount = %d;\n} // namespace db\n" % len(items))
    print("Generated %s: %d natives (registered %d)" % (args.out, len(items), len(regs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
