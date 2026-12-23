#include "files.h"
#include "viewsnaps/srconfigs_routes.h"
#include "viewsnaps/viewsnaps_base.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// viewsnaps_import <srconfigs viewsnap.cfg> <out folder> <commit> <committed at>:
// converts srconfigs' routes once into the base set the client ships
// (src/features/viewsnaps/base, docs/viewsnaps-plan.md), one
// <map>.viewsnaps.json per map and the upstream.json naming the srconfigs
// commit (40 hex digits) and its committer date (unix seconds). The online
// update writes the same from a newer commit. test_viewsnaps checks the
// shipped files are exactly what this makes of
// tests/fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg.
int main( int count, char** arguments ) {
	using namespace p2sr;

	if( count != 5 ) {
		std::fprintf( stderr,
		              "usage: viewsnaps_import <srconfigs viewsnap.cfg> <out folder> <commit> <committed at>\n" );

		return 2;
	}

	const upstream::commit_t commit{ arguments[ 3 ], std::atoll( arguments[ 4 ] ) };
	if( !upstream::is_commit( commit.m_commit ) || commit.m_committed_at <= 0 ) {
		std::fprintf( stderr,
		              "viewsnaps_import: the commit must be 40 lowercase hex digits and its date unix seconds\n" );

		return 2;
	}

	std::string text;

	if( !read_file( arguments[ 1 ], text ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't read %s\n", arguments[ 1 ] );
		return 1;
	}

	const std::vector< viewsnaps::snap_route_t > routes = viewsnaps::parse_srconfigs_routes( text );
	if( routes.empty( ) || !viewsnaps::write_base( routes, commit, arguments[ 2 ] ) ) {
		std::fprintf( stderr, "viewsnaps_import: can't write %s\n", arguments[ 2 ] );
		return 1;
	}

	std::printf( "viewsnaps_import: %zu routes\n", routes.size( ) );
	return 0;
}
