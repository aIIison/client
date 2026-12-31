#!/bin/sh
# Checks scripts/get.sh (#1986) on made-up releases in a temp folder, with a
# home folder of its own: it installs the newest full release that has a Linux
# package, a test version only while there is none, and one whose checksum is
# wrong or missing leaves nothing behind.
set -eu

scripts="$(cd "$(dirname "$0")" && pwd)"
root="$(mktemp -d)"
trap 'rm -rf "$root"' EXIT

export HOME="$root/home" XDG_DATA_HOME=""
client="$HOME/.local/share/p2sr-client"
mkdir "$HOME"

fail() {
	echo "$1" >&2
	exit 1
}

# a release in a folder of its own: a package whose version.txt names it, and its checksums.
make_release() {
	name="p2sr-client-$1-linux-x86.tar.gz"
	mkdir -p "$root/$1" "$root/package-$1"
	for file in p2sr p2sr_core.so version.txt; do
		echo "$1" >"$root/package-$1/$file"
	done
	cp "$scripts/install.sh" "$root/package-$1/"
	tar -czf "$root/$1/$name" -C "$root/package-$1" .
	(cd "$root/$1" && sha256sum "$name" >SHA256SUMS.txt)
}

# GitHub's list, as far as get.sh reads it, with the releases given, newest first.
list_releases() {
	echo '[ { "browser_download_url": "file:///run-saves/vault.sav" },' >"$root/releases.json"
	for version in "$@"; do
		echo "{ \"browser_download_url\": \"file://$root/$version/p2sr-client-$version-linux-x86.tar.gz\" }," >>"$root/releases.json"
	done
	echo '{} ]' >>"$root/releases.json"
}

run_get() {
	P2SR_RELEASES="file://$root/releases.json" sh "$scripts/get.sh" >"$root/output.txt" 2>&1
}

# get.sh has to fail, and say why with the words given.
refuses() {
	if run_get; then fail "it installed what it should refuse ($1)"; fi
	grep -q "$1" "$root/output.txt" || fail "it doesn't say \"$1\": $(cat "$root/output.txt")"
	[ ! -e "$client" ] || fail "a refused package left files in $client"
}

make_release 0.1.0
make_release 0.2.0

# no Linux package, a damaged one, and one without its checksum.
list_releases
refuses "no Linux package"
list_releases 0.2.0 0.1.0
echo damaged >>"$root/0.2.0/p2sr-client-0.2.0-linux-x86.tar.gz"
refuses "arrived damaged"
echo "" >"$root/0.2.0/SHA256SUMS.txt"
refuses "no checksum"

# get.sh has to install the version given.
installs() {
	run_get || fail "$1 wasn't installed: $(cat "$root/output.txt")"
	[ "$(cat "$client/version.txt")" = "$1" ] || fail "$(cat "$client/version.txt") is installed instead of $1"
}

# only test versions: the newest of them.
make_release 0.1.0-beta.1
make_release 0.1.0-beta.2
list_releases 0.1.0-beta.2 0.1.0-beta.1
installs 0.1.0-beta.2

# the newest full release over it, though a newer test version is out.
make_release 0.2.0
make_release 0.3.0-beta.1
list_releases 0.3.0-beta.1 0.2.0 0.1.0 0.1.0-beta.2
installs 0.2.0
[ -f "$HOME/.local/share/applications/p2sr-client.desktop" ] || fail "the applications menu has no entry"

echo "get.sh installs the newest full release and refuses a damaged one: ok"

# a shortcut into a game folder must not get past the check, even when the target is new.
mkdir -p "$root/game/sub"
touch "$root/game/portal2.sh"
ln -s "$root/game/sub" "$root/alias"
for path in "$root/game/sub/client" "$root/alias/client"; do
	if sh "$root/package-0.2.0/install.sh" "$path" >"$root/output.txt" 2>&1; then fail "installed inside the game"; fi
	[ ! -e "$root/game/sub/client" ] || fail "created a folder inside the game"
done

# follow the printed command for a second installation. the default one stays.
second="$root/Player's Client"
sh "$root/package-0.2.0/install.sh" "$second" >"$root/output.txt"
sed -n 's/^.*To uninstall, run: //p' "$root/output.txt" | sh
[ ! -e "$second/p2sr" ] && [ -f "$client/p2sr" ] || fail "removed the wrong installation"
