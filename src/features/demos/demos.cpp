#include "demos.h"

#include "callback.h"
#include "clock.h"
#include "config.h"
#include "text.h"
#include "workshop_map.h"
#include "run/timer.h"
#include "workshop/workshop_run.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <vector>

// records every attempt, and files its demo: named, in the demos folder, in the index, with the old ones pruned.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;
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

		// the names of an earlier game's recordings that still wait have small numbers: none is used again.
		if( m_demo_folder.open( m_sources.m_folder, m_sources.m_print ) )
			m_take = static_cast< std::uint32_t >( m_sources.m_unix_time( ) );

		m_files.start( );
		read_folder( );
		m_files.post( [ this ] { m_demo_folder.file_left( ); } );

		if( m_sources.m_recorder ) {
			DemoRecorder::recording_listener_t listener{ };
			listener.m_context      = this;
			listener.m_opened       = member_callback< &Demos::file_opened >;
			listener.m_closed       = member_callback< &Demos::file_closed >;
			listener.m_undone       = member_callback< &Demos::recording_undone >;
			listener.m_brought_back = member_callback< &Demos::recording_brought_back >;
			m_sources.m_recorder->set_recording_listener( listener );
		}

		// a level's attempt.
		Events& events = *sources.m_events;
		events.add_listener< frame_event_t >( member_callback< &Demos::on_frame >, this );
		events.add_listener< map_loaded_event_t >( member_callback< &Demos::on_map_loaded >, this );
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

	// the index and the folder, as an earlier start left them, get into step again.
	void Demos::read_folder( ) {
		Store* store = m_sources.m_store;

		// without the index every demo would be missing in it.
		if( !store || !store->opened( ) )
			return;

		std::vector< demo_t > index;

		for( const demo_t& demo : stored_demos( *store ) ) {
			// earlier versions indexed a workshop map's demos in the folders of its name, where the game couldn't write
			// one: those rows lead nowhere, and each would take the place of a demo that is there.
			if( !run_demo( demo.m_file ) && !folder_of( demo.m_file ).empty( ) )
				store->forget_demo( demo.m_file );
			else
				index.push_back( demo );
		}

		m_files.post( [ this, index ] { m_demo_folder.catch_up( index ); } );
	}

	void Demos::remove( ) {
		// the game quits: a run going ends as a reset, with what it has.
		if( m_sources.m_events ) {
			m_sources.m_events->remove_listeners( this );
			stop_recording( );

			if( m_run )
				end_run( -1 );

			if( m_sources.m_recorder )
				m_sources.m_recorder->set_recording_listener( { } );
		}

		if( m_config )
			m_config->remove_listener( member_callback< &Demos::on_setting >, this );

		// the last try for what couldn't be moved. nobody sees a notice any more.
		m_files.post( [ this ] { m_demo_folder.file_waiting( ); } );
		m_files.stop( );
		m_sources.m_notice        = nullptr;
		m_sources.m_attempt_filed = nullptr;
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

	// is the map that runs one of the run going? then what records it is the run's.
	bool Demos::records_run( ) const {
		return m_run && ( !m_sources.m_run_map || m_sources.m_run_map( m_sources.m_context, m_map.c_str( ) ) );
	}

	// a recording for the level that runs.
	void Demos::begin_recording( ) {
		if( !on( ) || m_recording || m_other_recording )
			return;

		if( !m_sources.m_recorder || m_map.empty( ) )
			return;

		// each one has a name of its own: the worker may still be moving the last file when this one starts, and a
		// recording under the same name would write over it.
		m_started_at    = m_sources.m_unix_time( );
		m_name          = recording_name( m_map.c_str( ), ++m_take );
		m_recording     = m_sources.m_recorder->start( m_name.c_str( ) );
		m_run_recording = m_recording && records_run( );
	}

	void Demos::stop_recording( std::int32_t ticks ) {
		// only an attempt that counts can be a PB demo.
		const bool counts = !m_sources.m_counts || m_sources.m_counts( m_sources.m_context );
		const bool faster = m_previous_pb == no_time || ticks < m_previous_pb;

		m_end = { ticks, ticks >= 0 && counts && faster, false };
		end_recording( );
	}

	void Demos::finish_workshop( std::int32_t ticks, bool pb, bool last_part ) {
		if( m_run_recording )
			return;

		m_finished.clear( );
		m_end = { ticks, pb, last_part };
		end_recording( );
	}

	void Demos::end_recording( ) {
		// the engine closes its file inside the stop, and file_closed( ) files it.
		if( m_recording )
			m_sources.m_recorder->stop( );

		m_end = { };

		// whatever the recorder said of it, it is over.
		m_recording     = false;
		m_run_recording = false;
		m_between_files = false;
	}

	// the engine opened a file of the recording that runs. a run that ended before it has its end in this one.
	void Demos::file_opened( ) {
		m_between_files = false;

		if( !m_run_ends )
			return;

		end_recording( );
		end_run( m_run_end_ticks );
	}

	// the engine closed one of our recording's files: the level's file of a recording that goes on into the next
	// level, or its last one.
	void Demos::file_closed( const char* path, bool continues ) {
		if( !m_recording || !path || !path[ 0 ] )
			return;

		if( m_run_recording )
			file_run_demo( path );
		else
			file_attempt( path );

		if( !continues ) {
			m_recording     = false;
			m_run_recording = false;
		}
	}

	// the recording is over, and has no file to keep: a savestate load went back to before it, or none was open.
	void Demos::recording_undone( const char* path ) {
		m_recording     = false;
		m_run_recording = false;
		m_between_files = false;

		if( path[ 0 ] )
			m_files.post( [ file = std::string{ path } ] { DemoFolder::discard( file ); } );

		// no next file comes for a run that waited for one.
		if( m_run_ends )
			end_run( m_run_end_ticks );
	}

	// a savestate load went back to an attempt whose demo is filed already: from here on it is another attempt, with a
	// demo of its own that starts where the first one did.
	bool Demos::recording_brought_back( ) {
		// a run going keeps its recording, as it does when the setting goes off.
		const bool of_run = records_run( );

		if( !on( ) && !of_run )
			return false;

		// the first one was recorded under the same name, and may still be on its way out.
		m_files.flush( );
		m_finished.clear( );

		// it still waits there: a new one would write over it.
		if( m_demo_folder.waiting( ) )
			return false;

		m_in_level      = true;
		m_recording     = true;
		m_run_recording = of_run;
		m_started_at    = m_sources.m_unix_time( );

		// the first one may be the PB by now.
		m_previous_pb = pb_ticks( m_map.c_str( ), timer::cm_category );

		return true;
	}

	// an attempt's file moves into the demos folder under its final name, and the index gets it.
	void Demos::file_attempt( const std::string& source ) {
		const std::int32_t ticks    = m_end.m_ticks;
		const auto         named_as = m_end.m_last_part ? &last_part_name : &file_name;

		demo_t demo{ };
		copy_text( demo.m_file, named_as( m_map.c_str( ), m_started_at, ticks, m_interval ) );
		copy_text( demo.m_map, m_map );
		demo.m_ticks       = std::max( ticks, 0 );
		demo.m_recorded_at = m_started_at;
		demo.m_pb          = m_end.m_pb;

		const std::uint32_t attempt = ++m_attempts;

		if( ticks >= 0 ) {
			m_finished         = m_sources.m_folder + "/" + demo.m_file;
			m_finished_attempt = attempt;
			m_finished_filed   = false;
		}

		// the stamps queued the file's signature on the same worker as the engine closed it: it is appended before the
		// file moves.
		m_files.post( [ this, source, demo, attempt ] { m_demo_folder.file_attempt( source, demo, attempt ); } );
		prune( demo );
	}

	// one of the run's files moves into the run's folder. the index gets it with the others when the run ends.
	void Demos::file_run_demo( const std::string& source ) {
		// the folder is named as a reset until the run finishes, so a run the game quit in the middle of is one
		// already. its demos are numbered in play order.
		const std::string folder = run_folder( m_run_category.c_str( ), m_run_started_at, -1 );
		const std::string name   = run_demo_name( ++m_run_files, m_map.c_str( ) );

		demo_t demo{ };
		copy_text( demo.m_file, folder + "/" + name );
		copy_text( demo.m_map, m_map );
		demo.m_recorded_at = m_started_at;

		m_files.post( [ this, source, demo ] { m_demo_folder.file_run_demo( source, demo ); } );
	}

	// the run ended: its demos go into the index as one attempt, a PB when it beat the last one.
	void Demos::end_run( std::int32_t ticks ) {
		m_run      = false;
		m_run_ends = false;

		if( m_run_files == 0 )
			return;

		// only a run that counts can be the PB.
		const bool counts = !m_sources.m_run_counts || m_sources.m_run_counts( m_sources.m_context );
		const bool faster = m_run_previous_pb == no_time || ticks < m_run_previous_pb;
		const bool pb     = ticks >= 0 && counts && faster;

		m_files.post( [ this, ticks, pb, interval = m_interval ] { m_demo_folder.end_run( ticks, pb, interval ); } );

		// a chapter's run ends in a load, where the next frame is seconds away: wait for the worker instead.
		if( ticks >= 0 && !m_in_level )
			m_files.flush( );

		// the clean-up counts it as one run, before the index has any of its demos.
		demo_t run{ };
		copy_text( run.m_file, run_folder( m_run_category.c_str( ), m_run_started_at, ticks, m_interval ) + "/" );
		run.m_pb = pb;
		prune( run );
		update_index( );
	}

	// -- the index --

	// the PB a map or a run has in the store; no_time without one.
	std::int32_t Demos::pb_ticks( const char* map, const char* category ) const {
		chamber_stats_t stats{ };

		if( !m_sources.m_store || !m_sources.m_store->chamber( map, category, stats ) )
			return no_time;

		return stats.m_pb_ticks;
	}

	std::int32_t Demos::workshop_pb_ticks( const char* map ) const {
		chamber_stats_t stats{ };
		const bool      played = m_sources.m_store && workshop::read_stats( *m_sources.m_store, map, stats );

		return played ? stats.m_pb_ticks : no_time;
	}

	// the oldest demos over the limit go, PBs never. fresh is on its way into the index, as the newest.
	void Demos::prune( const demo_t& fresh ) {
		if( !m_sources.m_store || m_sources.m_keep == 0 )
			return;

		std::vector< demo_t > index = stored_demos( *m_sources.m_store );
		index.insert( index.begin( ), fresh );

		// the ones over the limit go on the worker.
		const std::vector< std::string > over = to_prune( index.data( ), index.size( ), m_sources.m_keep );

		if( !over.empty( ) )
			m_files.post( [ this, over ] { m_demo_folder.remove( over ); } );
	}

	// a demo found without a row is a PB's when its time is the PB that stands, or beat all there were.
	void Demos::mark_pbs( std::vector< demo_t >& found ) const {
		// a run's is stored under the map of its first demo.
		std::map< std::string, std::int32_t > pbs;

		for( demo_t& demo : found ) {
			const auto [ entry, first ] = pbs.try_emplace( attempt_of( demo.m_file ), no_time );

			if( first ) {
				if( run_demo( demo.m_file ) )
					entry->second = pb_ticks( demo.m_map, run_category( demo.m_file ).c_str( ) );
				else if( workshop_map( demo.m_map ) )
					entry->second = workshop_pb_ticks( demo.m_map );
				else
					entry->second = pb_ticks( demo.m_map, timer::cm_category );
			}

			const std::int32_t pb = entry->second;
			demo.m_pb             = !reset_demo( demo ) && ( pb == no_time || demo.m_ticks <= pb );
		}
	}

	// what the worker did since the last time goes into the index.
	void Demos::update_index( ) {
		DemoFolder::changes_t changes;

		if( !m_demo_folder.take( changes ) )
			return;

		for( const DemoFolder::filed_attempt_t& filed : changes.m_attempts ) {
			const std::string path = filed.m_file.empty( ) ? "" : m_sources.m_folder + "/" + filed.m_file;

			// the finished one may have another name than it was meant to get, or none.
			if( filed.m_attempt == finished_attempt( ) ) {
				m_finished       = path;
				m_finished_filed = true;
			}

			if( m_sources.m_attempt_filed )
				m_sources.m_attempt_filed( m_sources.m_context, filed.m_attempt, path );
		}

		if( changes.m_stuck && m_sources.m_notice )
			m_sources.m_notice( m_sources.m_context, "A demo couldn't be saved yet: another program has it open" );

		Store* store = m_sources.m_store;

		if( !store )
			return;

		mark_pbs( changes.m_found );

		for( const std::string& file : changes.m_gone )
			store->forget_demo( file.c_str( ) );

		for( const std::vector< demo_t >* demos : { &changes.m_found, &changes.m_filed } ) {
			for( const demo_t& demo : *demos )
				store->record_demo( demo );
		}
	}

	bool Demos::delete_demo( const char* file ) {
		Store* store = m_sources.m_store;

		if( !store || !file )
			return false;

		// the worker may still be moving it.
		flush( );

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

		// a file that couldn't go keeps its row, so the index stays true.
		const std::vector< std::string > gone = remove_demos( m_sources.m_folder, names );

		for( const std::string& name : gone )
			store->forget_demo( name.c_str( ) );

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

	// a run's file for this map opens now. one that only takes the run's end closes before the level starts.
	void Demos::on_map_loaded( const map_loaded_event_t& event ) {
		if( event.m_map && event.m_map[ 0 ] )
			m_map = event.m_map;
	}

	void Demos::on_level_start( const level_start_event_t& event ) {
		m_finished.clear( );
		m_in_level = true;

		if( !event.m_map || !event.m_map[ 0 ] )
			return;

		m_map = event.m_map;

		// the PB before this attempt decides whether it becomes one.
		m_previous_pb = pb_ticks( event.m_map, timer::cm_category );

		if( !m_recording ) {
			begin_recording( );
			if( m_recording && m_sources.m_level_demo )
				m_sources.m_level_demo( m_sources.m_context, m_name.c_str( ) );

			return;
		}

		// a recording that went on through the load (a run's): its file for this level opened in the load and holds
		// this map from its start, whether the map is the run's or not.
		m_started_at    = m_sources.m_unix_time( );
		m_run_recording = records_run( );
	}

	// a finished attempt's demo ends at the finish: nothing after it (the run-finished panel, the player walking
	// around) is recorded, and Watch demo has the file at once. an attempt that ends without finishing is a reset,
	// filed at the restart or the level's end.
	void Demos::on_timer_stop( const cm_timer_stop_event_t& event ) {
		if( m_run_recording || !event.m_finished )
			return;

		// an earlier finish, before a savestate load, may have left its demo here: this one has its own or none.
		m_finished.clear( );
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

		m_between_files = m_run_recording;
	}

	// -- a fullgame or chapter run --

	void Demos::on_run_start( const timer_start_event_t& event ) {
		// a chamber's attempt: a map may only be in challenge mode since its level began.
		if( event.m_timer != timer_kind_t::fullgame ) {
			m_run_recording = false;
			return;
		}

		// a new run without the last one's end: that one was reset. one that still waited for its last file leaves the
		// file to this run, whose start is held for it too.
		if( m_run_ends )
			end_run( m_run_end_ticks );
		else if( m_run )
			reset_run( );

		m_run          = true;
		m_run_category = event.m_category ? event.m_category : "";

		// a coop guest's that goes on gets its demos where the ones before it are.
		if( event.m_goes_on && m_run_files > 0 )
			m_files.post( [ this ] { m_demo_folder.go_on( ); } );
		else {
			m_run_files      = 0;
			m_run_started_at = m_sources.m_unix_time( );
		}

		// the recording of the level it starts in, which began before the start rule fired, is its first demo, so no
		// tick of the run is missing. one that ended before stays a demo of its own.
		m_run_recording = m_recording && records_run( );

		// the PB before this run decides whether it becomes one.
		m_run_previous_pb = event.m_map ? pb_ticks( event.m_map, m_run_category.c_str( ) ) : no_time;
	}

	// the run's last demo stops at its finish, like a chamber's.
	void Demos::on_run_finish( const timer_finish_event_t& event ) {
		if( event.m_timer != timer_kind_t::fullgame || !m_run )
			return;

		if( end_with_next_file( event.m_ticks ) )
			return;

		if( m_run_recording )
			stop_recording( );

		end_run( event.m_ticks );
	}

	void Demos::on_run_reset( const timer_reset_event_t& event ) {
		if( event.m_timer != timer_kind_t::fullgame || !m_run )
			return;

		if( !end_with_next_file( -1 ) )
			reset_run( );
	}

	// between two files no demo takes the run's end: the recording goes on until the next one has it.
	bool Demos::end_with_next_file( std::int32_t ticks ) {
		if( !m_run_recording || !m_between_files )
			return false;

		m_run_ends      = true;
		m_run_end_ticks = ticks;

		return true;
	}

	// a reset run keeps what it recorded until now.
	void Demos::reset_run( ) {
		const bool had = m_run_recording;

		if( had )
			stop_recording( );

		end_run( -1 );

		// the level goes on in a recording of its own, which a run starting in it right away (a new start, a coop
		// host's) takes as its first demo.
		if( had && m_in_level )
			begin_recording( );
	}
}
