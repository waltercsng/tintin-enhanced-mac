#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
root=$PWD
tmp=$(mktemp -d "${TMPDIR:-/tmp}/ttdemo.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
cp examples/* "$tmp/"
cd "$tmp"
export HOME="$tmp" TT_CATALOG_OFFLINE=1 TT_MATCH_THREADS=2
"$root/bin/tt++" -G -e '#read demo.tin'
