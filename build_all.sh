#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

PROFILE="${1:-}"
if [ -z "$PROFILE" ]; then
    echo "========================================="
    echo "  HyperVM All-in-One Builder"
    echo "========================================="
    echo "  1) los16       - LineageOS 16.0 (Android 9, recommended first test)"
    echo "  2) los18       - LineageOS 18.1 (Android 11)"
    echo "  3) los19_gapps - LineageOS 19.1 (Android 12L + MindTheGApps + Magisk)"
    read -r -p "Choose ROM profile [1-3] (default 1): " choice
    case "${choice:-1}" in
        1|los16) PROFILE="los16" ;;
        2|los18) PROFILE="los18" ;;
        3|los19_gapps) PROFILE="los19_gapps" ;;
        *) echo "Invalid choice: $choice" >&2; exit 1 ;;
    esac
fi

mkdir -p dist

echo "[1/3] Compiling HyperVM-debug.apk..."
if [ -x "./gradlew" ]; then
    ./gradlew assembleDebug --no-daemon
else
    gradle assembleDebug --no-daemon
fi
cp app/build/outputs/apk/debug/app-debug.apk dist/HyperVM-debug.apk

echo "[2/3] Downloading & patching ROM profile: $PROFILE..."
python3 tools/rom_builder.py --profile "$PROFILE" --work-dir build_rom_work --out-dir dist

echo "[3/3] Packaging .7z bundle into dist/..."
python3 tools/pack_release.py \
    --profile "$PROFILE" \
    --apk dist/HyperVM-debug.apk \
    --rom "dist/rootfs_${PROFILE}.img.gz" \
    --out-dir dist

echo ""
echo "Done! Check dist/:"
ls -lh dist/
