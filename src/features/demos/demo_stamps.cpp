#include "demo_stamps.h"

#include "callback.h"
#include "engine_demo_recorder.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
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

	// -- what a message says --

	namespace {
		const char* feature_state( const stamp_feature_t& feature ) noexcept {
			if( !feature.m_available )
				return "unavailable";

			return feature.m_active ? "active" : "off";
		}

		bool same_feature( const stamp_feature_t& now, const stamp_feature_t& before ) noexcept {
			if( now.m_value != before.m_value || now.m_available != before.m_available )
				return false;

			return now.m_active == before.m_active && now.m_run_allowed == before.m_run_allowed;
		}
	}

	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept {
		const char*        state  = feature_state( feature );
		const run_status_t status = feature.m_run_allowed ? run_status_t::allowed : feature_info( which ).m_run_status;

		std::snprintf( out, size, "%d %s %s", feature.m_value, state, run_status_name( status ) );
	}

	std::string badge_reasons( std::uint32_t reasons ) {
		constexpr auto count = static_cast< std::uint32_t >( run_mode::reason_t::count );
		std::string    text;

		for( std::uint32_t reason = 0; reason < count; ++reason ) {
			if( ( reasons >> reason & 1u ) == 0 )
				continue;

			if( !text.empty( ) )
				text += "; ";

			text += run_mode::reason_text( static_cast< run_mode::reason_t >( reason ) );
		}

		return text.empty( ) ? "none" : text;
	}

	// -- starting and stopping --

	DemoStamps::DemoStamps( ) : SelfAdding{ "demo_stamps", stage_t::demos } {
		needs< EngineDemoRecorder >( );
	}

	DemoStamps::~DemoStamps( ) {
		remove( );
	}

	bool DemoStamps::install( const stamps_sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_sink || !sources.m_state )
			return false;

		m_sources = sources;

		if( !m_sources.m_unix_milliseconds )
			m_sources.m_unix_milliseconds = &system_milliseconds;

		if( !listen( ) ) {
			m_sources.m_events->remove_listeners( this );
			m_sources = { };
			return false;
		}

		// hear when a demo file starts taking data, and when the engine closed it.
		StampSink::file_listener_t listener{ };
		listener.m_context = this;
		listener.m_ready   = member_callback< &DemoStamps::file_ready >;
		listener.m_closing = member_callback< &DemoStamps::file_closing >;
		listener.m_rewound = member_callback< &DemoStamps::file_rewound >;
		listener.m_closed  = member_callback< &DemoStamps::file_closed >;
		listener.m_undone  = member_callback< &DemoStamps::recording_undone >;
		m_sources.m_sink->set_file_listener( listener );

		// hash the client's files and the game's ahead of the first demo.
		m_stop      = false;
		m_installed = true;
		restart_history( "the client came in" );
		m_scripts.start( );
		m_files.ask( );
		m_hashing.start( );
		m_hashing.post( [ this ] { hash_files( ); } );

		return true;
	}

	// false when one of the listeners has no room.
	bool DemoStamps::listen( ) {
		Events& events = *m_sources.m_events;

		// the game.
		if( !events.add_listener< frame_event_t >( member_callback< &DemoStamps::on_frame >, this ) ||
		    !events.add_listener< map_loaded_event_t >( member_callback< &DemoStamps::on_map_loaded >, this ) )
			return false;

		// the timers.
		if( !events.add_listener< timer_start_event_t >( member_callback< &DemoStamps::on_timer_start >, this ) ||
		    !events.add_listener< timer_split_event_t >( member_callback< &DemoStamps::on_timer_split >, this ) ||
		    !events.add_listener< timer_reset_event_t >( member_callback< &DemoStamps::on_timer_reset >, this ) )
			return false;

		if( !events.add_listener< timer_finish_event_t >( member_callback< &DemoStamps::on_timer_finish >, this ) ||
		    !events.add_listener< cm_timer_stop_event_t >( member_callback< &DemoStamps::on_cm_timer_stop >, this ) )
			return false;

		// what ends a run without a finish.
		if( !events.add_listener< restart_event_t >( member_callback< &DemoStamps::on_restart >, this ) ||
		    !events.add_listener< client_shutdown_event_t >( member_callback< &DemoStamps::on_client_shutdown >,
		                                                     this ) ||
		    !events.add_listener< level_start_event_t >( member_callback< &DemoStamps::on_level_start >, this ) ||
		    !events.add_listener< level_end_event_t >( member_callback< &DemoStamps::on_level_end >, this ) )
			return false;

		// the client's own settings.
		Config* config = m_sources.m_settings.m_config;

		return !config || config->add_listener( member_callback< &DemoStamps::on_setting >, this );
	}

	void DemoStamps::remove( ) {
		// nothing calls us any more.
		leave_game( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_settings.m_config )
			m_sources.m_settings.m_config->remove_listener( member_callback< &DemoStamps::on_setting >, this );

		if( m_sources.m_sink ) {
			m_sources.m_sink->set_variable_listener( nullptr, nullptr );
			m_sources.m_sink->set_file_listener( { } );
		}

		// the worker ends before what it reads goes.
		m_stop = true;
		m_hashing.stop( );
		m_scripts.stop( );

		// back to the state from before install.
		m_sources        = { };
		m_installed      = false;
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
		return m_recording && m_stamping && !m_ended && m_sources.m_sink->ready( );
	}

	stamp::moment_t DemoStamps::now( ) const {
		stamp::moment_t moment{ m_sources.m_unix_milliseconds( ), m_tick, {} };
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

		if( takes_data( ) && settle( ) && m_sources.m_sink->write( message.data( ), message.size( ) ) )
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

		if( !m_held.deliver( *m_sources.m_sink ) )
			return false;

		m_id_written = m_id_written || with_id;

		if( lost )
			m_incomplete = true;

		return true;
	}

	// -- a demo file --

	void DemoStamps::file_ready( ) {
		m_file_waits = true;
		m_ended      = false;

		start_file( );
	}

	// what a file starts with, once it takes data: at once, or at a later frame's tick.
	void DemoStamps::start_file( ) {
		if( !m_file_waits || !m_sources.m_sink->ready( ) )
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
		StampSink& sink = *m_sources.m_sink;
		if( !sink.visit_variables( member_callback< &DemoStamps::write_variable >, this ) )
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
			sink.set_variable_listener( member_callback< &DemoStamps::write_variable >, this );

		// then the mods' own.
		if( m_start_listener )
			m_start_listener( m_start_context );
	}

	// when, which client, and its state.
	void DemoStamps::write_client( ) {
		write( stamp::timestamp( m_sources.m_unix_milliseconds( ) / 1000 ), stream_t::changes );
		write( stamp::client( binaries_checksum( ), signature::release_build( ) ? "release" : "development",
		                      m_sources.m_version.c_str( ) ),
		       stream_t::changes );
		write_state( true );

		const bool test_mode = m_sources.m_test_mode && m_sources.m_test_mode( m_sources.m_context );
		write( stamp::text_message( stamp::message_test_mode, test_mode ? "on" : "off" ), stream_t::changes );
		write_reports( true );
	}

	// the file's last messages. one without the end says by that that some may be missing.
	void DemoStamps::file_closing( bool level_over ) {
		// a stop during the load: the end it has stays.
		if( !m_stamping || !m_sources.m_sink->ready( ) )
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
		m_ended                        = settle( ) && m_sources.m_sink->write( end.data( ), end.size( ) );
	}

	void DemoStamps::file_rewound( ) {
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
		m_sources.m_sink->set_variable_listener( nullptr, nullptr );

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

		if( !m_sources.m_files || !m_sources.m_files->post( job ) )
			m_hashing.post( std::move( job ) );
	}

	void DemoStamps::tell_incomplete( ) {
		// a loading screen would hide it.
		const bool seen = m_in_level || !m_recording;

		if( !seen || !m_incomplete )
			return;

		m_incomplete = false;

		if( m_sources.m_incomplete && !std::exchange( m_told_incomplete, true ) )
			m_sources.m_incomplete( m_sources.m_context );
	}

	// -- the client's state --

	// the mode, the run status, the badge and the feature rows: all of them, or the ones that changed since the
	// last time.
	void DemoStamps::write_state( bool all ) {
		stamp_state_t state{ };
		m_sources.m_state( m_sources.m_context, state );

		// a change is something the player or the client did.
		const stream_t stream = all ? stream_t::changes : stream_t::actions;

		// the mode and the run status.
		if( all || state.m_mode != m_state.m_mode )
			write( stamp::text_message( stamp::message_mode, run_mode_name( state.m_mode ) ), stream );

		if( all || state.m_run_status != m_state.m_run_status )
			write( stamp::text_message( stamp::message_run_status, run_status_name( state.m_run_status ) ), stream );

		// the badge, with its reasons.
		const bool badge_changed = state.m_badge.m_level != m_badge_level || state.m_badge.m_reasons != m_badge_reasons;

		if( all || !m_badge_written || badge_changed )
			write_badge( state.m_badge );

		// a row per feature.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const stamp_feature_t& now = state.m_features[ index ];

			if( !all && same_feature( now, m_state.m_features[ index ] ) )
				continue;

			char value[ 64 ]{ };
			feature_text( value, sizeof( value ), static_cast< feature_t >( index ), now );
			write( stamp::pair_message( stamp::message_feature, feature_rows( )[ index ].m_name, value ), stream );
		}

		m_state = state;
	}

	void DemoStamps::state_changed( ) {
		if( !m_installed )
			return;

		write_state( false );
		write_reports( false );
	}

	// what each piece of the client is really doing: all of it, or what changed since the last time.
	void DemoStamps::write_reports( bool all ) {
		if( !m_sources.m_report || !m_stamping || m_ended )
			return;

		if( all )
			m_report.forget( );

		m_reported_tick = m_tick;
		m_report.start( member_callback< &DemoStamps::write_report >, this );
		m_sources.m_report( m_sources.m_context, m_report );
		m_report.finish( );

		if( const std::uint32_t cut = m_report.cut_states( ) )
			m_held.lose( stream_t::states, "no room for all values", cut, now( ) );
	}

	void DemoStamps::write_report( const char* name, const char* text ) {
		put( stamp::pair_message( stamp::message_state, name, text ), stream_t::states );
	}

	void DemoStamps::write_badge( const run_mode::badge_t& badge ) {
		m_badge_written = true;
		m_badge_level   = badge.m_level;
		m_badge_reasons = badge.m_reasons;

		const std::string reasons = badge_reasons( m_badge_reasons );
		write( stamp::pair_message( stamp::message_badge, run_mode::level_class( m_badge_level ), reasons.c_str( ) ),
		       stream_t::changes );
	}

	void DemoStamps::write_variable( const char* name, const char* value ) {
		write( stamp::variable( name, value ), stream_t::changes );
	}

	// every recorded client setting, with the pictures they draw.
	void DemoStamps::write_settings( ) {
		std::vector< stamp::MessageWriter > messages;
		all_setting_messages( m_sources.m_settings, messages );

		for( const stamp::MessageWriter& message : messages )
			write( message, stream_t::changes );
	}

	void DemoStamps::on_setting( setting_id_t setting ) {
		if( !m_recording )
			return;

		std::vector< stamp::MessageWriter > messages;
		setting_message( m_sources.m_settings, setting, messages );

		for( const stamp::MessageWriter& message : messages )
			write( message, stream_t::changes );
	}

	void DemoStamps::write_pictures( const char* setting ) {
		if( !m_recording )
			return;

		std::vector< stamp::MessageWriter > messages;
		picture_messages( m_sources.m_settings, setting, messages );

		for( const stamp::MessageWriter& message : messages )
			write( message, stream_t::changes );
	}

	// the mounted modpacks, when they changed (or always).
	void DemoStamps::write_modpacks( bool always ) {
		std::vector< stamp::modpack_t > packs;

		if( m_sources.m_modpacks )
			m_sources.m_modpacks( m_sources.m_context, packs );

		if( !always && packs == m_modpacks )
			return;

		m_modpacks = std::move( packs );

		for( const stamp::MessageWriter& message : stamp::modpacks( m_modpacks ) )
			write( message, stream_t::changes );
	}

	void DemoStamps::modpacks_changed( ) {
		if( m_recording )
			write_modpacks( false );

		mounts_changed( );
	}

	// mods load only at start, so each file says it once.
	void DemoStamps::write_content_mods( ) {
		std::vector< stamp::content_mod_t > mods;

		if( m_sources.m_content_mods )
			m_sources.m_content_mods( m_sources.m_context, mods );

		for( const stamp::MessageWriter& message : stamp::content_mods( mods ) )
			write( message, stream_t::changes );
	}

	// what the content mods show on the HUD, when it changed (or always).
	void DemoStamps::write_content_hud( bool always ) {
		std::vector< stamp::content_element_t > elements;

		if( m_sources.m_content_hud )
			m_sources.m_content_hud( m_sources.m_context, elements );

		if( !always && elements == m_content_hud )
			return;

		m_content_hud = std::move( elements );

		for( const stamp::MessageWriter& message : stamp::content_hud( m_content_hud ) )
			write( message, stream_t::changes );
	}

	void DemoStamps::content_hud_changed( ) {
		if( m_recording )
			write_content_hud( false );
	}

	// the values by place holding as the file starts, set before it too.
	void DemoStamps::write_places( ) {
		std::vector< stamp::place_t > places;

		if( m_sources.m_places )
			m_sources.m_places( m_sources.m_context, places );

		for( stamp::place_t& place : places ) {
			place.m_trigger = "holding at the start";
			write( stamp::place( place ), stream_t::changes );
		}
	}

	void DemoStamps::write_ready_actions( ) {
		std::vector< stamp::MessageWriter > actions;

		if( m_sources.m_ready_actions )
			m_sources.m_ready_actions( m_sources.m_context, actions );

		for( const stamp::MessageWriter& action : actions )
			write( action, stream_t::changes );
	}

	void DemoStamps::place_changed( const stamp::place_t& change ) {
		write( stamp::place( change ), stream_t::actions );
	}

	void DemoStamps::input( bool pressed, const char* key, const char* actions ) {
		// the commands themselves are in the level's history.
		put( stamp::input( pressed, key, actions ), stream_t::input );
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

		if( m_sources.m_files )
			m_sources.m_files->flush( );

		m_hashing.flush( );
	}
}
