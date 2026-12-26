#!/bin/sh
# A desktop start with Steam installed by Snap and the client in a folder with spaces.
set -eu
root="$(mktemp -d)"
trap 'rm -rf "$root"' EXIT
export HOME="$root/home" XDG_DATA_HOME="$root/data"
export client="$root/Client Folder"
apps="$HOME/snap/steam/common/.local/share/Steam/steamapps"
game="$apps/common/Portal 2"
mkdir -p "$game" "$client"
cp "$1" "$2" "$client/"
echo '"AppState" { "installdir" "Portal 2" }' >"$apps/appmanifest_620.acf"

# Ask the 32-bit loader what it would load with the environment the game received.
cat >"$game/portal2.sh" <<'GAME'
#!/bin/sh
echo "$@"
LD_TRACE_LOADED_OBJECTS=1 exec "$client/p2sr"
GAME
chmod +x "$game/portal2.sh"
"$client/p2sr" -p2sr_safe >"$root/log"
grep -F -- '-game portal2' "$root/log"
grep -F -- '-p2sr_safe' "$root/log"
grep -F "$client/p2sr_core.so" "$root/log"
