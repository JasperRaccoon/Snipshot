#!/usr/bin/env bash
# Install only in the current user's home directory.
set -euo pipefail
cd "$(dirname "$0")"
binary="$HOME/.local/bin/snipshot"
desktop="$HOME/.local/share/applications/snipshot.desktop"
unit="$HOME/.config/systemd/user/snipshot.service"

if [[ ${1-} == --uninstall ]]; then
    if [[ -f $unit ]]; then systemctl --user disable --now snipshot.service; fi
    rm -f "$desktop" "$unit" "$binary"
    systemctl --user daemon-reload
    exit
fi
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 5
install -Dm755 build/snipshot "$binary.new"
mv -f "$binary.new" "$binary"
install -Dm644 packaging/snipshot.service "$unit"
mkdir -p "$(dirname "$desktop")"
while IFS= read -r line; do
    printf '%s\n' "${line//@BINARY@/"$binary"}"
done < packaging/snipshot.desktop.in > "$desktop"

systemctl --user daemon-reload
systemctl --user enable snipshot.service
if systemctl --user is-active --quiet graphical-session.target; then
    systemctl --user restart snipshot.service
fi
