#!/bin/sh
# Installs P2SR Client on Linux: copies the folder this script sits in (the
# extracted package) into the client's own folder and adds two entries to the
# applications menu, P2SR Client and Safe mode of P2SR Client, which start
# Portal 2 through the client. The client finds the game through Steam, so
# nothing is written to the game folder or to Steam. Run from the client's
# own folder, it only writes the entries (scripts/install.ps1 does that after
# installing a build). Running it again updates the client in place; the
# user data folder is never touched.
#
#   sh install.sh [folder]                install or update (default ~/.local/share/p2sr-client)
#   sh install.sh --uninstall [folder]    remove the entries and the client folder
#
# P2SR_APPLICATIONS sets the folder the entries go in (tests); by default the
# applications folder in XDG_DATA_HOME.
set -eu

uninstall=0
if [ "${1:-}" = "--uninstall" ]; then
	uninstall=1
	shift
fi
# XDG_DATA_HOME counts only as an absolute path, as the client reads it.
data="$HOME/.local/share"
case "${XDG_DATA_HOME:-}" in /*) data="$XDG_DATA_HOME" ;; esac
# by default the client folder is also the user data folder, whose mods/ and
# triggers/ hold the player's own files next to the client's.
user_data="$data/p2sr-client"
# Resolve links before checking parents, even when the last folders don't exist yet.
target="$(realpath -m -- "${1:-$user_data}")"
applications="${P2SR_APPLICATIONS:-$data/applications}"
source="$(realpath -- "$(dirname -- "$0")")"
entry="$applications/p2sr-client.desktop"
safe_entry="$applications/p2sr-client-safe.desktop"

folder="$target"
while [ -n "$folder" ] && [ "$folder" != "/" ]; do
	if [ -e "$folder/portal2.sh" ] || [ -e "$folder/portal2_linux" ] || [ -e "$folder/portal2.exe" ]; then
		echo "$target is inside the Portal 2 install at $folder; install the client outside the game." >&2
		exit 1
	fi
	folder="$(dirname "$folder")"
done

if [ "$uninstall" = 1 ]; then
	rm -f "$entry" "$safe_entry"
	# only a folder that holds the client, never one it was pointed at by mistake.
	if [ -f "$target/p2sr" ]; then
		cd /
		if [ "$target" = "$(realpath -m -- "$user_data")" ]; then
			# the client's own files; the player's settings, runs, mods and triggers stay.
			for name in p2sr p2sr_core.so p2sr_splash version.txt README.md LICENSE.txt THIRD_PARTY_NOTICES.md p2sr.png install.sh ui viewsnaps/base dxvk saves splash update; do
				rm -rf "${target:?}/$name"
			done
			echo "Removed P2SR Client and its menu entries. Your settings, runs, mods and triggers stay in $target; delete that folder to remove them too."
			exit 0
		fi
		rm -rf "$target"
	fi
	echo "Removed P2SR Client from $target and its menu entries. Portal 2 and Steam weren't changed; your settings and runs stay in the user data folder."
	exit 0
fi

if [ ! -f "$source/p2sr" ] || [ ! -f "$source/p2sr_core.so" ]; then
	echo "p2sr and p2sr_core.so were not found next to install.sh; run it from the extracted package." >&2
	exit 1
fi

mkdir -p -- "$target"
if [ "$source" != "$target" ]; then
	# the package's folders replace the ones an older install left; in mods/
	# triggers/ and viewsnaps/, which may be the player's too, only what the
	# package has.
	for name in ui dxvk saves splash; do
		rm -rf "${target:?}/$name"
	done
	for name in mods triggers viewsnaps; do
		for item in "$source/$name"/*; do
			if [ -e "$item" ]; then
				rm -rf "${target:?}/$name/$(basename "$item")"
			fi
		done
	done
	# written over in place, the binaries would crash a game that is running with them.
	rm -f "$target/p2sr" "$target/p2sr_core.so" "$target/p2sr_splash"
	cp -R "$source/." "$target/"
fi
chmod +x "$target/p2sr" "$target/install.sh"
# the startup film's player, when the package has one.
if [ -f "$target/p2sr_splash" ]; then
	chmod +x "$target/p2sr_splash"
fi

# a quoted Exec argument escapes " ` $ and \ with a backslash, and the file
# format escapes every backslash once more.
program="$(printf '%s' "$target/p2sr" | sed 's/\\/\\\\\\\\/g; s/["`$]/\\\\&/g')"
mkdir -p "$applications"
write_entry() {
	cat >"$1" <<EOF
[Desktop Entry]
Type=Application
Name=$2
Comment=$3
Exec="$program"$4
Icon=$target/p2sr.png
Terminal=false
Categories=Game;
EOF
}
write_entry "$entry" "P2SR Client" "Start Portal 2 with P2SR Client" ""
# named so that typing "p2sr" in GNOME's search finds the client first.
write_entry "$safe_entry" "Safe mode of P2SR Client" "Start Portal 2 with P2SR Client and every mod off" " -p2sr_safe"
# the class of the game's window (src/os/taskbar_linux.cpp), for the desktop to know the running game as this entry.
echo "StartupWMClass=p2sr-client" >>"$entry"

version=""
if [ -f "$target/version.txt" ]; then
	version=" $(head -n 1 "$target/version.txt")"
fi
echo "Installed P2SR Client$version into $target."
echo "Start it with P2SR Client in your applications menu; Safe mode of P2SR Client starts it with every mod off."
echo "To have it in your Steam library too, add $target/p2sr in Steam with Games > Add a Non-Steam Game to My Library."
# quote the folder for the shell, including any single quotes in its name.
quoted="$(printf '%s' "$target" | sed "s/'/'\\\\''/g")"
printf "Portal 2 and Steam weren't changed. To uninstall, run: sh '%s/install.sh' --uninstall '%s'\n" "$quoted" "$quoted"
