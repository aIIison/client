#!/bin/sh
# The preloaded core must never supply the game's C++ runtime. Check each binary against its public interface.
set -eu
export LC_ALL=C

check_exports() {
	file="$1"
	shift
	names="$(nm -D --defined-only --just-symbols "$file")"
	actual="$(printf '%s\n' "$names" | sort)"
	expected="$(printf '%s\n' "$@" | sort)"
	if [ "$actual" != "$expected" ]; then
		echo "$file: expected these exports:" >&2
		echo "$expected" >&2
		echo "found:" >&2
		echo "$actual" >&2
		exit 1
	fi
}

check_exports "$1" __libc_start_main p2sr_core_version vkNegotiateLoaderLayerInterfaceVersion
# glibc's startup object can publish this marker from an executable.
boot="$(nm -D --defined-only --just-symbols "$2")"
case "$boot" in
	''|_IO_stdin_used) ;;
	*)
		echo "$2: unexpected boot program exports: $boot" >&2
		exit 1
		;;
esac
shift 2
for mod in "$@"; do
	check_exports "$mod" p2sr_mod_init
done
