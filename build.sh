#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
panel="${PANEL_FOUNDRY_DIR:-../panel-foundry}"
game="${1:-${WRSR_GAME_DIR:-$HOME/.local/share/Steam/steamapps/common/SovietRepublic}}"
mkdir -p build
PYTHONPATH="$panel/tools" python3 extract_profile.py "$game/SOVIET64.exe" build/stockroom_profile.h
llvm-dlltool -m i386:x86-64 -d kernel32.def -l build/kernel32.lib
flags=(--target=x86_64-pc-windows-msvc -std=c++17 -I"$panel" -Ibuild -O2 -Wall -Wextra -Werror
    -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector)
clang++ "${flags[@]}" -c stockroom.cpp -o build/stockroom.obj
clang++ "${flags[@]}" -c thresholds.cpp -o build/thresholds.obj
clang++ "${flags[@]}" -c editor.cpp -o build/editor.obj
clang --target=x86_64-pc-windows-msvc -c pull.s -o build/pull.obj
lld-link /dll /noentry /nodefaultlib /machine:x64 /out:build/stockroom.dll \
    build/stockroom.obj build/thresholds.obj build/editor.obj build/pull.obj build/kernel32.lib
