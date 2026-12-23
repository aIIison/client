#include "demos.h"

#include "clock.h"
#include "config.h"
#include "demo_files/demo_reader.h"
#include "files.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		// a finished recording to its place in the demos folder, the folder
		// made first. on the worker.
		void move_file( const std::string& source, const std::string& target ) {
			std::error_code error;
			fs::create_directories( fs::u8path( target ).parent_path( ), error );
			fs::rename( fs::u8path( source ), fs::u8path( target ), error );

			if( !error )
				return;

			// another drive: copy, then remove the original.
			error.clear( );

			if( fs::copy_file( fs::u8path( source ), fs::u8path( target ), fs::copy_options::overwrite_existing,
			                   error ) )
				fs::remove( fs::u8path( source ), error );
		}

		// a run's folder goes with its last demo.
		void remove_demo( const std::string& path, bool in_run ) {
			std::error_code error;
			fs::remove( fs::u8path( path ), error );

			if( in_run )
				fs::remove( fs::u8path( path ).parent_path( ), error );
		}

		bool runs( const frame_t& frame, const char* command ) noexcept {
			const std::size_t length = std::strlen( command );
			return frame.m_command == command_console && frame.m_body_size >= length &&
			       std::memcmp( frame.m_body, command, length ) == 0;
		}

		// the tick the demo is paused since, or -1.
		void take_pause( const frame_t& frame, std::int32_t& paused_at ) noexcept {
			if( runs( frame, "setpause" ) && paused_at < 0 )
				paused_at = frame.m_tick;
			else if( runs( frame, "unpause" ) )
				paused_at = -1;
		}
	}

	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept {
		if( !bytes || size < header_size || std::memcmp( bytes, demo_magic, sizeof( demo_magic ) ) != 0 )
			return false;

		reader_t reader{ bytes, size, sizeof( demo_magic ) };

		return reader.read( header.m_demo_protocol ) && reader.read( header.m_network_protocol ) &&
		       reader.read_string( header.m_server ) && reader.read_string( header.m_client ) &&
		       reader.read_string( header.m_map ) && reader.read_string( header.m_game_directory ) &&
		       reader.read( header.m_playback_time ) && reader.read( header.m_ticks ) &&
		       reader.read( header.m_frames ) && reader.read( header.m_signon_length );
	}

	bool read_header( const std::string& path, demo_header_t& header ) {
		std::ifstream file( fs::u8path( path ), std::ios::binary );
		std::uint8_t  bytes[ header_size ]{ };

		if( !file.read( reinterpret_cast< char* >( bytes ), sizeof( bytes ) ) )
			return false;

		return parse_header( bytes, sizeof( bytes ), header );
	}

	std::int32_t playback_ticks( const std::string& path ) {
		std::string bytes;

		if( !read_file( path, bytes, 64 * 1024 * 1024 ) )
			return 0;

		const auto*   data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		demo_header_t header{ };

		if( !parse_header( data, bytes.size( ), header ) )
			return 0;

		std::int32_t      last      = std::max( header.m_ticks, 0 );
		std::int32_t      paused_at = -1;
		const std::size_t playback  = header_size + static_cast< std::size_t >( std::max( header.m_signon_length, 0 ) );

		walk_frames( data, bytes.size( ), std::min( playback, bytes.size( ) ), false, [ & ]( const frame_t& frame ) {
			last = std::max( last, frame.m_tick );
			take_pause( frame, paused_at );
			return true;
		} );

		return paused_at >= 0 ? paused_at : last;
	}

	std::string attempt_stamp( std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;

		civil_date( days, year, month, day );

		char stamp[ 32 ]{ };
		std::snprintf( stamp, sizeof( stamp ), "%04d%02u%02u-%02u%02u%02u", year, month, day,
		               static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ),
		               static_cast< unsigned >( seconds % 60 ) );

		char time[ 24 ]{ "reset" };

		if( ticks >= 0 ) {
			const auto centi   = ticks_to_centiseconds( ticks, interval_per_tick );
			const auto minutes = static_cast< unsigned >( centi / 6000 > 9999 ? 9999 : centi / 6000 );

			if( minutes > 0 )
				std::snprintf( time, sizeof( time ), "%u-%02u-%02u", minutes,
				               static_cast< unsigned >( centi / 100 % 60 ), static_cast< unsigned >( centi % 100 ) );
			else
				std::snprintf( time, sizeof( time ), "%u-%02u", static_cast< unsigned >( centi / 100 ),
				               static_cast< unsigned >( centi % 100 ) );
		}

		return std::string( stamp ) + "_" + time;
	}

	std::string file_name( const char* map, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		return std::string( map ? map : "unknown" ) + "_" + attempt_stamp( unix_time, ticks, interval_per_tick ) +
		       ".dem";
	}

	std::string run_folder( const char* category, std::int64_t unix_time, std::int32_t ticks,
	                        float interval_per_tick ) {
		constexpr const char prefix[]{ "fullgame:" };

		if( category && std::strncmp( category, prefix, sizeof( prefix ) - 1 ) == 0 )
			category += sizeof( prefix ) - 1;

		std::string id = category && category[ 0 ] ? category : "unknown";

		for( char& character : id ) {
			const bool plain = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) ||
			                   ( character >= '0' && character <= '9' ) || character == '-';

			if( !plain )
				character = '_';
		}

		return "fullgame/" + id + "/" + attempt_stamp( unix_time, ticks, interval_per_tick );
	}

	std::string run_demo_name( std::uint32_t number, const char* map ) {
		char prefix[ 16 ]{ };
		std::snprintf( prefix, sizeof( prefix ), "%02u_", static_cast< unsigned >( number ) );

		return prefix + std::string( map ? map : "unknown" ) + ".dem";
	}

	bool reset_demo( const char* file ) noexcept {
		constexpr const char suffix[]{ "_reset.dem" };
		const std::size_t    length = file ? std::strlen( file ) : 0;

		return length >= sizeof( suffix ) - 1 && std::strcmp( file + length - ( sizeof( suffix ) - 1 ), suffix ) == 0;
	}

	namespace {
		// each run folder's fate, decided where its newest demo comes.
		struct folder_t {
			std::string m_name;
			bool        m_pb;
			bool        m_seen;
			bool        m_kept;
		};

		std::string folder_of( const char* file ) {
			const char* slash = std::strrchr( file, '/' );
			return slash ? std::string( file, static_cast< std::size_t >( slash - file ) ) : std::string{ };
		}

		std::vector< folder_t >::iterator find_folder( std::vector< folder_t >& folders, const std::string& name ) {
			return std::find_if( folders.begin( ), folders.end( ),
			                     [ & ]( const folder_t& folder ) { return folder.m_name == name; } );
		}
	}

	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep ) {
		std::vector< std::string > prune;

		if( keep == 0 )
			return prune;

		std::vector< folder_t > folders;

		for( std::size_t index = 0; index < count; ++index ) {
			const std::string name = folder_of( demos[ index ].m_file );

			if( name.empty( ) )
				continue;

			const auto found = find_folder( folders, name );

			if( found == folders.end( ) )
				folders.push_back( { name, demos[ index ].m_pb, false, false } );
			else
				found->m_pb = found->m_pb || demos[ index ].m_pb;
		}

		std::size_t kept = 0;

		for( std::size_t index = 0; index < count; ++index ) {
			const demo_t&     demo = demos[ index ];
			const std::string name = folder_of( demo.m_file );

			if( name.empty( ) ) {
				if( demo.m_pb )
					continue;

				if( kept < keep )
					++kept;
				else
					prune.emplace_back( demo.m_file );

				continue;
			}

			// a folder counts once, at its newest demo; its other demos follow that.
			folder_t& folder = *find_folder( folders, name );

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

	// ---- Demos ------------------------------------------------------------------

	Demos::~Demos( ) {
		remove( );
	}

	std::size_t keep_setting( Config& config ) {
		constexpr const char* name{ "demos_keep" };
		constexpr double      fallback{ 100.0 };

		setting_id_t keep = config.find( name );

		if( keep == invalid_setting )
			keep = config.add( { name, "client", "Demos", "Demos to keep",
			                     "How many demos that aren't personal bests are kept; a full game or chapter run's "
			                     "demos count as one. 0 keeps them all.",
			                     setting_type_t::integer, fallback, 0.0, 100000.0, nullptr } );

		return keep == invalid_setting ? static_cast< std::size_t >( fallback )
		                               : static_cast< std::size_t >( config.integer( keep ) );
	}

	bool Demos::install( const demos_sources_t& sources ) {
		if( !sources.m_events || sources.m_folder.empty( ) )
			return false;

		remove( );
		m_sources = sources;

		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		std::error_code error;
		fs::create_directories( fs::u8path( m_sources.m_folder ), error );

		m_files.start( );

		if( m_sources.m_recorder )
			m_sources.m_recorder->set_closed_listener( &on_closed, this );

		Events& events = *sources.m_events;
		events.add_listener< frame_event_t >( &on_frame, this );
		events.add_listener< level_start_event_t >( &on_level_start, this );
		events.add_listener< cm_timer_stop_event_t >( &on_timer_stop, this );
		events.add_listener< restart_event_t >( &on_restart, this );
		events.add_listener< level_end_event_t >( &on_level_end, this );
		events.add_listener< mode_changed_event_t >( &on_mode, this );
		events.add_listener< timer_start_event_t >( &on_run_start, this );
		events.add_listener< timer_finish_event_t >( &on_run_finish, this );
		events.add_listener< timer_reset_event_t >( &on_run_reset, this );

		return true;
	}

	void Demos::remove( ) {
		// the game quits: a run going ends as a reset, with what it has.
		if( m_sources.m_events ) {
			m_sources.m_events->remove_listeners( this );
			stop_recording( );

			if( m_run )
				end_run( -1, false );

			if( m_sources.m_recorder )
				m_sources.m_recorder->set_closed_listener( nullptr, nullptr );
		}

		m_files.stop( );
		m_sources  = { };
		m_in_level = false;
	}

	// a recording for the level that runs, under a name of its own for each
	// one: the worker may still be moving the last file when this one
	// starts, and a recording under the same name would write over it.
	// a run going owns it.
	void Demos::begin_recording( ) {
		if( !m_enabled || m_recording || m_other_recording || !m_sources.m_recorder || m_map.empty( ) )
			return;

		m_started_at    = m_sources.m_unix_time( );
		m_name          = "p2sr_" + m_map + "_" + std::to_string( ++m_take );
		m_recording     = m_sources.m_recorder->start( m_name.c_str( ) );
		m_run_recording = m_recording && m_run;
	}

	// the recording that runs ends, as a reset attempt unless ticks says
	// it finished. the engine closes its file inside the stop, and
	// on_closed files it: into its run's folder, or as an attempt of its own.
	void Demos::stop_recording( std::int32_t ticks ) {
		if( !m_recording )
			return;

		m_end_ticks = ticks;
		m_sources.m_recorder->stop( );
		m_end_ticks = -1;
		// stopped between two levels' files: nothing was open to close.
		m_recording     = false;
		m_run_recording = false;
	}

	// the engine closed one of our recording's files: the level's file of a
	// recording that goes on into the next level, or its last one.
	void Demos::on_closed( void* context, const char* path, bool continues ) {
		auto* demos = static_cast< Demos* >( context );

		if( !demos->m_recording || !path || !path[ 0 ] )
			return;

		if( demos->m_run_recording )
			demos->file_run_demo( path );
		else
			demos->file_attempt( path, demos->m_end_ticks );

		if( !continues ) {
			demos->m_recording     = false;
			demos->m_run_recording = false;
		}
	}

	// an attempt's file moves into the demos folder under its final name on
	// the worker, and goes into the index; a finished one is finished_demo( ).
	void Demos::file_attempt( const std::string& source, std::int32_t ticks ) {
		// only an attempt that counts can be a PB demo.
		const std::string name   = file_name( m_map.c_str( ), m_started_at, ticks, m_interval );
		const std::string target = m_sources.m_folder + "/" + name;
		const bool        counts = !m_sources.m_counts || m_sources.m_counts( m_sources.m_context );
		const bool        pb     = ticks >= 0 && counts && ( m_previous_pb == no_time || ticks < m_previous_pb );

		// the stamps queued the file's signature on the same worker as the
		// engine closed it: it is appended before the file moves.
		m_files.post( [ source, target ] { move_file( source, target ); } );

		if( ticks >= 0 )
			m_finished = target;

		demo_t demo{ };
		copy_text( demo.m_file, name );
		copy_text( demo.m_map, m_map );
		demo.m_ticks       = ticks < 0 ? 0 : ticks;
		demo.m_recorded_at = m_started_at;
		demo.m_pb          = pb;
		index_and_prune( &demo, 1 );
	}

	// one of the run's files: numbered in play order, it moves into the
	// run's folder, which is named as a reset until the run finishes, so a
	// run the game quit in the middle of is one already. it is indexed with
	// the others when the run ends.
	void Demos::file_run_demo( const std::string& source ) {
		demo_t demo{ };
		copy_text( demo.m_file,
		           run_demo_name( static_cast< std::uint32_t >( m_run_demos.size( ) + 1 ), m_map.c_str( ) ) );
		copy_text( demo.m_map, m_map );
		demo.m_recorded_at = m_started_at;
		m_run_demos.push_back( demo );

		const std::string target = m_sources.m_folder + "/" +
		                           run_folder( m_run_category.c_str( ), m_run_started_at, -1 ) + "/" + demo.m_file;
		// the stamps queued the file's signature on the same worker as the
		// engine closed it: it is appended before the file moves.
		m_files.post( [ source, target ] { move_file( source, target ); } );
	}

	// the run ended: a finished one's folder takes its time, and its demos
	// go into the index as one attempt, a PB when it beat the last one.
	void Demos::end_run( std::int32_t ticks, bool finished ) {
		m_run = false;

		if( m_run_demos.empty( ) )
			return;

		const std::string folder = run_folder( m_run_category.c_str( ), m_run_started_at, finished ? ticks : -1,
		                                       m_interval );

		if( finished ) {
			const std::string working = m_sources.m_folder + "/" +
			                            run_folder( m_run_category.c_str( ), m_run_started_at, -1 );
			const std::string target = m_sources.m_folder + "/" + folder;

			m_files.post( [ working, target ] {
				std::error_code error;
				fs::rename( fs::u8path( working ), fs::u8path( target ), error );
			} );
		}

		const bool pb = finished && ticks >= 0 && !m_run_practice &&
		                ( m_run_previous_pb == no_time || ticks < m_run_previous_pb );

		for( demo_t& demo : m_run_demos ) {
			const std::string file = folder + "/" + demo.m_file;
			copy_text( demo.m_file, file );
			demo.m_ticks = finished && ticks >= 0 ? ticks : 0;
			demo.m_pb    = pb;
		}

		// newest first, as the index lists them.
		std::reverse( m_run_demos.begin( ), m_run_demos.end( ) );
		index_and_prune( m_run_demos.data( ), m_run_demos.size( ) );
		m_run_demos.clear( );
	}

	// fresh (newest first) goes into the index, and what's over the limit
	// goes, PBs never.
	void Demos::index_and_prune( const demo_t* fresh, std::size_t count ) {
		Store* store = m_sources.m_store;

		if( !store )
			return;

		for( std::size_t entry = count; entry > 0; --entry )
			store->record_demo( fresh[ entry - 1 ] );

		if( m_sources.m_keep == 0 )
			return;

		// the store writes on its worker, so its index doesn't hold these
		// demos yet: they go in front, as the newest. the whole index, so a
		// run's folder is never cut in two.
		std::vector< demo_t > stored( m_sources.m_keep + 64 );
		std::size_t           found = store->demos( nullptr, stored.data( ), stored.size( ) );

		while( found == stored.size( ) ) {
			stored.resize( stored.size( ) * 2 );
			found = store->demos( nullptr, stored.data( ), stored.size( ) );
		}

		std::vector< demo_t > index( fresh, fresh + count );
		index.reserve( count + found );

		for( std::size_t entry = 0; entry < found; ++entry ) {
			const bool fresh_one = std::any_of( fresh, fresh + count, [ &stored, entry ]( const demo_t& demo ) {
				return std::strcmp( stored[ entry ].m_file, demo.m_file ) == 0;
			} );

			if( !fresh_one )
				index.push_back( stored[ entry ] );
		}

		for( const std::string& file : to_prune( index.data( ), index.size( ), m_sources.m_keep ) ) {
			store->forget_demo( file.c_str( ) );

			const std::string path   = m_sources.m_folder + "/" + file;
			const bool        in_run = file.find( '/' ) != std::string::npos;

			m_files.post( [ path, in_run ] { remove_demo( path, in_run ); } );
		}
	}

	void Demos::on_frame( void* context, const frame_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );

		if( event.m_state->m_interval_per_tick > 0.0f )
			demos->m_interval = event.m_state->m_interval_per_tick;

		// recording that isn't ours means another tool (SAR) records.
		demos->m_other_recording = event.m_state->m_demo_recording && !demos->m_recording;
	}

	void Demos::on_level_start( void* context, const level_start_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );
		demos->m_finished.clear( );
		demos->m_in_level = true;

		if( !event.m_map || !event.m_map[ 0 ] )
			return;

		demos->m_map = event.m_map;

		// a recording that went on through the load (a run's): its file for
		// this level opened in the load and holds this map from its start.
		if( demos->m_recording ) {
			demos->m_started_at = demos->m_sources.m_unix_time( );
			return;
		}

		// the PB before this attempt decides whether it becomes one.
		demos->m_previous_pb = no_time;

		chamber_stats_t stats{ };

		if( demos->m_sources.m_store && demos->m_sources.m_store->chamber( event.m_map, "cm", stats ) )
			demos->m_previous_pb = stats.m_pb_ticks;

		demos->begin_recording( );
	}

	// a finished attempt's demo ends at the finish, not at the restart or
	// the level's end: nothing after it (the run-finished panel, the
	// player walking around) is recorded, and Watch demo has the file at
	// once. an attempt that ends without finishing is a reset, filed
	// at the restart or the level's end.
	void Demos::on_timer_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );

		if( demos->m_recording && !demos->m_run_recording && event.m_finished )
			demos->stop_recording( event.m_ticks );
	}

	// a run's recording goes on through a reload like through any load.
	void Demos::on_restart( void* context, const restart_event_t& ) {
		auto* demos = static_cast< Demos* >( context );
		demos->m_finished.clear( );

		if( !demos->m_run_recording )
			demos->stop_recording( );
	}

	// an attempt's recording ends with its level. a run's goes on through
	// the load: the engine closes this level's file at the next
	// level's sign-on (on_closed) and records the next one from its full
	// update, so no tick between the two maps is missing, as with
	// SourceAutoRecord's sar_autorecord 1. the finished demo stays: Watch
	// demo plays it once the panel left the map; the next attempt's
	// start clears it.
	void Demos::on_level_end( void* context, const level_end_event_t& ) {
		auto* demos       = static_cast< Demos* >( context );
		demos->m_in_level = false;

		if( !demos->m_run_recording )
			demos->stop_recording( );
	}

	void Demos::on_mode( void* context, const mode_changed_event_t& event ) {
		auto* demos            = static_cast< Demos* >( context );
		demos->m_practice_mode = event.m_mode == run_mode_t::practice;
		demos->m_run_practice  = demos->m_run_practice || ( demos->m_run && demos->m_practice_mode );
	}

	// a fullgame or chapter run starts: the recording of the level it
	// starts in, which began before the start rule fired, is its first
	// demo, so no tick of the run is missing. one that ended before (the
	// last map's, ahead of a chapter's first) stays a demo of its own.
	void Demos::on_run_start( void* context, const timer_start_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );

		if( event.m_timer != timer_kind_t::fullgame )
			return;

		// a new run without the last one's end: that one was reset.
		if( demos->m_run ) {
			demos->stop_recording( );
			demos->end_run( -1, false );

			if( demos->m_in_level )
				demos->begin_recording( );
		}

		demos->m_run             = true;
		demos->m_run_recording   = demos->m_recording;
		demos->m_run_category    = event.m_category ? event.m_category : "";
		demos->m_run_started_at  = demos->m_sources.m_unix_time( );
		demos->m_run_practice    = demos->m_practice_mode;
		demos->m_run_previous_pb = no_time;
		demos->m_run_demos.clear( );

		chamber_stats_t stats{ };

		if( demos->m_sources.m_store && event.m_map &&
		    demos->m_sources.m_store->chamber( event.m_map, demos->m_run_category.c_str( ), stats ) )
			demos->m_run_previous_pb = stats.m_pb_ticks;
	}

	// the run's last demo stops at its finish, like a chamber's.
	void Demos::on_run_finish( void* context, const timer_finish_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );

		if( event.m_timer != timer_kind_t::fullgame || !demos->m_run )
			return;

		if( demos->m_run_recording )
			demos->stop_recording( );

		demos->end_run( event.m_ticks, true );
	}

	// a reset run keeps what it recorded until now; the level goes on in a
	// recording of its own, which a run starting in it right away (a new
	// start, a coop host's) takes as its first demo.
	void Demos::on_run_reset( void* context, const timer_reset_event_t& ) {
		auto* demos = static_cast< Demos* >( context );

		if( !demos->m_run )
			return;

		const bool had = demos->m_run_recording;

		if( had )
			demos->stop_recording( );

		demos->end_run( -1, false );

		if( had && demos->m_in_level )
			demos->begin_recording( );
	}

	bool Demos::delete_demo( const char* file ) {
		// a plain name in the demos folder: nothing outside it is ever
		// deleted, and a run's demos only go together.
		if( !m_files.running( ) || !file || !file[ 0 ] || std::strpbrk( file, "/\\:" ) || file[ 0 ] == '.' )
			return false;

		if( m_sources.m_store )
			m_sources.m_store->forget_demo( file );

		const std::string path = m_sources.m_folder + "/" + file;
		m_files.post( [ path ] {
			std::error_code error;
			fs::remove( fs::u8path( path ), error );
		} );

		return true;
	}
}
