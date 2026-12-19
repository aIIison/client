#include "cm_maps.h"
#include "demos/map_io.h"
#include "files.h"
#include "meetings/meetings.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

// meetings_import <game root> <out folder> [map ...]: reads each map's entity
// lump from the game install (read-only) and writes
// <out folder>/<map>.meetings.json (docs/re/coop_meetings.md), keeping the
// hand entries and verdicts of the file already there. without maps, every
// coop challenge mode chamber. scripts/meetings_base.ps1 runs it.
int main( int count, char** arguments ) {
	using namespace p2sr;
	if( count < 3 ) {
		std::fprintf( stderr, "usage: meetings_import <game root> <out folder> [map ...]\n" );
		return 2;
	}

	std::vector< std::string > maps;
	for( int index = 3; index < count; ++index )
		maps.emplace_back( arguments[ index ] );
	if( maps.empty( ) ) {
		for( const cm_map_t& map : cm_maps ) {
			if( map.m_mode == cm_mode_t::coop )
				maps.emplace_back( map.m_file );
		}
	}

	int failed{ };
	for( const std::string& map : maps ) {
		demos::map_io_t io;
		if( !demos::read_map_io( demos::map_file( arguments[ 1 ], map.c_str( ) ), io ) ) {
			std::fprintf( stderr, "meetings_import: can't read %s in %s\n", map.c_str( ), arguments[ 1 ] );
			++failed;
			continue;
		}

		meetings::meetings_t hand;
		std::string          error;
		const std::string    path = ( std::filesystem::u8path( arguments[ 2 ] ) / ( map + meetings::extension ) ).u8string( );
		std::string          text;
		const bool           kept = read_file( path, text ) && meetings::read_meetings( text.data( ), text.size( ), hand, error );
		if( !text.empty( ) && !kept ) {
			std::fprintf( stderr, "meetings_import: %s is damaged (%s); fix it first, its hand entries would be lost\n", path.c_str( ), error.c_str( ) );
			++failed;
			continue;
		}

		meetings::meetings_t derived;
		meetings::derive_meetings( io, map, kept ? &hand : nullptr, derived );
		if( !write_file( path, meetings::write_meetings( derived ) ) ) {
			std::fprintf( stderr, "meetings_import: can't write %s\n", path.c_str( ) );
			++failed;
			continue;
		}
		std::printf( "%s: %zu meetings, %zu not meetings, %zu unclassified\n", map.c_str( ), derived.m_meetings.size( ), derived.m_not_meetings.size( ), derived.m_unclassified.size( ) );
	}
	return failed ? 1 : 0;
}
