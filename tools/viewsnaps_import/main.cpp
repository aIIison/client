#include "files.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/srconfigs_routes.h"

#include <cstdio>
#include <string>
#include <vector>

// viewsnaps_import <srconfigs viewsnap.cfg> <out folder>: converts srconfigs'
// routes once into the base set the client ships (src/features/viewsnaps/base,
// docs/viewsnaps-plan.md), one <map>.viewsnaps.json per map. test_viewsnaps
// checks the shipped files are exactly what this makes of
// tests/fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg.
int main( int count, char** arguments ) {
	using namespace p2sr;
	if( count != 3 ) {
		std::fprintf( stderr, "usage: viewsnaps_import <srconfigs viewsnap.cfg> <out folder>\n" );
		return 2;
	}

	std::string text;
	if( !read_file( arguments[ 1 ], text ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't read %s\n", arguments[ 1 ] );
		return 1;
	}

	const std::vector< viewsnaps::snap_route_t > routes = viewsnaps::parse_srconfigs_routes( text );
	if( routes.empty( ) || !viewsnaps::write_route_folder( arguments[ 2 ], routes, viewsnaps::srconfigs_credit ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't write %s\n", arguments[ 2 ] );
		return 1;
	}

	std::printf( "viewsnaps_import: %zu routes\n", routes.size( ) );
	return 0;
}
