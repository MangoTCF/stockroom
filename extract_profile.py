"""Verify the native ABI used by Stockroom and generate its build profile."""

import hashlib
from pathlib import Path
import sys

from extract_gui import Image, require


# The assembly bridge and storage field layout were checked against this image.
GAME_SHA256 = "3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28"

SITES = {
    "pull_check": (0x18ADB3, "f3 42 0f 10 44 07 0c f3 0f 58 c7 42 0f 2f 44 07 08"),
    "shop_storage": (0x75EE14, "e8 97 df fd ff"),
    "warehouse_fill": (0x7546F5, "ff 15 25 d2 15 00"),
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
}


def main():
    executable, header = map(Path, sys.argv[1:])
    image = Image(executable, [])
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
    lines.append(f"inline constexpr unsigned draw_storage = {image.target(SITES['shop_storage'][0], 'call'):#x};")
    lines += [
        f"inline constexpr unsigned timestamp = {image.pe.FILE_HEADER.TimeDateStamp:#x};",
        f"inline constexpr unsigned image_size = {image.pe.OPTIONAL_HEADER.SizeOfImage:#x};",
        "} // namespace profile",
        "",
    ]
    header.write_text("\n".join(lines), encoding="utf-8")


if __name__ == "__main__":
    main()
