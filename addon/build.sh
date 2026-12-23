#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Tostmann
#
# Baut das AddOn-Archiv für OpenCCU.  Das Hilfsprogramm wird statisch für
# beide Architekturen übersetzt; das braucht zig (als C-Compiler, bringt musl
# mit):
#
#   pip install ziglang==0.13.0
#   addon/build.sh AUSGABEORDNER docs/firmware
#
# Mit ZIG lässt sich ein anderer Aufruf angeben, voreingestellt ist
# "python3 -m ziglang".
set -eu
mkdir -p "${1:?output directory missing}"
OUT=$(cd "$1" && pwd)
FIRMWARE=$(cd "${2:?firmware directory missing}" && pwd)
cd "$(dirname "$0")"
ZIG=${ZIG:-python3 -m ziglang}
VERSION=$(cat VERSION)
TREE="$OUT/tree"

rm -rf "$TREE"
mkdir -p "$TREE/bin" "$TREE/firmware"
for arch in aarch64 x86_64; do
  # shellcheck disable=SC2086
  $ZIG cc -target "${arch}-linux-musl" -std=gnu11 -Os -static -s \
    -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Werror \
    -DHMXIAO_VERSION="\"${VERSION}\"" -o "$TREE/bin/hmxiao.${arch}" src/*.c -lm &
done
cp -r package/. "$TREE"
cp VERSION "${LICENSE:-../LICENSE}" "$TREE"
cp "$FIRMWARE"/* "$TREE/firmware"
wait
for arch in aarch64 x86_64; do [ -s "$TREE/bin/hmxiao.${arch}" ]; done

chmod -R u=rwX,go=rX "$TREE"
chmod 755 "$TREE/update_script" "$TREE/rc.d/hmxiao"
# OpenCCU prüft die Prüfsummen vor der Installation.
(cd "$TREE" && find . -type f ! -name '*.sha256' | LC_ALL=C sort | xargs sha256sum >hmxiao.sha256)
tar -C "$TREE" --sort=name --owner=0 --group=0 --numeric-owner --mtime="@${SOURCE_DATE_EPOCH:-0}" \
  -cf - . | gzip -9n >"$OUT/hmxiao-addon-${VERSION}.tar.gz"
rm -rf "$TREE"
ls -l "$OUT/hmxiao-addon-${VERSION}.tar.gz"
