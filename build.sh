#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin ]] || { echo 'macOS is required.' >&2; exit 1; }
export PCRE_PREFIX="${PCRE_PREFIX:-$(brew --prefix pcre)}"
export TLS_PREFIX="${TLS_PREFIX:-$(brew --prefix gnutls)}"
[[ -r "$PCRE_PREFIX/include/pcre.h" && -r "$TLS_PREFIX/include/gnutls/gnutls.h" ]] || { echo 'Need PCRE 8 and GnuTLS headers. See README.md.' >&2; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/ttbuild.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cp src/*.{c,h,cpp,inc} src/Makefile "$work/"
/usr/bin/make -C "$work" -j "${JOBS:-4}"
mkdir -p bin
/usr/bin/strip -S "$work/tt++"
/usr/bin/codesign --force --sign - "$work/tt++"
install -m 755 "$work/tt++" bin/tt++.new
mv -f bin/tt++.new bin/tt++
cp src/catalog.py bin/catalog.py
file bin/tt++
