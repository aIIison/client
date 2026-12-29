#!/bin/sh
# Installs the newest P2SR Client on Linux without a download by hand (#1986):
# it gets the newest published package from GitHub, test versions too, checks
# it against the release's checksums and runs the install.sh inside it, which
# says where the client goes. Running it again updates the client.
#
#   curl -fsSL https://raw.githubusercontent.com/aIIison/client/main/scripts/get.sh | sh
#
# Install-P2SR-Client.desktop runs the same line with a double-click.
# P2SR_RELEASES sets the address of the list of releases (tests).
set -eu

releases="${P2SR_RELEASES:-https://api.github.com/repos/aIIison/client/releases?per_page=30}"

fail() {
	echo "P2SR Client wasn't installed: $1" >&2
	exit 1
}

# writes what is at an address to a file.
download() {
	if command -v curl >/dev/null; then
		curl -fsSL -o "$2" "$1"
	else
		wget -qO "$2" "$1"
	fi
}

# everything is in here, so a script that was cut off on its way does nothing.
main() {
	command -v curl >/dev/null || command -v wget >/dev/null || fail "it needs curl or wget."

	folder="$(mktemp -d)"
	trap 'rm -rf "$folder"' EXIT

	# GitHub lists the newest release first; one without a Linux package (the run saves) is passed over.
	download "$releases" "$folder/releases.json" || fail "GitHub didn't send its list of releases. It answers an address only 60 times an hour, so try again later."
	found="$(grep -o '"browser_download_url": *"[^"]*/p2sr-client-[^"/]*-linux-x86\.tar\.gz' "$folder/releases.json" | head -n 1)"
	package="${found##*\"}"
	[ -n "$package" ] || fail "GitHub lists no Linux package."
	name="${package##*/}"

	echo "Downloading $name..."
	download "$package" "$folder/$name" || fail "$package couldn't be downloaded."
	download "${package%/*}/SHA256SUMS.txt" "$folder/SHA256SUMS.txt" || fail "the release's checksums couldn't be downloaded."

	grep "[ *]$name\$" "$folder/SHA256SUMS.txt" >"$folder/checksum.txt" || fail "the release has no checksum for $name."
	(cd "$folder" && sha256sum -c checksum.txt >/dev/null 2>&1) || fail "$name arrived damaged. Try again."

	mkdir "$folder/package"
	tar -xzf "$folder/$name" -C "$folder/package"
	sh "$folder/package/install.sh"
}

main
