#!/usr/bin/env bash
# Packs Libretro cores of a build for one platform, with their RetroArch
# information files: cores/ and info/ at the root of the archive.
#   libretro/package.sh BUILD_DIR PLATFORM NAME [SYSTEM...]
# PLATFORM is linux-*, windows-*, macos-* or android-*; the archive is
# NAME.tar.gz on Linux, NAME.zip elsewhere, in the current directory.
# SYSTEM names the cores, gbc and gba by default: the published ones.
# RavenNDS (nds), RavenN64 (n64) and Raven3DS (n3ds) are not published yet; CI
# packs each on its own as a preview.
set -euo pipefail
build=$1 platform=$2 name=$3
shift 3
systems=("$@")
[ ${#systems[@]} -gt 0 ] || systems=(gbc gba)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/cores" "$stage/info"
for system in "${systems[@]}"; do
    core="ravenemu_${system}_libretro"
    cp "$build/libretro/info/$core.info" "$stage/info/"
    case "$platform" in
        linux-*) cp "$build/libretro/$core.so" "$stage/cores/" ;;
        # Visual Studio is a multi-config generator.
        windows-*) cp "$build/libretro/Release/$core.dll" "$stage/cores/" ;;
        macos-*) cp "$build/libretro/$core.dylib" "$stage/cores/" ;;
        # RetroArch for Android names its cores *_libretro_android.so.
        android-*) cp "$build/libretro/$core.so" "$stage/cores/${core}_android.so" ;;
        *) echo "Unknown platform: $platform" >&2; exit 1 ;;
    esac
done
# Each core with its information file, nothing else.
count=$(find "$stage/cores" -type f | wc -l)
infos=$(find "$stage/info" -type f | wc -l)
if [ "$count" -ne ${#systems[@]} ] || [ "$infos" -ne ${#systems[@]} ]; then
    echo "Expected ${#systems[@]} cores and information files for $platform, found $count and $infos" >&2; exit 1
fi
case "$platform" in
    linux-*) tar -C "$stage" -czf "$name.tar.gz" cores info ;;
    *)
        archive="$PWD/$name.zip"
        if command -v zip >/dev/null; then (cd "$stage" && zip -qr "$archive" cores info)
        else (cd "$stage" && 7z a -tzip -bd "$archive" cores info >/dev/null)
        fi ;;
esac
