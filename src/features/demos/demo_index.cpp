#include "demos.h"

#include "clock.h"
#include "config.h"
#include "demo_rows.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

// what demos are called, what the index says about them, and which ones the clean-up takes.
namespace p2sr::demos {
	// -- names --

	namespace {
		// "9-42", "1-35-13" or "reset".
		std::string time_name( std::int32_t ticks, float interval_per_tick ) {
			if( ticks < 0 )
				return "reset";

			const auto centi     = ticks_to_centiseconds( ticks, interval_per_tick );
			const auto minutes   = static_cast< unsigned >( centi / 6000 > 9999 ? 9999 : centi / 6000 );
			const auto seconds   = static_cast< unsigned >( centi / 100 % 60 );
			const auto hundredth = static_cast< unsigned >( centi % 100 );

			char time[ 24 ]{ };

			if( minutes > 0 )
				std::snprintf( time, sizeof( time ), "%u-%02u-%02u", minutes, seconds, hundredth );
			else
				std::snprintf( time, sizeof( time ), "%u-%02u", seconds, hundredth );

			return time;
		}

		// the longest stamp, "20261225-031800_9999-59-99", with the '_' before it.
		constexpr std::size_t longest_stamp{ 27 };

		// a map in a demo's name: its file without the folders a workshop map's name holds, so nothing leaves the demos
		// folder. a long one is cut, so that no name with a stamp is longer than max_demo_name.
		std::string map_part( const char* map ) {
			char part[ max_demo_name - longest_stamp + 1 ]{ };
			copy_text( part, base_name( map ? map : "unknown" ) );
			std::string name = part;

			// on Windows the game reads a name in the system's code page: only in ASCII it is the same file as ours. a
			// playdemo line holds no quote or semicolon.
			for( char& character : name ) {
				const bool ascii = character >= ' ' && character <= '~';

				if( !ascii || character == '"' || character == ';' )
					character = '_';
			}

			return name;
		}
	}

	std::string attempt_stamp( std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		// the day, rounded down before 1970 too, and the seconds since it began.
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;

		int      year{ };
		unsigned month{ }, day{ };
		civil_date( days, year, month, day );

		char stamp[ 32 ]{ };
		std::snprintf( stamp, sizeof( stamp ), "%04d%02u%02u-%02u%02u%02u", year, month, day,
		               static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ),
		               static_cast< unsigned >( seconds % 60 ) );

		return std::string( stamp ) + "_" + time_name( ticks, interval_per_tick );
	}

	std::string file_name( const char* map, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		return map_part( map ) + "_" + attempt_stamp( unix_time, ticks, interval_per_tick ) + ".dem";
	}

	std::string recording_name( const char* map, std::uint32_t take ) {
		return "p2sr_" + map_part( map ) + "_" + std::to_string( take );
	}

	namespace {
		// where every fullgame and chapter run's folder is.
		constexpr const char runs_folder[]{ "fullgame/" };
	}

	std::string run_folder( const char* category, std::int64_t unix_time, std::int32_t ticks,
	                        float interval_per_tick ) {
		constexpr const char prefix[]{ "fullgame:" };

		// the store key's id, or the bare id.
		if( category && std::strncmp( category, prefix, sizeof( prefix ) - 1 ) == 0 )
			category += sizeof( prefix ) - 1;

		std::string id = category && category[ 0 ] ? category : "unknown";

		// nothing in it may make another folder.
		for( char& character : id ) {
			const char lower  = lowercase( character );
			const bool letter = lower >= 'a' && lower <= 'z';
			const bool digit  = character >= '0' && character <= '9';

			if( !letter && !digit && character != '-' )
				character = '_';
		}

		return runs_folder + id + "/" + attempt_stamp( unix_time, ticks, interval_per_tick );
	}

	std::string run_demo_name( std::uint32_t number, const char* map ) {
		char prefix[ 16 ]{ };
		std::snprintf( prefix, sizeof( prefix ), "%02u_", static_cast< unsigned >( number ) );

		return prefix + map_part( map ) + ".dem";
	}

	// -- what the index says --

	bool reset_demo( const demo_t& demo ) noexcept {
		return demo.m_ticks <= 0;
	}

	bool run_demo( const char* file ) noexcept {
		return file && std::strncmp( file, runs_folder, sizeof( runs_folder ) - 1 ) == 0;
	}

	std::string attempt_of( const char* file ) {
		return run_demo( file ) ? folder_of( file ) : file;
	}

	std::vector< demo_t > stored_demos( const Store& store, const char* map ) {
		std::vector< demo_t > stored( 256 );
		std::size_t           found = store.demos( map, stored.data( ), stored.size( ) );

		// a full list may not be all of them.
		while( found == stored.size( ) ) {
			stored.resize( stored.size( ) * 2 );
			found = store.demos( map, stored.data( ), stored.size( ) );
		}

		stored.resize( found );

		return stored;
	}

	bool find_pb_demo( const Store& store, const char* map, demo_t& pb ) {
		for( const demo_t& demo : stored_demos( store, map ) ) {
			if( !demo.m_pb || run_demo( demo.m_file ) )
				continue;

			pb = demo;
			return true;
		}

		return false;
	}

	// -- what to keep --

	namespace {
		// each run folder's fate, decided where its newest demo comes.
		struct folder_t {
			std::string m_name;
			bool        m_pb{ };
			bool        m_seen{ };
			bool        m_kept{ };
		};

		std::vector< folder_t >::iterator find_folder( std::vector< folder_t >& folders, const std::string& name ) {
			return std::find_if( folders.begin( ), folders.end( ),
			                     [ & ]( const folder_t& folder ) { return folder.m_name == name; } );
		}

		// every run's folder, and whether one of its demos is a PB.
		std::vector< folder_t > run_folders( const demo_t* demos, std::size_t count ) {
			std::vector< folder_t > folders;

			for( std::size_t index = 0; index < count; ++index ) {
				if( !run_demo( demos[ index ].m_file ) )
					continue;

				const std::string name  = folder_of( demos[ index ].m_file );
				auto              found = find_folder( folders, name );

				if( found == folders.end( ) )
					found = folders.insert( folders.end( ), folder_t{ name } );

				found->m_pb = found->m_pb || demos[ index ].m_pb;
			}

			return folders;
		}
	}

	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep ) {
		std::vector< std::string > prune;

		if( keep == 0 )
			return prune;

		std::vector< folder_t > folders = run_folders( demos, count );
		std::size_t             kept    = 0;

		for( std::size_t index = 0; index < count; ++index ) {
			const demo_t& demo = demos[ index ];

			// an attempt of its own.
			if( !run_demo( demo.m_file ) ) {
				if( demo.m_pb )
					continue;

				if( kept < keep )
					++kept;
				else
					prune.emplace_back( demo.m_file );

				continue;
			}

			// a run's folder counts once, at its newest demo; its other demos follow that.
			folder_t& folder = *find_folder( folders, folder_of( demo.m_file ) );

			if( folder.m_pb )
				continue;

			if( !folder.m_seen && kept < keep ) {
				++kept;
				folder.m_kept = true;
			}

			folder.m_seen = true;

			if( !folder.m_kept )
				prune.emplace_back( demo.m_file );
		}

		return prune;
	}

	std::size_t keep_setting( Config& config ) {
		constexpr const char* name{ "demos_keep" };
		constexpr double      fallback{ 100.0 };

		setting_id_t keep = config.find( name );

		if( keep == invalid_setting ) {
			setting_info_t info{ };
			info.m_name        = name;
			info.m_owner       = "client";
			info.m_section     = "Demos";
			info.m_label       = "Demos to keep";
			info.m_description = "The oldest past this many are deleted, PBs never. 0 keeps all. A full run counts as one.";

			info.m_type    = setting_type_t::integer;
			info.m_default = fallback;
			info.m_minimum = 0.0;
			info.m_maximum = 100000.0;

			keep = config.add( info );
		}

		return keep == invalid_setting ? static_cast< std::size_t >( fallback )
		                               : static_cast< std::size_t >( config.integer( keep ) );
	}
}
