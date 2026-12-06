#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
export PATH="${DEVKITPRO:-/opt/devkitpro}/tools/bin:${DEVKITARM:-/opt/devkitpro/devkitARM}/bin:$PATH"
for tool in makerom bannertool; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'Missing %s. Install its Windows executable in devkitPro/tools/bin or add it to PATH.\n' "$tool" >&2
        exit 1
    fi
done
if [[ "${1:-}" != --no-build ]]; then
    make 3dsx
fi
for f in BrickCRT-3DS.elf BrickCRT-3DS.smdh; do
    [[ -s "$f" ]] || { echo "Missing build output: $f" >&2; exit 1; }
done
mkdir -p build
rm -f build/banner.bnr build/BrickCRT-3DS.tmp.cia
bannertool makebanner -i meta/banner.png -a meta/banner.wav -o build/banner.bnr
makerom -f cia -target t -exefslogo -rsf meta/cia.rsf \
    -elf BrickCRT-3DS.elf -icon BrickCRT-3DS.smdh -banner build/banner.bnr \
    -o build/BrickCRT-3DS.tmp.cia
[[ -s build/BrickCRT-3DS.tmp.cia ]] || { echo 'CIA packaging produced no file' >&2; exit 1; }
mv -f build/BrickCRT-3DS.tmp.cia BrickCRT-3DS.cia
printf 'Built %s/BrickCRT-3DS.cia\n' "$PWD"
