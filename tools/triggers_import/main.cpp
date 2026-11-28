#include "files.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

// triggers_import <portal2-mtriggers checkout> <commit> <out folder>: converts
// the community set into the <map>.triggers.json files the client ships
// (scripts/triggers_base.ps1 runs it; docs/triggers.md).
int main( int count, char** arguments ) {
	using namespace p2sr;
	if( count != 4 ) {
		std::fprintf( stderr, "usage: triggers_import <portal2-mtriggers checkout> <commit> <out folder>\n" );
		return 2;
	}

	std::vector< triggers::trigger_set_t > sets;
	std::string                            error;
	if( !triggers::import_upstream( arguments[ 1 ], arguments[ 2 ], sets, error ) ) {
		std::fprintf( stderr, "triggers_import: %s\n", error.c_str( ) );
		return 1;
	}

	// one file per map: a second category for a map would replace the first.
	std::set< std::string > written;
	for( const triggers::trigger_set_t& set : sets ) {
		const std::string text = triggers::write_set( set );
		for( const std::string& map : set.m_maps ) {
			if( !written.insert( map ).second ) {
				std::fprintf( stderr, "triggers_import: %s has more than one category (%s)\n", map.c_str( ), set.m_source.m_file.c_str( ) );
				return 1;
			}
			const std::string path = std::string{ arguments[ 3 ] } + "/" + map + ".triggers.json";
			if( !write_file( path, text ) ) {
				std::fprintf( stderr, "triggers_import: can't write %s\n", path.c_str( ) );
				return 1;
			}
		}
	}

	std::printf( "triggers_import: %zu categories, %zu map files\n", sets.size( ), written.size( ) );
	return 0;
}
