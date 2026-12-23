#include "demos.h"

#include "callback.h"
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

// records every attempt, and files its demo: named, in the demos folder, in the index, with the old ones pruned.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;
	}

	// -- the .dem header --

	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept {
		if( !bytes || size < header_size || std::memcmp( bytes, demo_magic, sizeof( demo_magic ) ) != 0 )
			return false;

		reader_t reader{ bytes, size, sizeof( demo_magic ) };

		if( !reader.read( header.m_demo_protocol ) || !reader.read( header.m_network_protocol ) )
			return false;

		if( !reader.read_string( header.m_server ) || !reader.read_string( header.m_client ) )
			return false;

		if( !reader.read_string( header.m_map ) || !reader.read_string( header.m_game_directory ) )
			return false;

		if( !reader.read( header.m_playback_time ) || !reader.read( header.m_ticks ) )
			return false;

		return reader.read( header.m_frames ) && reader.read( header.m_signon_length );
	}

	bool read_header( const std::string& path, demo_header_t& header ) {
		std::ifstream file( fs::u8path( path ), std::ios::binary );
		std::uint8_t  bytes[ header_size ]{ };

		if( !file.read( reinterpret_cast< char* >( bytes ), sizeof( bytes ) ) )
			return false;

		return parse_header( bytes, sizeof( bytes ), header );
	}

	namespace {
		// does the frame run this console command?
		bool runs( const frame_t& frame, const char* command ) noexcept {
			const std::size_t length = std::strlen( command );

			return frame.m_command == command_console && frame.m_body_size >= length &&
			       std::memcmp( frame.m_body, command, length ) == 0;
		}

		// how far a demo's frames go.
		struct played_ticks_t {
			std::int32_t m_last;
			std::int32_t m_paused_at{ -1 };  // the tick it is paused since, or -1

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) noexcept {
				m_last = std::max( m_last, frame.m_tick );

				if( runs( frame, "setpause" ) && m_paused_at < 0 )
					m_paused_at = frame.m_tick;
				else if( runs( frame, "unpause" ) )
					m_paused_at = -1;

				return true;
			}
		};
	}

	std::int32_t playback_ticks( const std::string& path ) {
		std::string bytes;

		if( !read_file( path, bytes, 64 * 1024 * 1024 ) )
			return 0;

		const auto*   data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		demo_header_t header{ };

		if( !parse_header( data, bytes.size( ), header ) )
			return 0;

		// only frames after the sign-on count: those carry the clock of the level or save the recording came from.
		const auto        signon = static_cast< std::size_t >( std::max( header.m_signon_length, 0 ) );
		const std::size_t start  = std::min( header_size + signon, bytes.size( ) );

		// a demo that ended on a map change counts its stop on the next map's clock (negative in sar_autorecord's
		// fullgame demos), so the frames say more than the header.
		played_ticks_t played{ std::max( header.m_ticks, 0 ) };
		walk_frames( data, bytes.size( ), start, false,
		             [ & ]( const frame_t& frame ) { return played.take( frame ); } );

		return played.m_paused_at >= 0 ? played.m_paused_at : played.m_last;
	}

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
		return std::string( map ? map : "unknown" ) + "_" + attempt_stamp( unix_time, ticks, interval_per_tick ) +
		       ".dem";
	}

	bool reset_demo( const char* file ) noexcept {
		constexpr const char suffix[]{ "_reset.dem" };
		constexpr auto       suffix_length = sizeof( suffix ) - 1;
		const std::size_t    length        = file ? std::strlen( file ) : 0;

		return length >= suffix_length && std::strcmp( file + length - suffix_length, suffix ) == 0;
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

		return "fullgame/" + id + "/" + attempt_stamp( unix_time, ticks, interval_per_tick );
	}

	std::string run_demo_name( std::uint32_t number, const char* map ) {
		char prefix[ 16 ]{ };
		std::snprintf( prefix, sizeof( prefix ), "%02u_", static_cast< unsigned >( number ) );

		return prefix + std::string( map ? map : "unknown" ) + ".dem";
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

		// the folder a demo is in; empty for an attempt of its own.
		std::string folder_of( const char* file ) {
			const char* slash = std::strrchr( file, '/' );

			return slash ? std::string( file, static_cast< std::size_t >( slash - file ) ) : std::string{ };
		}

		std::vector< folder_t >::iterator find_folder( std::vector< folder_t >& folders, const std::string& name ) {
			return std::find_if( folders.begin( ), folders.end( ),
			                     [ & ]( const folder_t& folder ) { return folder.m_name == name; } );
		}

		// every run's folder, and whether one of its demos is a PB.
		std::vector< folder_t > run_folders( const demo_t* demos, std::size_t count ) {
			std::vector< folder_t > folders;

			for( std::size_t index = 0; index < count; ++index ) {
				const std::string name = folder_of( demos[ index ].m_file );

				if( name.empty( ) )
					continue;

				auto found = find_folder( folders, name );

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
			const demo_t&     demo = demos[ index ];
			const std::string name = folder_of( demo.m_file );

			// an attempt of its own.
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
			info.m_description = "How many that aren't PBs, 0 for all. A full game run counts as one.";

			info.m_type    = setting_type_t::integer;
			info.m_default = fallback;
			info.m_minimum = 0.0;
			info.m_maximum = 100000.0;

			keep = config.add( info );
		}

		return keep == invalid_setting ? static_cast< std::size_t >( fallback )
		                               : static_cast< std::size_t >( config.integer( keep ) );
	}

	// -- files, on the worker --

	namespace {
		// a finished recording to its place in the demos folder, the folder made first.
		void move_file( const std::string& source, const std::string& target ) {
			const fs::path from = fs::u8path( source );
			const fs::path to   = fs::u8path( target );

			std::error_code error;
			fs::create_directories( to.parent_path( ), error );
			fs::rename( from, to, error );

			if( !error )
				return;

			// another drive: copy, then remove the original.
			error.clear( );

			if( fs::copy_file( from, to, fs::copy_options::overwrite_existing, error ) )
				fs::remove( from, error );
		}

		void rename_folder( const std::string& source, const std::string& target, print_fn_t print ) {
			std::error_code error;
			fs::rename( fs::u8path( source ), fs::u8path( target ), error );

			if( !error || !print )
				return;

			// the index has the demos under the new name, so the Demos screen shows them as missing.
			const std::string line = "[p2sr] demos: a run's folder couldn't get its time (error " +
			                         std::to_string( error.value( ) ) + "); its demos are in " + source;
			print( nullptr, line.c_str( ) );
		}

		// a run's folder goes with its last demo.
		void remove_demo( const std::string& path, bool in_run ) {
			std::error_code error;
			fs::remove( fs::u8path( path ), error );

			if( in_run )
				fs::remove( fs::u8path( path ).parent_path( ), error );
		}
	}

	// -- starting and stopping --

	Demos::~Demos( ) {
		remove( );
	}

	bool Demos::install( const demos_sources_t& sources ) {
		if( !sources.m_events || sources.m_folder.empty( ) )
			return false;

		remove( );
		m_sources = sources;

		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		// the folder, and the worker that moves demos into it.
		std::error_code error;
		fs::create_directories( fs::u8path( m_sources.m_folder ), error );

		m_files.start( );

		if( m_sources.m_recorder ) {
			DemoRecorder::recording_listener_t listener{ };
			listener.m_context      = this;
			listener.m_closed       = member_callback< &Demos::file_closed >;
			listener.m_undone       = member_callback< &Demos::recording_undone >;
			listener.m_brought_back = member_callback< &Demos::recording_brought_back >;
			m_sources.m_recorder->set_recording_listener( listener );
		}

		// a level's attempt.
		Events& events = *sources.m_events;
		events.add_listener< frame_event_t >( member_callback< &Demos::on_frame >, this );
		events.add_listener< level_start_event_t >( member_callback< &Demos::on_level_start >, this );
		events.add_listener< cm_timer_stop_event_t >( member_callback< &Demos::on_timer_stop >, this );
		events.add_listener< restart_event_t >( member_callback< &Demos::on_restart >, this );
		events.add_listener< level_end_event_t >( member_callback< &Demos::on_level_end >, this );

		// a fullgame or chapter run.
		events.add_listener< mode_changed_event_t >( member_callback< &Demos::on_mode >, this );
		events.add_listener< timer_start_event_t >( member_callback< &Demos::on_run_start >, this );
		events.add_listener< timer_finish_event_t >( member_callback< &Demos::on_run_finish >, this );
		events.add_listener< timer_reset_event_t >( member_callback< &Demos::on_run_reset >, this );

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
				m_sources.m_recorder->set_recording_listener( { } );
		}

		m_files.stop( );
		m_sources  = { };
		m_in_level = false;
	}

	// -- a recording --

	// a recording for the level that runs; a run going owns it.
	void Demos::begin_recording( ) {
		if( !m_enabled || m_recording || m_other_recording )
			return;

		if( !m_sources.m_recorder || m_map.empty( ) )
			return;

		// each one has a name of its own: the worker may still be moving the last file when this one starts, and a
		// recording under the same name would write over it.
		m_started_at    = m_sources.m_unix_time( );
		m_name          = "p2sr_" + m_map + "_" + std::to_string( ++m_take );
		m_recording     = m_sources.m_recorder->start( m_name.c_str( ) );
		m_run_recording = m_recording && m_run;
	}

	void Demos::stop_recording( std::int32_t ticks ) {
		if( !m_recording )
			return;

		// the engine closes its file inside the stop, and file_closed( ) files it.
		m_end_ticks = ticks;
		m_sources.m_recorder->stop( );
		m_end_ticks = -1;

		// stopped between two levels' files: nothing was open to close.
		m_recording     = false;
		m_run_recording = false;
	}

	// the engine closed one of our recording's files: the level's file of a recording that goes on into the next
	// level, or its last one.
	void Demos::file_closed( const char* path, bool continues ) {
		if( !m_recording || !path || !path[ 0 ] )
			return;

		if( m_run_recording )
			file_run_demo( path );
		else
			file_attempt( path, m_end_ticks );

		if( !continues ) {
			m_recording     = false;
			m_run_recording = false;
		}
	}

	// a savestate load went back to before the recording: it never happened, and its file has no end.
	void Demos::recording_undone( const char* path ) {
		m_recording     = false;
		m_run_recording = false;

		if( path[ 0 ] )
			m_files.post( [ file = std::string{ path } ] { remove_demo( file, false ); } );
	}

	// a savestate load went back to an attempt whose demo is filed already: from here on it is another attempt, with a
	// demo of its own that starts where the first one did.
	bool Demos::recording_brought_back( ) {
		// a run going keeps its recording, as it does when the setting goes off.
		if( !m_enabled && !m_run )
			return false;

		// the first one was recorded under the same name, and may still be on its way out.
		m_files.flush( );
		m_finished.clear( );

		m_in_level      = true;
		m_recording     = true;
		m_run_recording = m_run;
		m_started_at    = m_sources.m_unix_time( );

		// the first one may be the PB by now.
		m_previous_pb = pb_ticks( m_map.c_str( ), "cm" );

		return true;
	}

	// an attempt's file moves into the demos folder under its final name, and goes into the index.
	void Demos::file_attempt( const std::string& source, std::int32_t ticks ) {
		const std::string name   = file_name( m_map.c_str( ), m_started_at, ticks, m_interval );
		const std::string target = m_sources.m_folder + "/" + name;

		// only an attempt that counts can be a PB demo.
		const bool counts = !m_sources.m_counts || m_sources.m_counts( m_sources.m_context );
		const bool faster = m_previous_pb == no_time || ticks < m_previous_pb;

		move_to_folder( source, target );

		if( ticks >= 0 )
			m_finished = target;

		demo_t demo{ };
		copy_text( demo.m_file, name );
		copy_text( demo.m_map, m_map );
		demo.m_ticks       = ticks < 0 ? 0 : ticks;
		demo.m_recorded_at = m_started_at;
		demo.m_pb          = ticks >= 0 && counts && faster;
		index_and_prune( &demo, 1 );
	}

	// one of the run's files moves into the run's folder. it is indexed with the others when the run ends.
	void Demos::file_run_demo( const std::string& source ) {
		// numbered in play order.
		const auto        number = static_cast< std::uint32_t >( m_run_demos.size( ) + 1 );
		const std::string name   = run_demo_name( number, m_map.c_str( ) );

		demo_t demo{ };
		copy_text( demo.m_file, name );
		copy_text( demo.m_map, m_map );
		demo.m_recorded_at = m_started_at;
		m_run_demos.push_back( demo );

		// the folder is named as a reset until the run finishes, so a run the game quit in the middle of is one
		// already.
		const std::string folder = run_folder( m_run_category.c_str( ), m_run_started_at, -1 );
		move_to_folder( source, m_sources.m_folder + "/" + folder + "/" + demo.m_file );
	}

	// the stamps queued the file's signature on the same worker as the engine closed it: it is appended before the
	// file moves.
	void Demos::move_to_folder( const std::string& source, const std::string& target ) {
		m_files.post( [ source, target ] { move_file( source, target ); } );
	}

	// the run ended: a finished one's folder takes its time, and its demos go into the index as one attempt, a PB
	// when it beat the last one.
	void Demos::end_run( std::int32_t ticks, bool finished ) {
		m_run = false;

		if( m_run_demos.empty( ) )
			return;

		const char*       category = m_run_category.c_str( );
		const std::string folder   = run_folder( category, m_run_started_at, finished ? ticks : -1, m_interval );

		if( finished ) {
			const std::string working = m_sources.m_folder + "/" + run_folder( category, m_run_started_at, -1 );
			const std::string target  = m_sources.m_folder + "/" + folder;

			m_files.post( [ working, target, print = m_sources.m_print ] { rename_folder( working, target, print ); } );
		}

		// what the index says of each.
		const bool timed  = finished && ticks >= 0;
		const bool faster = m_run_previous_pb == no_time || ticks < m_run_previous_pb;

		for( demo_t& demo : m_run_demos ) {
			const std::string file = folder + "/" + demo.m_file;
			copy_text( demo.m_file, file );
			demo.m_ticks = timed ? ticks : 0;
			demo.m_pb    = timed && !m_run_practice && faster;
		}

		// newest first, as the index lists them.
		std::reverse( m_run_demos.begin( ), m_run_demos.end( ) );
		index_and_prune( m_run_demos.data( ), m_run_demos.size( ) );
		m_run_demos.clear( );
	}

	// -- the index --

	// the PB a map or a run has in the store; no_time without one.
	std::int32_t Demos::pb_ticks( const char* map, const char* category ) const {
		chamber_stats_t stats{ };

		if( !m_sources.m_store || !m_sources.m_store->chamber( map, category, stats ) )
			return no_time;

		return stats.m_pb_ticks;
	}

	// the whole index, so a run's folder is never cut in two.
	std::vector< demo_t > Demos::stored_demos( const Store& store ) const {
		std::vector< demo_t > stored( m_sources.m_keep + 64 );
		std::size_t           found = store.demos( nullptr, stored.data( ), stored.size( ) );

		// a full list may not be all of it.
		while( found == stored.size( ) ) {
			stored.resize( stored.size( ) * 2 );
			found = store.demos( nullptr, stored.data( ), stored.size( ) );
		}

		stored.resize( found );

		return stored;
	}

	namespace {
		bool holds( const demo_t* demos, std::size_t count, const char* file ) noexcept {
			for( std::size_t index = 0; index < count; ++index ) {
				if( std::strcmp( demos[ index ].m_file, file ) == 0 )
					return true;
			}

			return false;
		}
	}

	// fresh (newest first) goes into the index, and what's over the limit goes, PBs never.
	void Demos::index_and_prune( const demo_t* fresh, std::size_t count ) {
		Store* store = m_sources.m_store;

		if( !store )
			return;

		for( std::size_t entry = count; entry > 0; --entry )
			store->record_demo( fresh[ entry - 1 ] );

		if( m_sources.m_keep == 0 )
			return;

		// the store writes on its worker, so its index may not hold these demos yet: they go in front, as the newest.
		std::vector< demo_t > index( fresh, fresh + count );

		for( const demo_t& demo : stored_demos( *store ) ) {
			if( !holds( fresh, count, demo.m_file ) )
				index.push_back( demo );
		}

		// the ones over the limit leave the index now, and the disk on the worker.
		for( const std::string& file : to_prune( index.data( ), index.size( ), m_sources.m_keep ) ) {
			store->forget_demo( file.c_str( ) );

			const std::string path   = m_sources.m_folder + "/" + file;
			const bool        in_run = file.find( '/' ) != std::string::npos;

			m_files.post( [ path, in_run ] { remove_demo( path, in_run ); } );
		}
	}

	bool Demos::delete_demo( const char* file ) {
		if( !m_files.running( ) || !file || !file[ 0 ] )
			return false;

		// a plain name in the demos folder: nothing outside it is ever deleted, and a run's demos only go together.
		if( std::strpbrk( file, "/\\:" ) || file[ 0 ] == '.' )
			return false;

		if( m_sources.m_store )
			m_sources.m_store->forget_demo( file );

		const std::string path = m_sources.m_folder + "/" + file;
		m_files.post( [ path ] { remove_demo( path, false ); } );

		return true;
	}

	// -- a level's attempt --

	void Demos::on_frame( const frame_event_t& event ) {
		if( event.m_state->m_interval_per_tick > 0.0f )
			m_interval = event.m_state->m_interval_per_tick;

		// recording that isn't ours means another tool (SAR) records.
		m_other_recording = event.m_state->m_demo_recording && !m_recording;
	}

	void Demos::on_level_start( const level_start_event_t& event ) {
		m_finished.clear( );
		m_in_level = true;

		if( !event.m_map || !event.m_map[ 0 ] )
			return;

		m_map = event.m_map;

		// a recording that went on through the load (a run's): its file for this level opened in the load and holds
		// this map from its start.
		if( m_recording ) {
			m_started_at = m_sources.m_unix_time( );
			return;
		}

		// the PB before this attempt decides whether it becomes one.
		m_previous_pb = pb_ticks( event.m_map, "cm" );
		begin_recording( );
	}

	// a finished attempt's demo ends at the finish: nothing after it (the run-finished panel, the player walking
	// around) is recorded, and Watch demo has the file at once. an attempt that ends without finishing is a reset,
	// filed at the restart or the level's end.
	void Demos::on_timer_stop( const cm_timer_stop_event_t& event ) {
		if( m_recording && !m_run_recording && event.m_finished )
			stop_recording( event.m_ticks );
	}

	// a run's recording goes on through a reload like through any load.
	void Demos::on_restart( const restart_event_t& ) {
		m_finished.clear( );

		if( !m_run_recording )
			stop_recording( );
	}

	// an attempt's recording ends with its level. a run's goes on through the load, so no tick between the two maps
	// is missing, as with SourceAutoRecord's sar_autorecord 1.
	void Demos::on_level_end( const level_end_event_t& ) {
		m_in_level = false;

		// the finished demo stays: Watch demo plays it once the panel left the map.
		if( !m_run_recording )
			stop_recording( );
	}

	// -- a fullgame or chapter run --

	void Demos::on_mode( const mode_changed_event_t& event ) {
		m_practice_mode = event.m_mode == run_mode_t::practice;
		m_run_practice  = m_run_practice || ( m_run && m_practice_mode );
	}

	void Demos::on_run_start( const timer_start_event_t& event ) {
		if( event.m_timer != timer_kind_t::fullgame )
			return;

		// a new run without the last one's end: that one was reset.
		if( m_run ) {
			stop_recording( );
			end_run( -1, false );

			if( m_in_level )
				begin_recording( );
		}

		// the recording of the level it starts in, which began before the start rule fired, is its first demo, so no
		// tick of the run is missing. one that ended before stays a demo of its own.
		m_run            = true;
		m_run_recording  = m_recording;
		m_run_category   = event.m_category ? event.m_category : "";
		m_run_started_at = m_sources.m_unix_time( );
		m_run_practice   = m_practice_mode;
		m_run_demos.clear( );

		// the PB before this run decides whether it becomes one.
		m_run_previous_pb = event.m_map ? pb_ticks( event.m_map, m_run_category.c_str( ) ) : no_time;
	}

	// the run's last demo stops at its finish, like a chamber's.
	void Demos::on_run_finish( const timer_finish_event_t& event ) {
		if( event.m_timer != timer_kind_t::fullgame || !m_run )
			return;

		if( m_run_recording )
			stop_recording( );

		end_run( event.m_ticks, true );
	}

	// a reset run keeps what it recorded until now.
	void Demos::on_run_reset( const timer_reset_event_t& ) {
		if( !m_run )
			return;

		const bool had = m_run_recording;

		if( had )
			stop_recording( );

		end_run( -1, false );

		// the level goes on in a recording of its own, which a run starting in it right away (a new start, a coop
		// host's) takes as its first demo.
		if( had && m_in_level )
			begin_recording( );
	}
}
