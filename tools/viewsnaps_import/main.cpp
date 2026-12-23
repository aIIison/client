#include "files.h"
#include "viewsnaps/srconfigs_routes.h"
#include "viewsnaps/viewsnaps_base.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// viewsnaps_import <srconfigs viewsnap.cfg> <out folder> <commit> <committed at>: converts srconfigs' routes into the
// base set the client ships (src/features/viewsnaps/base, docs/viewsnaps-plan.md), as the online update does from a
// newer commit. <commit> is 40 hex digits, <committed at> its committer date in unix seconds. test_viewsnaps checks
// the shipped files are exactly what this makes of tests/fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg.
int main( int count, char** arguments ) {
	using namespace p2sr;

	// all four arguments, or the usage.
	if( count != 5 ) {
		std::fprintf( stderr,
		              "usage: viewsnaps_import <srconfigs viewsnap.cfg> <out folder> <commit> <committed at>\n" );

		return 2;
	}

	// the commit and its date name the shipped set.
	const upstream::commit_t commit{ arguments[ 3 ], std::atoll( arguments[ 4 ] ) };

	if( !upstream::valid_commit( commit.m_commit ) || commit.m_committed_at <= 0 ) {
		std::fprintf( stderr,
		              "viewsnaps_import: the commit must be 40 lowercase hex digits and its date unix seconds\n" );

		return 2;
	}

	// read the config, convert its routes and write the files.
	std::string text;

	if( !read_file( arguments[ 1 ], text ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't read %s\n", arguments[ 1 ] );
		return 1;
	}

	const std::vector< viewsnaps::snap_route_t > routes = viewsnaps::parse_srconfigs_routes( text );

	// nothing converted counts as a failure too.
	if( routes.empty( ) || !viewsnaps::write_base( routes, commit, arguments[ 2 ] ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't write %s\n", arguments[ 2 ] );
		return 1;
	}

	std::printf( "viewsnaps_import: %zu routes\n", routes.size( ) );
	return 0;
}
