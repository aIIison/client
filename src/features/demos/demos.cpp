#include "demos.h"

#include "callback.h"
#include "clock.h"
#include "config.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>

// records every attempt, and files its demo: named, in the demos folder, in the index, with the old ones pruned.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;
	}

	// -- files --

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

		// false when the folder keeps its name. it is tried for up to half a second: an antivirus may hold a new file in
		// it for a moment.
		bool rename_folder( const std::string& source, const std::string& target, print_fn_t print ) {
			std::error_code error;

			for( int attempt = 0; attempt < 10; ++attempt ) {
				fs::rename( fs::u8path( source ), fs::u8path( target ), error );

				if( !error )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );
			}

			if( print ) {
				const std::string line = "[p2sr] demos: a run's folder couldn't get its time (error " +
				                         std::to_string( error.value( ) ) + "); its demos are in " + source;
				print( nullptr, line.c_str( ) );
			}

			return false;
		}

		// false when the file is still there.
		bool remove_file( const fs::path& path ) {
			std::error_code error;
			fs::remove( path, error );

			return !error;
		}

		// deletes a demo's file, as the index names it. false when it is still there.
		bool remove_demo( const std::string& folder, const std::string& file ) {
			const fs::path name = fs::u8path( file );

			// whatever the index says, nothing outside the demos folder is ever deleted.
			if( name.has_root_path( ) || std::find( name.begin( ), name.end( ), ".." ) != name.end( ) )
				return false;

			const fs::path path = fs::u8path( folder ) / name;

			if( !remove_file( path ) )
				return false;

			// a run's folder goes with its last demo; one that still holds a file of the player's stays.
			std::error_code error;

			if( name.has_parent_path( ) && fs::is_empty( path.parent_path( ), error ) )
				remove_file( path.parent_path( ) );

			return true;
		}

		// deletes demos' files. which ones are gone: their rows go too, and a file that couldn't go keeps its row, so
		// the index stays true.
		std::vector< std::string > remove_demos( const std::string& folder, const std::vector< std::string >& files ) {
			std::vector< std::string > gone;

			for( const std::string& file : files ) {
				if( remove_demo( folder, file ) )
					gone.push_back( file );
			}

			return gone;
		}

		void forget_demos( Store& store, const std::vector< std::string >& files ) {
			for( const std::string& file : files )
				store.forget_demo( file.c_str( ) );
		}

		// earlier versions indexed a workshop map's demos in the folders of its name, where the game couldn't write
		// one: those rows lead nowhere, and each would take the place of a demo that is there.
		void forget_unwritten( Store& store ) {
			for( const demo_t& demo : stored_demos( store ) ) {
				if( !run_demo( demo.m_file ) && !folder_of( demo.m_file ).empty( ) )
					store.forget_demo( demo.m_file );
			}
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

		if( m_sources.m_store )
			forget_unwritten( *m_sources.m_store );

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

		if( m_config )
			m_config->remove_listener( member_callback< &Demos::on_setting >, this );

		m_files.stop( );
		update_index( );
		m_sources  = { };
		m_config   = nullptr;
		m_in_level = false;
	}

	void Demos::flush( ) {
		m_files.flush( );
		update_index( );
	}

	bool Demos::follow_keep( Config& config ) {
		set_keep( keep_setting( config ) );

		if( !config.add_listener( member_callback< &Demos::on_setting >, this ) )
			return false;

		m_config = &config;

		return true;
	}

	// whichever setting changed, the number is read again.
	void Demos::on_setting( setting_id_t ) {
		set_keep( keep_setting( *m_config ) );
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
		m_name          = recording_name( m_map.c_str( ), ++m_take );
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

	// the recording never happened: a savestate load went back to before it, and its file has no end, or it never got a
	// file.
	void Demos::recording_undone( const char* path ) {
		m_recording     = false;
		m_run_recording = false;

		if( path[ 0 ] )
			m_files.post( [ file = fs::u8path( path ) ] { remove_file( file ); } );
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
		index_demos( { demo } );
		prune( { demo } );
	}

	// one of the run's files moves into the run's folder. it is indexed with the others when the run ends.
	void Demos::file_run_demo( const std::string& source ) {
		// the folder is named as a reset until the run finishes, so a run the game quit in the middle of is one
		// already.
		const std::string folder = run_folder( m_run_category.c_str( ), m_run_started_at, -1 );

		// numbered in play order.
		const auto        number = static_cast< std::uint32_t >( m_run_demos.size( ) + 1 );
		const std::string name   = folder + "/" + run_demo_name( number, m_map.c_str( ) );

		demo_t demo{ };
		copy_text( demo.m_file, name );
		copy_text( demo.m_map, m_map );
		demo.m_recorded_at = m_started_at;
		m_run_demos.push_back( demo );

		move_to_folder( source, m_sources.m_folder + "/" + demo.m_file );
	}

	// the stamps queued the file's signature on the same worker as the engine closed it: it is appended before the
	// file moves.
	void Demos::move_to_folder( const std::string& source, const std::string& target ) {
		m_files.post( [ source, target ] { move_file( source, target ); } );
	}

	// the run ended: its demos go into the index as one attempt, a PB when it beat the last one.
	void Demos::end_run( std::int32_t ticks, bool finished ) {
		m_run = false;

		if( m_run_demos.empty( ) )
			return;

		// what the index says of each: only a run that counts can be the PB.
		const bool timed  = finished && ticks >= 0;
		const bool counts = !m_sources.m_run_counts || m_sources.m_run_counts( m_sources.m_context );
		const bool faster = m_run_previous_pb == no_time || ticks < m_run_previous_pb;

		for( demo_t& demo : m_run_demos ) {
			demo.m_ticks = timed ? ticks : 0;
			demo.m_pb    = timed && counts && faster;
		}

		// a finished run's folder gets its time, and only the worker knows whether that works: the index waits for it.
		if( timed ) {
			const std::string folder = run_folder( m_run_category.c_str( ), m_run_started_at, ticks, m_interval );
			m_files.post( [ this, folder, run = m_run_demos ] { file_finished_run( folder, run ); } );
		}
		else {
			index_demos( m_run_demos );
		}

		// a chapter's run ends in a load, where the next frame is seconds away: wait for the worker instead.
		if( timed && !m_in_level )
			m_files.flush( );

		// the clean-up comes before the index gets the run under its new name: the run could count twice.
		prune( m_run_demos );
		update_index( );
		m_run_demos.clear( );
	}

	// the run's folder gets its time. when that fails it keeps its name, and the index has the demos under that one.
	void Demos::file_finished_run( const std::string& folder, std::vector< demo_t > run ) {
		const std::string working = m_sources.m_folder + "/" + attempt_of( run.front( ).m_file );
		const std::string target  = m_sources.m_folder + "/" + folder;

		if( rename_folder( working, target, m_sources.m_print ) ) {
			for( demo_t& demo : run )
				copy_text( demo.m_file, folder + "/" + base_name( demo.m_file ) );
		}

		// the game thread puts them into the index.
		const std::lock_guard lock{ m_done_mutex };
		m_filed.insert( m_filed.end( ), run.begin( ), run.end( ) );
		m_any_done = true;
	}

	// -- the index --

	// the PB a map or a run has in the store; no_time without one.
	std::int32_t Demos::pb_ticks( const char* map, const char* category ) const {
		chamber_stats_t stats{ };

		if( !m_sources.m_store || !m_sources.m_store->chamber( map, category, stats ) )
			return no_time;

		return stats.m_pb_ticks;
	}

	namespace {
		bool holds( const std::vector< demo_t >& demos, const char* file ) noexcept {
			for( const demo_t& demo : demos ) {
				if( std::strcmp( demo.m_file, file ) == 0 )
					return true;
			}

			return false;
		}
	}

	void Demos::index_demos( const std::vector< demo_t >& demos ) {
		if( !m_sources.m_store )
			return;

		for( const demo_t& demo : demos )
			m_sources.m_store->record_demo( demo );
	}

	// the oldest demos over the limit go, PBs never. fresh counts as the newest.
	void Demos::prune( const std::vector< demo_t >& fresh ) {
		if( !m_sources.m_store || m_sources.m_keep == 0 )
			return;

		// the index may not hold them yet, so they go in front of what it has.
		std::vector< demo_t > index = fresh;

		for( const demo_t& demo : stored_demos( *m_sources.m_store ) ) {
			if( !holds( fresh, demo.m_file ) )
				index.push_back( demo );
		}

		// the ones over the limit go on the worker.
		const std::vector< std::string > over = to_prune( index.data( ), index.size( ), m_sources.m_keep );

		if( !over.empty( ) )
			m_files.post( [ this, over ] { delete_old( over ); } );
	}

	void Demos::delete_old( const std::vector< std::string >& files ) {
		const std::vector< std::string > gone = remove_demos( m_sources.m_folder, files );
		const std::lock_guard            lock{ m_done_mutex };
		m_deleted.insert( m_deleted.end( ), gone.begin( ), gone.end( ) );
		m_any_done = true;
	}

	// what the worker did since the last time goes into the index.
	void Demos::update_index( ) {
		if( !m_any_done )
			return;

		const std::lock_guard lock{ m_done_mutex };
		index_demos( m_filed );

		if( m_sources.m_store )
			forget_demos( *m_sources.m_store, m_deleted );

		m_filed.clear( );
		m_deleted.clear( );
		m_any_done = false;
	}

	bool Demos::delete_demo( const char* file ) {
		Store* store = m_sources.m_store;

		if( !store || !file )
			return false;

		// a name the index has, and no other.
		const std::vector< demo_t > index = stored_demos( *store );

		if( !holds( index, file ) )
			return false;

		// a run's demos only go together: one missing map would spoil the run's proof.
		const std::string          attempt = attempt_of( file );
		std::vector< std::string > names;

		for( const demo_t& demo : index ) {
			if( attempt_of( demo.m_file ) == attempt )
				names.emplace_back( demo.m_file );
		}

		// the worker may still be moving one of them.
		flush( );

		const std::vector< std::string > gone = remove_demos( m_sources.m_folder, names );
		forget_demos( *store, gone );

		return gone.size( ) == names.size( );
	}

	// -- a level's attempt --

	void Demos::on_frame( const frame_event_t& event ) {
		if( event.m_state->m_interval_per_tick > 0.0f )
			m_interval = event.m_state->m_interval_per_tick;

		// recording that isn't ours means another tool (SAR) records.
		m_other_recording = event.m_state->m_demo_recording && !m_recording;

		update_index( );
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
