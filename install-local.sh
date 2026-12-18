#!/bin/bash
set -euo pipefail
cd /home/ismail/Work/corvus
stamp=$(date +%Y%m%d-%H%M%S)
icon="$HOME/.local/share/icons/hicolor/scalable/apps/corvus.svg"
for target in "$icon" "$HOME/.local/bin/corvus" "$HOME/.local/share/applications/corvus.desktop"; do
  if [[ -e "$target" || -L "$target" ]]; then cp -a "$target" "$target.bak-$stamp"; fi
done
# Replace atomically so an open editor can keep running safely.
install -Dm755 build/corvus "$HOME/.local/bin/.corvus-new-$$"
mv -f "$HOME/.local/bin/.corvus-new-$$" "$HOME/.local/bin/corvus"
install -Dm644 pkgbuild/corvus.svg "$icon"
mkdir -p "$HOME/.local/share/applications"
sed "s|^Icon=.*|Icon=$icon|;s|^Exec=.*|Exec=$HOME/.local/bin/corvus %f|" pkgbuild/corvus.desktop > "$HOME/.local/share/applications/corvus.desktop"
update-desktop-database "$HOME/.local/share/applications"
echo 'Installed custom Corvus for this user.'
