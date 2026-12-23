#include "triggers/triggers.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// triggers_import <portal2-mtriggers checkout> <commit> <committed at> <out folder>:
// converts the community set into the <map>.triggers.json files and the
// upstream.json the client ships (scripts/triggers_base.ps1 runs it;
// docs/triggers.md). <committed at> is the commit's committer date in unix
// seconds (git show -s --format=%ct).
int main( int count, char** arguments ) {
	using namespace p2sr;

	// all four arguments, or the usage.
	if( count != 5 ) {
		std::fprintf( stderr,
		              "usage: triggers_import <portal2-mtriggers checkout> <commit> <committed at> <out folder>\n" );

		return 2;
	}

	// the commit and its date name the shipped set.
	const triggers::upstream_commit_t commit{ arguments[ 2 ], std::strtoll( arguments[ 3 ], nullptr, 10 ) };

	if( !triggers::valid_commit( commit.m_commit ) || commit.m_committed_at <= 0 ) {
		std::fprintf( stderr, "triggers_import: %s at %s is not a full commit and a unix time\n", arguments[ 2 ],
		              arguments[ 3 ] );

		return 2;
	}

	// convert the checkout and write the files.
	std::vector< triggers::trigger_set_t > sets;
	std::string                            error;

	if( !triggers::import_upstream( arguments[ 1 ], arguments[ 2 ], sets, error ) ||
	    !triggers::write_base( sets, commit, arguments[ 4 ], error ) ) {
		std::fprintf( stderr, "triggers_import: %s\n", error.c_str( ) );
		return 1;
	}

	// count the maps the sets cover.
	std::size_t maps = 0;

	for( const triggers::trigger_set_t& set : sets )
		maps += set.m_maps.size( );

	std::printf( "triggers_import: %zu categories, %zu map files\n", sets.size( ), maps );
	return 0;
}
