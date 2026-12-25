#include "demos.h"

#include "clock.h"
#include "config.h"
#include "demo_rows.h"
#include "text.h"
#include "ticks.h"
#include "run/timer.h"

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

		// the longest stamp, "20261225-031800_9999-59-99_99", with the '_' before it.
		constexpr std::size_t longest_stamp{ 30 };

		// a map in a demo's name: its file without the folders a workshop map's name holds, so nothing leaves the demos
		// folder. a long one is cut, so that no name with a stamp is longer than max_demo_name.
		std::string map_part( const char* map ) {
			char part[ max_demo_name - longest_stamp + 1 ]{ };
			copy_text( part, base_name( map ? map : "unknown" ) );
			std::string name = part;

			for( char& character : name ) {
				if( !playable_character( character ) )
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

	std::string last_part_name( const char* map, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		// the longest part of a map's name that leaves room for the mark.
		constexpr std::size_t room{ max_demo_name - longest_stamp - ( sizeof( last_part_mark ) - 1 ) };

		return map_part( map ).substr( 0, room ) + last_part_mark + "_" +
		       attempt_stamp( unix_time, ticks, interval_per_tick ) + ".dem";
	}

	bool last_part( const char* file ) noexcept {
		if( !file )
			return false;

		const char* const slash = std::strrchr( file, '/' );

		return std::strstr( slash ? slash : file, last_part_mark ) != nullptr;
	}

	std::string recording_name( const char* map, std::uint32_t take ) {
		return recording_prefix + map_part( map ) + "_" + std::to_string( take );
	}

	namespace {
		// where every fullgame and chapter run's folder is.
		constexpr const char runs_folder[]{ "fullgame/" };

		// and what every one of their store keys begins with.
		constexpr const char run_prefix[]{ "fullgame:" };
	}

	std::string run_folder( const char* category, std::int64_t unix_time, std::int32_t ticks,
	                        float interval_per_tick ) {
		// the store key's id, or the bare id.
		if( category && std::strncmp( category, run_prefix, sizeof( run_prefix ) - 1 ) == 0 )
			category += sizeof( run_prefix ) - 1;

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

	std::string run_category( const std::string& file ) {
		const std::string runs = folder_of( folder_of( file ) );

		return run_prefix + base_name( runs );
	}

	std::string run_demo_name( std::uint32_t number, const char* map ) {
		char prefix[ 16 ]{ };
		std::snprintf( prefix, sizeof( prefix ), "%02u_", static_cast< unsigned >( number ) );

		return prefix + map_part( map ) + ".dem";
	}

	// -- reading a name --

	namespace {
		// the number a part of a name is; -1 for anything else.
		std::int32_t number_at( const std::string& name, std::size_t at, std::size_t length ) noexcept {
			if( length == 0 || length > 8 || at + length > name.size( ) )
				return -1;

			std::int32_t number = 0;

			for( std::size_t place = at; place < at + length; ++place ) {
				if( !decimal_digit( name[ place ] ) )
					return -1;

				number = number * 10 + ( name[ place ] - '0' );
			}

			return number;
		}

		// "20261225-031800" as the clock had it; -1 for anything else.
		std::int64_t read_start( const std::string& name, std::size_t at ) noexcept {
			const std::int32_t date = number_at( name, at, 8 );
			const std::int32_t time = number_at( name, at + 9, 6 );

			if( date < 0 || time < 0 || name[ at + 8 ] != '-' )
				return -1;

			const auto month = static_cast< unsigned >( date / 100 % 100 );
			const auto day   = static_cast< unsigned >( date % 100 );

			const std::int64_t days    = civil_days( date / 10000, month, day );
			const std::int64_t seconds = time / 10000 * 3600 + time / 100 % 100 * 60 + time % 100;

			return days * 86400 + seconds;
		}

		// "9-42" or "1-35-13" in ticks, -1 for "reset". false for anything else.
		bool read_mark( const std::string& mark, std::int32_t& ticks ) {
			ticks = -1;

			if( mark == "reset" )
				return true;

			// the longest is "9999-59-99", and every one ends with its two hundredths.
			const std::size_t first = mark.find( '-' );
			const std::size_t last  = mark.rfind( '-' );

			if( first == std::string::npos || last + 3 != mark.size( ) || mark.size( ) > 10 )
				return false;

			// a time under a minute has no minutes.
			const std::size_t  second    = first == last ? 0 : first + 1;
			const std::int32_t minutes   = first == last ? 0 : number_at( mark, 0, first );
			const std::int32_t seconds   = number_at( mark, second, last - second );
			const std::int32_t hundredth = number_at( mark, last + 1, 2 );

			if( minutes < 0 || seconds < 0 || hundredth < 0 )
				return false;

			const std::int32_t centiseconds = ( minutes * 60 + seconds ) * 100 + hundredth;
			ticks                           = ticks_from_centiseconds( centiseconds, default_interval_per_tick );

			return true;
		}
	}

	bool read_stamp( const std::string& name, name_stamp_t& stamp ) {
		constexpr std::size_t start_length{ 15 };

		std::size_t end    = name.size( );
		std::size_t before = name.rfind( '_' );

		// the number of a name that was taken. a mark is never a plain number.
		if( before != std::string::npos && number_at( name, before + 1, end - before - 1 ) >= 0 ) {
			end    = before;
			before = before > 0 ? name.rfind( '_', before - 1 ) : std::string::npos;
		}

		// the start stands before the mark, and apart from what is before it.
		if( before == std::string::npos || before < start_length )
			return false;

		const std::size_t start = before - start_length;

		if( start > 0 && name[ start - 1 ] != '_' && name[ start - 1 ] != '/' )
			return false;

		stamp.m_started_at  = read_start( name, start );
		stamp.m_mark        = before + 1;
		stamp.m_mark_length = end - stamp.m_mark;

		return stamp.m_started_at >= 0 && read_mark( name.substr( stamp.m_mark, stamp.m_mark_length ), stamp.m_ticks );
	}

	std::string timed_folder( const std::string& folder, std::int32_t ticks, float interval_per_tick ) {
		std::string  timed = folder;
		name_stamp_t stamp{ };

		if( read_stamp( folder, stamp ) )
			timed.replace( stamp.m_mark, stamp.m_mark_length, time_name( ticks, interval_per_tick ) );

		return timed;
	}

	// -- what the index says --

	bool reset_demo( const demo_t& demo ) noexcept {
		return demo.m_ticks <= 0;
	}

	bool run_demo( const char* file ) noexcept {
		return file && std::strncmp( file, runs_folder, sizeof( runs_folder ) - 1 ) == 0;
	}

	std::string attempt_of( const char* file ) {
		if( !run_demo( file ) )
			return file;

		std::string  folder = folder_of( file );
		name_stamp_t stamp{ };

		if( read_stamp( folder, stamp ) )
			folder.erase( stamp.m_mark, stamp.m_mark_length );

		return folder;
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

	bool holds( const std::vector< demo_t >& demos, const char* file ) noexcept {
		return std::any_of( demos.begin( ), demos.end( ),
		                    [ file ]( const demo_t& demo ) { return std::strcmp( demo.m_file, file ) == 0; } );
	}

	bool find_pb_demo( const Store& store, const char* map, demo_t& pb ) {
		chamber_stats_t stats{ };

		if( !store.chamber( map, timer::cm_category, stats ) || stats.m_local_pb_ticks == no_time )
			return false;

		for( const demo_t& demo : stored_demos( store, map ) ) {
			if( !demo.m_pb || run_demo( demo.m_file ) || demo.m_ticks != stats.m_local_pb_ticks )
				continue;

			pb = demo;
			return true;
		}

		return false;
	}

	// -- what to keep --

	namespace {
		// each run's fate, decided where its newest demo comes.
		struct run_t {
			std::string m_name;
			bool        m_pb{ };
			bool        m_seen{ };
			bool        m_kept{ };
		};

		std::vector< run_t >::iterator find_run( std::vector< run_t >& runs, const std::string& name ) {
			return std::find_if( runs.begin( ), runs.end( ),
			                     [ & ]( const run_t& run ) { return run.m_name == name; } );
		}

		// every run, and whether one of its demos is a PB.
		std::vector< run_t > find_runs( const demo_t* demos, std::size_t count ) {
			std::vector< run_t > runs;

			for( std::size_t index = 0; index < count; ++index ) {
				if( !run_demo( demos[ index ].m_file ) )
					continue;

				const std::string name  = attempt_of( demos[ index ].m_file );
				auto              found = find_run( runs, name );

				if( found == runs.end( ) )
					found = runs.insert( runs.end( ), run_t{ name } );

				found->m_pb = found->m_pb || demos[ index ].m_pb;
			}

			return runs;
		}
	}

	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep ) {
		std::vector< std::string > prune;

		if( keep == 0 )
			return prune;

		std::vector< run_t > runs = find_runs( demos, count );
		std::size_t          kept = 0;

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

			// a run counts once, at its newest demo; its other demos follow that.
			run_t& run = *find_run( runs, attempt_of( demo.m_file ) );

			if( run.m_pb )
				continue;

			if( !run.m_seen && kept < keep ) {
				++kept;
				run.m_kept = true;
			}

			run.m_seen = true;

			if( !run.m_kept )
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
