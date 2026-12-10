#!/usr/bin/env bash
# server plugin block on Linux (#942): builds a harmless 32-bit test plugin
# into /tmp/p2sr_test_plugin, whose constructor writes a marker file there if
# the module is ever opened, then runs tests/game/plugin_load_block.cfg, which
# types plugin_load for it. Pass the command that runs a game test with a cfg
# (the game_test.ps1 line for this machine) as the arguments; the cfg's path
# is appended. Then it reads the client's log: p2sr_status lists the plugin
# as blocked, and the marker doesn't exist. Exit code 0 when every check
# holds, 1 when one doesn't, 2 when it can't run.
#
#   tests/game/plugin_load_block.sh pwsh scripts/game_test.ps1 -KeepData -Script
set -u
here=$(cd "$(dirname "$0")" && pwd)
folder=/tmp/p2sr_test_plugin
[ "$#" -gt 0 ] || { echo 'usage: plugin_load_block.sh <game test command…>'; exit 2; }
command -v gcc > /dev/null || { echo 'skipped: no gcc'; exit 2; }

rm -rf "$folder" && mkdir -p "$folder"
cat > "$folder/plugin.c" << EOF
#include <stdio.h>
__attribute__(( constructor )) static void opened( void ) {
	FILE* marker = fopen( "$folder/loaded", "w" );
	if( marker )
		fclose( marker );
}
void* CreateInterface( const char* name, int* code ) {
	if( code )
		*code = 1;
	return 0;
}
EOF
gcc -m32 -shared -fPIC -o "$folder/p2sr_test_plugin.so" "$folder/plugin.c" || { echo 'skipped: no 32-bit gcc'; exit 2; }

output=$("$@" "$here/plugin_load_block.cfg" 2>&1)
status=$?
echo "$output" | grep -E 'server plugins:|test (PASS|FAIL)|user data kept'
failures=0
check( ) { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; failures=$(( failures + 1 )); fi; }
check "$status" 'the game test passed'
echo "$output" | grep -q 'server plugins: blocked 1: p2sr_test_plugin (/tmp/p2sr_test_plugin/p2sr_test_plugin)'; check $? 'p2sr_status lists it as blocked'
[ ! -e "$folder/loaded" ]; check $? 'the plugin module was never opened'
rm -rf "$folder"
[ "$failures" = 0 ] || exit 1
echo PASS
