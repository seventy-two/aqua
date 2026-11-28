#!/bin/sh
# Install AquaAqua for the current user (Steam Deck / Linux x86-64) and add it to Steam.
#
# Run it from the extracted AquaAqua folder:   ./install.sh
# It copies the app to ~/Applications/AquaAqua (override with AQUA_INSTALL_DIR), adds an application-menu
# entry and, on SteamOS, adds AquaAqua to Steam as a non-Steam game. It never touches your game data: put your
# Ridge Racer V (USA) .chd in ~/.local/share/AquaAqua/ or choose it on first launch.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
dest=${AQUA_INSTALL_DIR:-$HOME/Applications/AquaAqua}
data=${XDG_DATA_HOME:-$HOME/.local/share}
apps="$data/applications"

[ -x "$here/bin/AquaAqua" ] || { echo "install.sh: run it from the extracted AquaAqua folder (bin/AquaAqua not found)" >&2; exit 1; }

if [ "$here" != "$dest" ]; then
    mkdir -p "$dest"
    cp -a "$here"/. "$dest"/
fi
mkdir -p "$apps" "$data/AquaAqua"

cat > "$apps/aqua.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=AquaAqua
Comment=Ridge Racer V (USA), native port
Exec="$dest/AquaAqua"
Icon=$dest/share/aqua.png
Terminal=false
Categories=Game;
DESKTOP
chmod 644 "$apps/aqua.desktop"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$apps" >/dev/null 2>&1 || true

echo "AquaAqua installed in $dest"
if command -v steamos-add-to-steam >/dev/null 2>&1; then
    steamos-add-to-steam "$apps/aqua.desktop" && echo "Added to Steam: restart Steam or switch to Game Mode to see it." \
        || echo "Could not add it to Steam automatically: in Steam choose Games > Add a Non-Steam Game and pick AquaAqua."
else
    echo "To play from Steam: Games > Add a Non-Steam Game to My Library > AquaAqua."
fi
echo "Put your Ridge Racer V (USA) .chd in $data/AquaAqua/ (or pick it on the first launch)."
