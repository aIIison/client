#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "config.h"
#include "demos.h"
#include "engine_demo_recorder.h"
#include "os.h"
#include "stability/entity_serials.h"
#include "text.h"
#include "version.h"

#include <chrono>
#include <utility>

// writes the client's data into every demo the game records: what the client is and does at each file's start,
// each change after it, the timer's entries, and the signature once the file is closed.
namespace p2sr::demos {
	namespace {
		std::int64_t system_milliseconds( ) {
			const auto now = std::chrono::system_clock::now( ).time_since_epoch( );

			return std::chrono::duration_cast< std::chrono::milliseconds >( now ).count( );
		}
	}

	// -- starting and stopping --

	DemoStamps::DemoStamps( )
	    : SelfAdding{ "demo_stamps", stage_t::demos }, m_unix_milliseconds{ &system_milliseconds } {
		needs< EngineDemoRecorder >( );
	}

	void DemoStamps::install( ) {
		const auto library = os::module_containing( reinterpret_cast< const void* >( &version ) );
		m_client_library   = os::module_path( library );

		listen_to_events( );

		// the client's own settings.
		if( !config( ).add_listener( member_callback< &DemoStamps::on_setting >, this ) )
			fail( "there is no room for its listener to the settings" );

		// hash the client's files and the game's ahead of the first demo.
		m_stop = false;
		restart_history( "the client came in" );
		m_scripts.start( );
		m_files.ask( );
		m_hashing.start( );
		m_hashing.post( [ this ] { hash_files( ); } );

		listen_to_scripts( );
		listen_to_gameplay( );

		// what the console does, from the first command on: a recording has what led to its level's start.
		game( ).command_watch( ).listen( member_callback< &DemoStamps::command_ran >, this );
	}

	void DemoStamps::listen_to_events( ) {
		// the game.
		listen< &DemoStamps::on_frame >( );
		listen< &DemoStamps::on_map_loaded >( );

		// the timers.
		listen< &DemoStamps::on_timer_start >( );
		listen< &DemoStamps::on_timer_split >( );
		listen< &DemoStamps::on_timer_reset >( );
		listen< &DemoStamps::on_timer_finish >( );
		listen< &DemoStamps::on_cm_timer_stop >( );

		// what ends a run without a finish.
		listen< &DemoStamps::on_restart >( );
		listen< &DemoStamps::on_client_shutdown >( );
		listen< &DemoStamps::on_level_start >( );
		listen< &DemoStamps::on_level_end >( );
	}

	// the texts the game compiles its scripts from.
	void DemoStamps::listen_to_scripts( ) {
		ScriptCompiler::listener_t listener{ };
		listener.m_made    = member_callback< &DemoStamps::script_machine_made >;
		listener.m_gone    = member_callback< &DemoStamps::script_machine_gone >;
		listener.m_input   = member_callback< &DemoStamps::script_input >;
		listener.m_context = this;

		game( ).script_compiler( ).listen( listener );
	}

	// what happens in the level.
	void DemoStamps::listen_to_gameplay( ) {
		GameplayWatch::listener_t listener{ };
		listener.m_listens    = member_callback< &DemoStamps::watching >;
		listener.m_input      = member_callback< &DemoStamps::entity_input >;
		listener.m_portal     = member_callback< &DemoStamps::portal_seen >;
		listener.m_crouch_fly = member_callback< &DemoStamps::crouch_fly_seen >;
		listener.m_finish     = member_callback< &DemoStamps::challenge_finished >;
		listener.m_context    = this;

		game( ).gameplay( ).listen( listener );

		EntitySerials& serials = get< PreventEhm >( ).serials( );
		serials.set_applied_listener( member_callback< &DemoStamps::serial_applied >, this );
	}

	void DemoStamps::remove( ) {
		// nothing calls us any more.
		game( ).script_compiler( ).listen( { } );
		game( ).gameplay( ).listen( { } );
		game( ).command_watch( ).listen( nullptr, nullptr );
		get< PreventEhm >( ).serials( ).set_applied_listener( nullptr, nullptr );

		config( ).remove_listener( member_callback< &DemoStamps::on_setting >, this );
		game( ).set_demo_variable_listener( nullptr, nullptr );

		// the worker ends before what it reads goes.
		m_stop = true;
		m_hashing.stop( );
		m_scripts.stop( );

		// back to the state from before install.
		m_file_waits     = false;
		m_recording      = false;
		m_stamping       = false;
		m_held           = { };
		m_history        = { };
		m_history_start  = { };
		m_buttons        = { };
		m_pause          = { };
		m_playing        = false;
		m_has_run_save   = false;
		m_start_listener = nullptr;
		m_start_context  = nullptr;

		m_bindings.clear( );
		m_record.clear( );
		m_seen.clear( );
		m_missing.clear( );
		m_modpacks.clear( );
		m_content_hud.clear( );
		m_inputs.clear( );
		m_places = { };

		const std::lock_guard lock{ m_hash_mutex };
		m_hashes.clear( );
	}

	// -- writing one message --

	// not between a level's sign-on and its full update, nor while a level change winds the old file down (its tick
	// below 0).
	bool DemoStamps::takes_data( ) const {
		return m_recording && m_stamping && !m_ended && game( ).demo_takes_data( );
	}

	stamp::moment_t DemoStamps::now( ) const {
		stamp::moment_t moment{ m_unix_milliseconds( ), m_tick, {} };
		copy_text( moment.m_map, m_map );

		return moment;
	}

	bool DemoStamps::write( const stamp::MessageWriter& message, stream_t stream ) {
		remember( message, stream );

		return put( message, stream );
	}

	bool DemoStamps::put( const stamp::MessageWriter& message, stream_t stream ) {
		// without a recording only a run's own messages wait for one, and once its file is open, the level's.
		const bool of_run   = stream == stream_t::run || stream == stream_t::timer;
		const bool of_level = stream == stream_t::entity_inputs || stream == stream_t::gameplay;

		if( !m_recording && !of_run && !( of_level && m_file_waits ) )
			return false;

		if( !message.ok( ) ) {
			m_held.lose( stream, "too long", 1, now( ) );
			return false;
		}

		// what came before it goes in first.
		if( stream != stream_t::entity_inputs )
			write_inputs( );

		if( takes_data( ) && settle( ) && game( ).write_demo_data( message.data( ), message.size( ) ) )
			return true;

		m_held.hold( stream, message, now( ), m_opening ? stamp::file_part_t::start : stamp::file_part_t::later );

		return false;
	}

	// everything that waits goes in. false when the demo took less.
	bool DemoStamps::settle( ) {
		if( m_held.empty( ) )
			return true;

		const bool with_id = m_held.holds( m_run_id );
		const bool lost    = m_held.lost( );

		if( !m_held.deliver( game( ) ) )
			return false;

		m_id_written = m_id_written || with_id;

		if( lost )
			m_incomplete = true;

		return true;
	}

	// -- a demo file --

	void DemoStamps::file_ready( ) {
		if( !works( ) )
			return;

		m_file_waits = true;
		m_ended      = false;

		start_file( );
	}

	// what a file starts with, once it takes data: at once, or at a later frame's tick.
	void DemoStamps::start_file( ) {
		if( !m_file_waits || !game( ).demo_takes_data( ) )
			return;

		// what came before the first tick waits with the rest.
		write_inputs( );
		m_file_waits = false;

		// a recording that goes through a level change has a file per level.
		const bool continued = m_recording;

		if( !continued )
			m_told_incomplete = false;

		m_recording     = true;
		m_stamping      = true;
		m_opening       = true;
		m_badge_written = false;
		m_record.clear( );
		m_seen.clear( );

		// the record comes first: it lists the names the other messages are under.
		HeldStamps waited = std::exchange( m_held, { } );
		waited.forget( stream_t::libraries );

		if( !continued )
			add_history( waited );

		write_record( true );

		// what waited for this file next, before what is so now.
		m_held.append( std::move( waited ) );
		settle( );
		write_client( );

		// everything a run depends on, as it is now.
		if( !game( ).visit_demo_variables( member_callback< &DemoStamps::write_variable >, this ) )
			m_held.lose( stream_t::changes, "the game's variables couldn't be listed", 0, now( ) );

		write_settings( );
		write_modpacks( true );
		write_content_mods( );
		write_content_hud( true );
		write_places( );
		write_ready_actions( );

		// what the game looks in, and the files in there once the worker has them: now, or on a later frame.
		follow_mounts( );
		write_mounts( );
		m_files_written = false;

		if( m_files.finished( ) )
			write_files( );

		start_timing( );
		start_scripts( );
		start_gameplay( );
		start_input( );

		// a file that opens during a load is told once its level is known.
		if( m_in_level )
			run_so_far( );

		m_opening = false;

		// from here on each change of a variable.
		if( !continued )
			game( ).set_demo_variable_listener( member_callback< &DemoStamps::write_variable >, this );

		// then the mods' own.
		if( m_start_listener )
			m_start_listener( m_start_context );
	}

	// when, which client, and its state.
	void DemoStamps::write_client( ) {
		write( stamp::timestamp( m_unix_milliseconds( ) / 1000 ), stream_t::changes );
		write( stamp::client( binaries_checksum( ), signature::release_build( ) ? "release" : "development",
		                      version( ) ),
		       stream_t::changes );
		write_state( true );

		const char* const test_mode = get< run_mode::RunMode >( ).test_mode( ) ? "on" : "off";
		write( stamp::text_message( stamp::message_test_mode, test_mode ), stream_t::changes );
		write_reports( true );
	}

	// the file's last messages. one without the end says by that that some may be missing.
	void DemoStamps::file_closing( bool level_over ) {
		// a stop during the load: the end it has stays.
		if( !m_stamping || !game( ).demo_takes_data( ) )
			return;

		m_ended = false;
		write_reports( false );

		// the worker may still be at the game's files: the demo says how far it is.
		if( !m_files_written ) {
			if( !m_files.finished( ) )
				m_held.lose( stream_t::files, "not read yet", 0, now( ) );

			write_files( );
		}

		m_scripts.flush( );
		write_scripts( );
		close_run( );
		finish_timing( );
		write_buttons( );

		// what comes now is for the next file.
		const stamp::MessageWriter end = stamp::file_end( level_over );
		m_ended                        = settle( ) && game( ).write_demo_data( end.data( ), end.size( ) );
	}

	void DemoStamps::file_rewound( ) {
		if( !works( ) )
			return;

		m_ended = false;
		start_gameplay( );
		start_input( );
		m_held.lose( stream_t::changes, "a savestate load went back in the demo", 0, now( ) );
		write_state( true );
		write_reports( true );
		start_timing( );

		// what it said of the run may be gone too.
		m_id_written = false;

		if( m_in_level )
			run_so_far( );
	}

	void DemoStamps::file_closed( const char* path, bool continues ) {
		if( !works( ) )
			return;

		m_stamping   = false;
		m_id_written = false;

		if( !m_ended )
			m_incomplete = true;

		// a library loaded late is in the summary all the same.
		scan( );
		seal( path );
		m_record.clear( );
		m_seen.clear( );

		// was that the recording's last file?
		if( !continues )
			recording_ended( );
	}

	// a savestate load went back to before the recording: nothing of it is sealed.
	void DemoStamps::recording_undone( ) {
		m_stamping = false;
		m_record.clear( );
		m_seen.clear( );
		recording_ended( );
	}

	void DemoStamps::recording_ended( ) {
		game( ).set_demo_variable_listener( nullptr, nullptr );

		// what waited for its next file, or for this one's first tick, is stale. what waits for a first one stays.
		if( watching( ) )
			m_held = { };

		m_inputs.clear( );
		m_file_waits = false;
		m_recording  = false;
	}

	// the signature is appended on the worker the demos move files on, before any move.
	void DemoStamps::seal( std::string path ) {
		JobQueue::job_t job = [ this, path = std::move( path ), summary = m_seen, crc = binaries_checksum( ) ] {
			if( !stamp::seal_file( path, summary, crc ) )
				m_incomplete = true;
		};

		if( !get< Demos >( ).files( ).post( job ) )
			m_hashing.post( std::move( job ) );
	}

	void DemoStamps::tell_incomplete( ) {
		// a loading screen would hide it.
		const bool seen = m_in_level || !m_recording;

		if( !seen || !m_incomplete )
			return;

		m_incomplete = false;

		// only a run's demos have to prove anything.
		if( !std::exchange( m_told_incomplete, true ) && client( ).mode( ) == run_mode_t::run )
			ui( ).toast( "This recording is missing some verification data. Demos says which demo.", toast_t::warning );
	}

	// -- the game's events --

	void DemoStamps::on_map_loaded( const map_loaded_event_t& event ) {
		copy_text( m_map, event.m_map );
		prefetch( );
		mounts_changed( );
	}

	void DemoStamps::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		m_tick                    = state.m_tick;

		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;

		tell_incomplete( );

		// what is done in the menu belongs to no level, up to the frame that a level begins to load after.
		if( !state.m_map[ 0 ] && !state.m_loading )
			restart_history( "the game left the menu" );

		start_file( );

		// what the demo didn't take the last time.
		if( takes_data( ) )
			settle( );

		time_frame( event );

		if( !m_stamping )
			return;

		follow_run( );

		// the workers may have the game files and a script only now.
		if( takes_data( ) ) {
			if( !m_files_written && m_files.finished( ) )
				write_files( );

			write_scripts( );
		}

		follow_gameplay( );
		write_state( false );

		if( m_tick != m_reported_tick )
			write_reports( false );
	}

	void DemoStamps::on_level_start( const level_start_event_t& ) {
		m_in_level = true;
		m_scripts.level_started( );

		if( takes_data( ) )
			run_so_far( );
	}

	void DemoStamps::on_restart( const restart_event_t& ) {
		attempt_left( );
	}

	void DemoStamps::on_level_end( const level_end_event_t& ) {
		m_in_level = false;
		attempt_left( );

		// a run's messages between two files wait for the next one.
		if( !m_recording ) {
			m_held = { };
			m_inputs.clear( );
		}

		restart_history( "the level before it ended" );
	}

	// a restart or the level's end is a reset of a chamber's attempt, at the game's tick: the demos feature stops the
	// recording there, before the timer says so. a fullgame run goes on until its own timer ends it.
	void DemoStamps::attempt_left( ) {
		speedrun( timer_kind_t::challenge_mode, false, m_tick - m_challenge.m_start_tick );
	}

	// the game quits: the engine stopped a recording still running just before, and its signature is appended
	// now, before the process can end. the worker's hashing stops short; signatures don't.
	void DemoStamps::on_client_shutdown( const client_shutdown_event_t& ) {
		m_stop = true;
		get< Demos >( ).files( ).flush( );
		m_hashing.flush( );
	}
}
