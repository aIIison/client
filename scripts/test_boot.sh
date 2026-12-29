#!/bin/sh
# Starts p2sr as a player's desktop and Steam do, without the game: in a made-up home folder with Steam from Snap, whose
# portal2.sh writes down its arguments and its environment, and with the client in a folder with spaces. Then the starts
# that fail, each of which has to say why in a dialog: a made-up zenity writes that down.
#
#   sh scripts/test_boot.sh <p2sr> <p2sr_core.so>
set -eu
root="$(mktemp -d)"
trap 'rm -rf "$root"' EXIT
export HOME="$root/home" XDG_DATA_HOME="$root/data" root
export client="$root/Client Folder"
unset LD_PRELOAD LD_LIBRARY_PATH STEAM_RUNTIME SYSTEM_PATH SteamAppId SteamGameId PRESSURE_VESSEL_FILESYSTEMS_RW DISPLAY WAYLAND_DISPLAY
apps="$HOME/snap/steam/common/.local/share/Steam/steamapps"
game="$apps/common/Portal 2"
runtime="$apps/common/SteamLinuxRuntime/steam-runtime"
mkdir -p "$game" "$runtime" "$client" "$root/bin" "$root/runtime_bin"
cp "$1" "$2" "$client/"
echo '"AppState" { "installdir" "Portal 2" }' >"$apps/appmanifest_620.acf"

# asks the 32-bit loader, too, what it would load with the environment the game received.
cat >"$game/portal2.sh" <<'GAME'
#!/bin/sh
echo "arguments: $*"
env
LD_TRACE_LOADED_OBJECTS=1 "$client/p2sr"
GAME
# what Steam's own run.sh does to a program's environment. its zenity doesn't run outside of the runtime.
cat >"$runtime/run.sh" <<'RUNTIME'
#!/bin/sh
export STEAM_RUNTIME="${0%/*}" SYSTEM_PATH="${SYSTEM_PATH:-$PATH}" PATH="$root/runtime_bin:$PATH"
exec "$@"
RUNTIME
printf '#!/bin/sh\nexit 127\n' >"$root/runtime_bin/zenity"
printf '#!/bin/sh\necho "$@" >"$root/dialog"\n' >"$root/bin/zenity"
printf '#!/bin/sh\nwhile [ "$1" != -- ]; do shift; done\nshift\nexec "$@"\n' >"$root/steam_tool"
chmod +x "$game/portal2.sh" "$runtime/run.sh" "$root/bin/zenity" "$root/runtime_bin/zenity" "$root/steam_tool"
PATH="$root/bin:$PATH"

fail() {
	echo "$1:" >&2
	cat "$2" >&2
	exit 1
}

# starts p2sr with these arguments: the game gets the ones in $expected, and what it needs from the client.
starts() {
	"$client/p2sr" "$@" >"$root/log" 2>&1 || fail "p2sr $* failed" "$root/log"

	for line in "arguments: $expected" "SteamAppId=620" "LD_PRELOAD=p2sr_core.so" "$client/p2sr_core.so" \
		"PRESSURE_VESSEL_FILESYSTEMS_RW=$client:$XDG_DATA_HOME/p2sr-client"; do
		grep -qF -- "$line" "$root/log" || fail "p2sr $*: the game doesn't get \"$line\"" "$root/log"
	done
}

# starts p2sr with the arguments after the first, which is what the dialog has to say.
refuses() {
	reason="$1"
	shift
	rm -f "$root/dialog"
	if "$client/p2sr" "$@" >"$root/log" 2>&1; then fail "p2sr $* started" "$root/log"; fi
	grep -qF -- "$reason" "$root/dialog" || fail "p2sr $*: no dialog says \"$reason\"" "$root/log"
}

# the applications menu's two entries. Steam's runtime is in front of the game.
expected="-novid -nomenuvid -vulkan -game portal2"
starts
grep -qF "STEAM_RUNTIME=$runtime" "$root/log" || fail "the game isn't in Steam's runtime" "$root/log"
expected="$expected -p2sr_safe"
starts -p2sr_safe

# the log of the start before is still there, also where p2sr had to start itself again in Steam's runtime.
previous="$XDG_DATA_HOME/p2sr-client/logs/p2sr.previous.log"
grep -qF "portal2.sh -novid" "$previous" || fail "the log of the start before is lost" "$previous"

# "p2sr %command%", with Steam's wrappers in front of the game.
export SteamAppId=620
expected="-novid -nomenuvid -vulkan -game portal2 -steam +map x"
starts "$root/steam_tool" SteamLaunch AppId=620 -- "$root/steam_tool" --verb=waitforexitandrun -- "$game/portal2.sh" -game portal2 -steam +map x

# Steam closed: no process can have this number.
mkdir "$HOME/.steam"
echo 4194305 >"$HOME/.steam/steam.pid"
refuses "Steam isn't running"
SteamGameId=620 starts "$game/portal2.sh" -game portal2 -steam +map x
rm "$HOME/.steam/steam.pid"

# Steam's line for Proton, the game installed for Proton alone, and no game.
refuses "Linux version" "$root/steam_tool" SteamLaunch AppId=620 -- /steam/proton waitforexitandrun "$game/portal2.exe" -game portal2
mv "$game/portal2.sh" "$game/portal2.exe"
refuses "Linux version"
rm "$game/portal2.exe"
refuses "Portal 2 wasn't found"

echo "p2sr starts the game, or says why it can't: ok"
