#!/bin/sh
# Fails when a file needs a newer glibc than the oldest one the client supports: an older system's
# loader refuses such a file before its first line runs, and the player sees nothing.
#
#   sh scripts/check_glibc.sh <version> <file>...
set -eu

limit="$1"
shift
code=0

for file in "$@"; do
	versions="$(objdump -T "$file" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -uV)"
	newest="$(printf '%s\n' "$versions" | tail -n 1)"

	# no version at all means that the file wasn't read.
	if [ -z "$newest" ]; then
		echo "$file: no glibc version found" >&2
		exit 1
	fi

	if [ "$(printf '%s\n%s\n' "$limit" "$newest" | sort -V | tail -n 1)" != "$limit" ]; then
		echo "$file needs glibc $newest, but $limit is the newest allowed; it asks for:" >&2
		objdump -T "$file" | grep "GLIBC_$newest" >&2
		code=1
	else
		echo "$file: glibc $newest"
	fi
done

exit "$code"
