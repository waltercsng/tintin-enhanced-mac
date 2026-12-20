#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp" ZDOTDIR="$tmp"
mkdir "$tmp/official"
touch "$tmp/official/tt++"
chmod +x "$tmp/official/tt++"
printf 'export PATH="$HOME/official:$PATH"' > "$tmp/.zshrc"
cp "$tmp/.zshrc" "$tmp/original"
python3 install.py "$@"
exe=$(zsh -f -c 'source "$HOME/.zshrc"; command -v tt++')
[[ "$exe" == "$tmp/.local/share/tintin-enhanced/bin/tt++" ]]
python3 tests/smoke.py "$exe"
python3 install.py --uninstall
cmp "$tmp/original" "$tmp/.zshrc"
[[ $(zsh -f -c 'source "$HOME/.zshrc"; command -v tt++') == "$tmp/official/tt++" ]]
echo 'PASS isolated installation and rollback'
