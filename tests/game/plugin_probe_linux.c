// plugin_block.ps1 compiles a temporary copy. Opening the module leaves a marker beside that copy,
// even if the engine then rejects the module for having no plugin interface.
#include <stdio.h>

__attribute__( ( constructor ) ) static void note_load( void ) {
	FILE* marker = fopen( __FILE__ ".loaded", "w" );
	if( marker )
		fclose( marker );
}
