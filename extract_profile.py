"""Verify the native ABI used by Stockroom and generate its build profile."""

import hashlib
import json
from pathlib import Path
import re
import sys

from extract_gui import Image, require
from index_gui import labels
from capstone import x86_const as x


# The assembly bridge and storage field layout were checked against this image.
GAME_SHA256 = "3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28"

SITES = {
    "shop_pull": (0x18ADB3, "f3 42 0f 10 44 07 0c f3 0f 58 c7 42 0f 2f 44 07 08"),
    "pub_pull": (0x19CED3, "f3 41 0f 10 44 30 0c f3 0f 58 c7 41 0f 2f 44 30 08"),
    "orphanage_pull": (0x198450, "4c 8b 01 41 0f 2f 7c 38 08 0f 86 e5 00 00 00"),
    "prison_pull": (0x199B90, "4c 8b 01 41 0f 2f 7c 38 08 0f 86 e5 00 00 00"),
    "hotel_pull": (0x1EDB60, "48 8b 01 44 0f 2f 6c 03 08 0f 86 d8 00 00 00"),
    "packing_pull": (0x1DBE5C, "49 8b 08 f3 0f 58 4c 0f 0c 0f 2f 4c 0f 08"),
    "shop_storage": (0x75EE14, "e8 97 df fd ff"),
    "pub_storage": (0x75B544, "e8 67 18 fe ff"),
    "orphanage_storage": (0x76FB3A, "e8 71 d2 fc ff"),
    "prison_storage": (0x7712F1, "e8 ba ba fc ff"),
    "hotel_storage": (0x75D6EA, "e8 c1 f6 fd ff"),
    "packing_storage": (0x77762B, "e8 80 57 fc ff"),
    "warehouse_fill": (0x7546F5, "ff 15 25 d2 15 00"),
    "world_save": (0x45108E, "e8 ad 70 bb ff"),
}

FIELDS = {
    "ui_scale": 0x9DC08C,
    "font_manager": 0x9E0FC0,
    "small_font": 0x9DF338,
    "print_left_slot": 0x8B1920,
    "space_share_label": 0x7401D4,
    "alert_empty_label": 0x740283,
    "share_popup_label": 0x7440A9,
    "shop_sellers_label": 0x75DE8F,
    "shop_out_of_stock_label": 0x75DF7F,
    "shop_alert_label": 0x75E4F6,
    "resource_vector": 0xA2B270,
}


def stock_resources(image):
    """Recover the name and caption writes to each record in the native initializer."""
    names = {}
    scratch = bytearray(32)
    registers = {}
    accumulator = {x.X86_REG_RAX, x.X86_REG_EAX, x.X86_REG_AX, x.X86_REG_AL}
    caption = None
    [(start, end)] = image.ranges_by_owner[0x2BDDF0]
    for ins in image.decoder.disasm(image.code_slice(start, end - start), start):
        if ins.mnemonic == "call" and ins.operands[0].type == x.X86_OP_IMM:
            if ins.operands[0].imm == 0x46DDD0:
                token = scratch.split(b"\0", 1)[0].decode("ascii")
                require(re.fullmatch(r"[a-z0-9_]+", token) and caption is not None and token not in names,
                        f"unrecognized resource record at {ins.address:#x}: {token!r}")
                names[token] = caption
                scratch = bytearray(32)
                caption = None
            registers.clear()
        if len(ins.operands) != 2 or not ins.mnemonic.startswith("mov"):
            continue
        dest, src = ins.operands
        if src.type == x.X86_OP_IMM:
            value = (src.imm & ((1 << (dest.size * 8)) - 1)).to_bytes(dest.size, "little")
        elif src.type == x.X86_OP_MEM and src.mem.base == x.X86_REG_RIP:
            value = image.pe.get_data(ins.address + ins.size + src.mem.disp, src.size)
        elif src.type == x.X86_OP_REG:
            value = registers.get(x.X86_REG_RAX if src.reg in accumulator else src.reg)
        else:
            value = None
        if dest.type == x.X86_OP_REG:
            registers[x.X86_REG_RAX if dest.reg in accumulator else dest.reg] = value
        elif dest.type == x.X86_OP_MEM:
            if dest.mem.base == x.X86_REG_RSP and 0x60 <= dest.mem.disp < 0x80:
                offset = dest.mem.disp - 0x60
                if value:
                    scratch[offset:offset + dest.size] = value[:dest.size].ljust(dest.size, b"\0")
            if dest.mem.base == x.X86_REG_RBP and dest.mem.disp == -0x60 and src.type == x.X86_OP_IMM:
                caption = src.imm & 0xFFFFFFFF
    require(len(names) >= 61 and {"food", "eletronics", "clothes", "meat"} <= names.keys(),
            "resource initializer did not yield the native catalogue")
    return names


def main():
    executable, header = map(Path, sys.argv[1:])
    image = Image(executable, [3])
    require(hashlib.sha256(image.raw).hexdigest() == GAME_SHA256,
            "Stockroom supports the reviewed Steam 1.2.0.9 executable")
    lines = ["#pragma once", "namespace profile {"]
    for name, (rva, signature) in SITES.items():
        expected = bytes.fromhex(signature)
        require(image.code_slice(rva, len(expected)) == expected, f"{name}: code changed")
        guard = ", ".join(f"0x{byte:02x}" for byte in expected)
        lines.append(f"inline constexpr unsigned {name} = {rva:#x};")
        lines.append(f"inline constexpr unsigned char {name}_bytes[] = {{{guard}}};")
    for name, value in FIELDS.items():
        lines.append(f"inline constexpr unsigned {name} = {value:#x};")
    draw_storage = image.target(SITES["shop_storage"][0], "call")
    for name, (rva, _) in SITES.items():
        if name.endswith("_storage"):
            require(image.target(rva, "call") == draw_storage, f"{name}: storage renderer changed")
    for name in ("orphanage_pull", "prison_pull", "hotel_pull"):
        rva, signature = SITES[name]
        branch = rva + len(bytes.fromhex(signature)) - 6
        skip = image.target(branch, "jbe")
        lines.append(f"inline constexpr unsigned {name}_skip = {skip:#x};")
    lines.append(f"inline constexpr unsigned draw_storage = {draw_storage:#x};")
    lines.append(f"inline constexpr unsigned save_world_target = {image.target(SITES['world_save'][0], 'call'):#x};")
    media = executable.parent / "media_soviet"
    english, russian = (dict(labels(media / f"soviet{lang}.btf")) for lang in ("English", "Russian"))
    lines.append("inline constexpr struct { const char* name; const wchar_t* en; const wchar_t* ru; } stock_resources[] = {")
    for name, caption in stock_resources(image).items():
        en, ru = (json.dumps(table.get(caption, name).strip("\x00\r\n"), ensure_ascii=False)
                  for table in (english, russian))
        lines.append(f'    {{"{name}", L{en}, L{ru}}},')
    lines.append("};")
    lines += [
        f"inline constexpr unsigned timestamp = {image.pe.FILE_HEADER.TimeDateStamp:#x};",
        f"inline constexpr unsigned image_size = {image.pe.OPTIONAL_HEADER.SizeOfImage:#x};",
        "} // namespace profile",
        "",
    ]
    header.write_text("\n".join(lines), encoding="utf-8")


if __name__ == "__main__":
    main()
