#include "demo_stamps.h"

#include "callback.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>

// writes the client's data into every demo the game records: what the client is and does at each file's start,
// each change after it, the timer's entries, and the signature once the file is closed.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		std::int64_t system_milliseconds( ) {
			const auto now = std::chrono::system_clock::now( ).time_since_epoch( );

			return std::chrono::duration_cast< std::chrono::milliseconds >( now ).count( );
		}

		const char* timer_name( timer_kind_t timer ) noexcept {
			return timer == timer_kind_t::fullgame ? "fullgame" : "cm";
		}

		const char* text_or_empty( const char* text ) noexcept {
			return text ? text : "";
		}

		// the oldest of a full list goes, so the newest has a place.
		template < typename item_t, std::size_t capacity >
		void drop_oldest( std::array< item_t, capacity >& items, std::size_t& count ) {
			std::move( items.begin( ) + 1, items.end( ), items.begin( ) );
			--count;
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
		listener.m_closed  = member_callback< &DemoStamps::file_closed >;
		listener.m_undone  = member_callback< &DemoStamps::recording_undone >;
		m_sources.m_sink->set_file_listener( listener );

		// hash the client's files and the game's ahead of the first demo.
		m_stop      = false;
		m_installed = true;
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

		// back to the state from before install.
		m_sources        = { };
		m_installed      = false;
		m_recording      = false;
		m_stamping       = false;
		m_pending_count  = 0;
		m_queued_count   = 0;
		m_has_run_save   = false;
		m_dropped        = 0;
		m_start_listener = nullptr;
		m_start_context  = nullptr;

		m_bindings.clear( );
		m_record.clear( );
		m_seen.clear( );
		m_missing.clear( );
		m_modpacks.clear( );
		m_content_hud.clear( );
		m_files.clear( );
		m_files_ready = false;

		const std::lock_guard lock{ m_hash_mutex };
		m_hashes.clear( );
	}

	// -- writing one message --

	bool DemoStamps::takes_data( ) const {
		return m_recording && m_stamping && m_sources.m_sink->ready( );
	}

	void DemoStamps::write( const stamp::MessageWriter& message ) {
		if( !m_recording || !message.ok( ) )
			return;

		if( takes_data( ) )
			write_now( message );
		else
			hold( message );
	}

	void DemoStamps::write_now( const stamp::MessageWriter& message ) {
		m_sources.m_sink->write( message.data( ), message.size( ) );
	}

	// the demo doesn't take data between a level's sign-on and its full update, nor while a level change winds
	// the old file down (its tick below 0): the message waits for the next file's start.
	void DemoStamps::hold( const stamp::MessageWriter& message ) {
		// no room: the oldest goes, and the next file says so.
		if( m_queued_count == max_queued ) {
			drop_oldest( m_queued, m_queued_count );

			if( m_dropped++ == 0 )
				copy_text( m_dropped_from, m_file_map );
		}

		m_queued[ m_queued_count++ ] = message;
	}

	// -- a demo file --

	void DemoStamps::file_ready( ) {
		// a recording that goes through a level change has a file per level.
		const bool continued = m_recording;

		m_recording     = true;
		m_stamping      = true;
		m_badge_written = false;
		m_record.clear( );
		m_seen.clear( );

		// the record comes first: it lists the names the other messages are under.
		write_record( true );
		write_client( );

		// everything a run depends on, as it is now.
		StampSink& sink = *m_sources.m_sink;
		sink.visit_variables( member_callback< &DemoStamps::write_variable >, this );
		write_settings( );
		write_modpacks( true );
		write_content_mods( );
		write_content_hud( true );
		write_places( );

		// the game files once the worker has them: now, or on a later frame.
		m_files_written = false;

		if( m_files_ready.load( std::memory_order_acquire ) )
			write_files( );

		write_held( );

		// from here on each change of a variable.
		if( !continued )
			sink.set_variable_listener( member_callback< &DemoStamps::write_variable >, this );

		// then the mods' own.
		if( m_start_listener )
			m_start_listener( m_start_context );
	}

	// when, which client, and its state.
	void DemoStamps::write_client( ) {
		write( stamp::timestamp( m_sources.m_unix_milliseconds( ) / 1000 ) );
		write( stamp::client( binaries_checksum( ), signature::release_build( ) ? "release" : "development",
		                      m_sources.m_version.c_str( ) ) );
		write_state( true );

		const bool test_mode = m_sources.m_test_mode && m_sources.m_test_mode( m_sources.m_context );
		write( stamp::text_message( stamp::message_test_mode, test_mode ? "on" : "off" ) );
	}

	// what waited for this file.
	void DemoStamps::write_held( ) {
		// the timers' messages from before the recording, or from between two files.
		for( std::size_t index = 0; index < m_pending_count; ++index )
			write_now( m_pending[ index ] );

		m_id_written = m_id_waits;
		drop_pending( );

		// a file that opens during a load is told once its level is known.
		if( m_in_level )
			run_so_far( );

		// the messages from between two files.
		for( std::size_t index = 0; index < m_queued_count; ++index )
			write_now( m_queued[ index ] );

		m_queued_count = 0;
		copy_text( m_file_map, m_map );

		// and how many of them had no room.
		if( m_dropped > 0 ) {
			write( stamp::dropped( m_dropped, m_dropped_from, m_file_map ) );
			m_dropped = 0;
		}
	}

	void DemoStamps::file_closed( const char* path, bool continues ) {
		m_stamping   = false;
		m_id_written = false;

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

		// what waited for its next file is stale. what waits for a first one stays.
		if( m_recording )
			drop_pending( );

		m_recording    = false;
		m_paused       = false;
		m_queued_count = 0;
		m_dropped      = 0;
	}

	// the signature is appended on the worker the demos move files on, before any move.
	void DemoStamps::seal( std::string path ) {
		JobQueue::job_t job = [ path = std::move( path ), summary = m_seen, crc = binaries_checksum( ) ] {
			stamp::seal_file( path, summary, crc );
		};

		if( !m_sources.m_files || !m_sources.m_files->post( job ) )
			m_hashing.post( std::move( job ) );
	}

	// -- the client's state --

	// the mode, the run status, the badge and the feature rows: all of them, or the ones that changed since the
	// last time.
	void DemoStamps::write_state( bool all ) {
		stamp_state_t state{ };
		m_sources.m_state( m_sources.m_context, state );

		// the mode and the run status.
		if( all || state.m_mode != m_state.m_mode )
			write( stamp::text_message( stamp::message_mode, run_mode_name( state.m_mode ) ) );

		if( all || state.m_run_status != m_state.m_run_status )
			write( stamp::text_message( stamp::message_run_status, run_status_name( state.m_run_status ) ) );

		// the badge, with its reasons.
		const bool badge_changed = state.m_badge.m_level != m_badge_level || state.m_badge.m_reasons != m_badge_reasons;

		if( all || !m_badge_written || badge_changed )
			write_badge( state.m_badge );

		// a row per feature.
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const stamp_feature_t& now = state.m_features[ index ];

			if( !all && same_feature( now, m_state.m_features[ index ] ) )
				continue;

			char value[ 64 ]{ };
			feature_text( value, sizeof( value ), static_cast< feature_t >( index ), now );
			write( stamp::pair_message( stamp::message_feature, feature_table[ index ].m_name, value ) );
		}

		m_state = state;
	}

	void DemoStamps::write_badge( const run_mode::badge_t& badge ) {
		m_badge_written = true;
		m_badge_level   = badge.m_level;
		m_badge_reasons = badge.m_reasons;

		const std::string reasons = badge_reasons( m_badge_reasons );
		write( stamp::pair_message( stamp::message_badge, run_mode::level_class( m_badge_level ), reasons.c_str( ) ) );
	}

	void DemoStamps::write_files( ) {
		m_files_written = true;

		for( const file_sum_t& file : m_files )
			write( stamp::file_checksum( file.m_crc, file.m_path.c_str( ) ) );
	}

	void DemoStamps::write_variable( const char* name, const char* value ) {
		write( stamp::variable( name, value ) );
	}

	// every recorded client setting, with the pictures they draw.
	void DemoStamps::write_settings( ) {
		std::vector< stamp::MessageWriter > messages;
		all_setting_messages( m_sources.m_settings, messages );

		for( const stamp::MessageWriter& message : messages )
			write( message );
	}

	void DemoStamps::on_setting( setting_id_t setting ) {
		if( !m_recording )
			return;

		std::vector< stamp::MessageWriter > messages;
		setting_messages( m_sources.m_settings, setting, messages );

		for( const stamp::MessageWriter& message : messages )
			write( message );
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
			write( message );
	}

	void DemoStamps::modpacks_changed( ) {
		if( m_recording )
			write_modpacks( false );
	}

	// mods load only at start, so each file says it once.
	void DemoStamps::write_content_mods( ) {
		std::vector< stamp::content_mod_t > mods;

		if( m_sources.m_content_mods )
			m_sources.m_content_mods( m_sources.m_context, mods );

		for( const stamp::MessageWriter& message : stamp::content_mods( mods ) )
			write( message );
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
			write( message );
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
			write( stamp::place( place ) );
		}
	}

	void DemoStamps::place_changed( const stamp::place_t& change ) {
		if( m_recording )
			write( stamp::place( change ) );
	}

	void DemoStamps::input( bool pressed, const char* key, const char* actions ) {
		if( !m_recording || !m_stamping || !m_sources.m_sink->ready( ) )
			return;

		const stamp::MessageWriter message = stamp::input( pressed, key, actions );

		if( message.ok( ) )
			write_now( message );
	}

	// -- the game's events --

	void DemoStamps::on_map_loaded( const map_loaded_event_t& event ) {
		copy_text( m_map, text_or_empty( event.m_map ) );
		prefetch( );
	}

	void DemoStamps::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		m_tick                    = state.m_tick;

		if( !m_stamping )
			return;

		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;

		if( state.m_paused != m_paused )
			pause_changed( state.m_paused );

		// the worker may have the game files only now.
		if( !m_files_written && m_files_ready.load( std::memory_order_acquire ) )
			write_files( );

		write_state( false );
	}

	void DemoStamps::pause_changed( bool paused ) {
		m_paused = paused;

		// the ticks the timer added for the pause are by its own count: the records add up to its total.
		const std::int64_t now     = m_sources.m_unix_milliseconds( );
		std::int32_t       counted = 0;

		if( m_sources.m_timed_pause_ticks )
			counted = m_sources.m_timed_pause_ticks( m_sources.m_context );

		if( paused ) {
			m_paused_at      = now;
			m_paused_counted = counted;
			timer_entry( "pause", "" );
			return;
		}

		// how long was it?
		const double seconds = static_cast< double >( now - m_paused_at ) / 1000.0;
		const auto   ticks   = static_cast< std::uint32_t >( seconds / m_interval + 0.5 );

		char fields[ 32 ]{ };
		std::snprintf( fields, sizeof( fields ), "%u", static_cast< unsigned >( ticks ) );
		timer_entry( "resume", fields );

		// a run started during the pause counts from 0.
		const std::int32_t added = counted >= m_paused_counted ? counted - m_paused_counted : counted;
		write( stamp::pause( ticks, static_cast< std::uint32_t >( added ) ) );
	}

	void DemoStamps::on_level_start( const level_start_event_t& ) {
		m_in_level = true;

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
		if( !m_recording )
			drop_pending( );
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

	// -- the timer --

	// a timer entry.
	void DemoStamps::timer_entry( const char* event, const char* fields ) {
		char text[ 256 ]{ };
		stamp::timer_text( text, sizeof( text ), event, m_sources.m_unix_milliseconds( ), fields );

		timer_message( stamp::text_message( stamp::message_timer, text ) );
	}

	// now, or once a demo takes data. these wait apart from the other messages, whose number could push out a run's end.
	void DemoStamps::timer_message( const stamp::MessageWriter& message ) {
		if( !message.ok( ) )
			return;

		if( takes_data( ) ) {
			write_now( message );
			return;
		}

		if( m_pending_count == max_pending )
			drop_oldest( m_pending, m_pending_count );

		m_pending[ m_pending_count++ ] = message;
	}

	void DemoStamps::drop_pending( ) {
		m_pending_count = 0;
		m_id_waits      = false;
	}

	void DemoStamps::on_timer_start( const timer_start_event_t& event ) {
		// a new run: what an earlier one left waiting is stale.
		if( !m_recording )
			drop_pending( );

		run_t& run          = event.m_timer == timer_kind_t::fullgame ? m_fullgame : m_challenge;
		run.m_running       = true;
		run.m_segment_count = 0;
		run.m_split_ticks   = 0;
		run.m_start_tick    = event.m_tick;

		if( event.m_timer == timer_kind_t::fullgame )
			run_id_start( event.m_category );

		char fields[ 200 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d %s %s", timer_name( event.m_timer ),
		               static_cast< int >( event.m_tick ), text_or_empty( event.m_category ),
		               text_or_empty( event.m_map ) );
		timer_entry( "start", fields );

		if( event.m_timer == timer_kind_t::fullgame )
			run_save_start( );
	}

	// a new run's id goes before its start.
	void DemoStamps::run_id_start( const char* category ) {
		stamp_run_t run{ };

		if( m_sources.m_run )
			m_sources.m_run( m_sources.m_context, run );

		m_run_id     = stamp::run_id( run.m_id, text_or_empty( category ) );
		m_id_written = false;
		m_id_waits   = false;
		say_run_id( );
	}

	// once in each file.
	void DemoStamps::say_run_id( ) {
		if( m_id_written || m_id_waits )
			return;

		m_id_written = takes_data( );
		m_id_waits   = !m_id_written;

		if( m_sources.m_run )
			timer_message( m_run_id );
	}

	// a further file of the run going: its id, the save it started from and its splits so far. not in a level that isn't
	// the run's.
	void DemoStamps::run_so_far( ) {
		if( !m_fullgame.m_running || m_id_written )
			return;

		stamp_run_t run{ };

		if( m_sources.m_run )
			m_sources.m_run( m_sources.m_context, run );

		if( run.m_waits )
			return;

		say_run_id( );

		if( m_has_run_save )
			write( m_run_save );

		write( splits_so_far( ) );
	}

	// every split that fits one message. the first ones are one segment when they don't all fit.
	stamp::MessageWriter DemoStamps::splits_so_far( ) const {
		std::array< stamp::segment_t, max_segments > segments{ };
		std::int32_t                                 left_out = 0;

		for( std::size_t index = 0; index < m_fullgame.m_segment_count; ++index )
			segments[ index ] = { m_fullgame.m_segments[ index ].m_name, m_fullgame.m_segments[ index ].m_ticks };

		for( std::size_t first = 0; first < m_fullgame.m_segment_count; ++first ) {
			char name[ 32 ]{ };

			// this one stands for itself and the ones before it.
			left_out += segments[ first ].m_ticks;

			if( first > 0 ) {
				std::snprintf( name, sizeof( name ), "the first %u splits", static_cast< unsigned >( first + 1 ) );
				segments[ first ] = { name, left_out };
			}

			const stamp::MessageWriter message = stamp::speedrun( false, &segments[ first ],
			                                                      m_fullgame.m_segment_count - first );

			if( message.ok( ) )
				return message;
		}

		return stamp::speedrun( false, segments.data( ), 0 );
	}

	// a save start: which, its ticks and the save's hash, here and in every later file of the run.
	void DemoStamps::run_save_start( ) {
		stamp_run_save_t save{ };
		m_has_run_save = m_sources.m_run_save && m_sources.m_run_save( m_sources.m_context, save );

		if( !m_has_run_save )
			return;

		blake3_digest_t digest{ };
		hash( save.m_path, digest );

		const std::string file = fs::u8path( save.m_path ).filename( ).u8string( );

		m_run_save = stamp::run_save( save.m_start, save.m_ticks, file.c_str( ), digest );

		timer_message( m_run_save );
	}

	void DemoStamps::on_timer_split( const timer_split_event_t& event ) {
		const char* name = text_or_empty( event.m_name );
		run_t&      run  = event.m_timer == timer_kind_t::fullgame ? m_fullgame : m_challenge;

		// keep it for the run's result.
		if( run.m_running && run.m_segment_count < max_segments ) {
			segment_t& segment = run.m_segments[ run.m_segment_count++ ];
			copy_text( segment.m_name, name );
			segment.m_ticks   = event.m_segment;
			run.m_split_ticks = event.m_ticks;
		}

		char fields[ 160 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d %d %d %s", timer_name( event.m_timer ),
		               static_cast< int >( event.m_index ), static_cast< int >( event.m_ticks ),
		               static_cast< int >( event.m_segment ), name );
		timer_entry( "split", fields );
	}

	void DemoStamps::on_timer_reset( const timer_reset_event_t& event ) {
		speedrun( event.m_timer, false, event.m_ticks );
	}

	void DemoStamps::on_timer_finish( const timer_finish_event_t& event ) {
		speedrun( event.m_timer, true, event.m_ticks );
	}

	// a challenge mode run ends at the game's own stop, which the demos feature also stops its recording at: the
	// result goes in first.
	void DemoStamps::on_cm_timer_stop( const cm_timer_stop_event_t& event ) {
		if( event.m_finished )
			speedrun( timer_kind_t::challenge_mode, true, event.m_ticks );
	}

	// the run's end as a timer entry, and a finished one's result.
	void DemoStamps::speedrun( timer_kind_t timer, bool finished, std::int32_t ticks ) {
		const bool fullgame = timer == timer_kind_t::fullgame;
		run_t&     run      = fullgame ? m_fullgame : m_challenge;

		if( !run.m_running )
			return;

		run.m_running = false;

		// the file with the end is one of the run's, whichever level it is of.
		if( fullgame )
			say_run_id( );

		char fields[ 64 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d", timer_name( timer ), static_cast< int >( ticks ) );
		timer_entry( finished ? "finish" : "reset", fields );

		// the fullgame timer splits as it finishes: its last split is the end.
		const bool whole = fullgame && run.m_segment_count > 0 && run.m_split_ticks == ticks;

		if( finished )
			write_result( run, whole, ticks );
	}

	// a finished run's splits. whole: they reach its end, so nothing comes after the last one.
	void DemoStamps::write_result( const run_t& run, bool whole, std::int32_t ticks ) {
		std::array< stamp::segment_t, max_segments + 1 > segments{ };
		std::size_t                                      count = 0;

		for( ; count < run.m_segment_count; ++count )
			segments[ count ] = { run.m_segments[ count ].m_name, run.m_segments[ count ].m_ticks };

		// the last segment runs from the last split to the end.
		if( !whole )
			segments[ count++ ] = { "finish", ticks - run.m_split_ticks };

		stamp::MessageWriter result = stamp::speedrun( true, segments.data( ), count );

		// more than one message holds: the run's time alone.
		if( !result.ok( ) ) {
			segments[ 0 ] = { "finish", ticks };
			result        = stamp::speedrun( true, segments.data( ), 1 );
		}

		timer_message( result );
	}

	// -- the native mods' data (PluginDataHost) --

	bool DemoStamps::register_name( const char* library, const char* name, std::uint8_t version ) {
		if( !library || !stamp::valid_name( name ) )
			return false;

		// SAR's is reserved, the client's is its own, and a library has one name only.
		const std::string folded = fold_path( library );
		const std::string lower  = fold_path( name );

		if( lower == "sar" || lower == fold_path( stamp::client_name ) || m_bindings.count( folded ) )
			return false;

		// a name is one library's, in any case.
		for( const auto& [ other, binding ] : m_bindings ) {
			if( fold_path( binding.m_name ) == lower )
				return false;
		}

		m_bindings[ folded ] = { name, version };

		// the record in effect lists the name before the mod's first message.
		if( m_stamping )
			write_record( false );

		return true;
	}

	bool DemoStamps::write( const char* library, const void* data, std::size_t size ) {
		// does the library have a name?
		const auto binding = library ? m_bindings.find( fold_path( library ) ) : m_bindings.end( );

		if( binding == m_bindings.end( ) || !m_recording )
			return false;

		if( size && !data )
			return false;

		// its data goes in under that name.
		const auto& [ name, version ] = binding->second;
		stamp::MessageWriter message  = stamp::plugin_data( name.c_str( ), version );
		message.bytes( data, size );

		if( !message.ok( ) )
			return false;

		write( message );

		return true;
	}

	void DemoStamps::libraries_changed( ) {
		if( m_stamping )
			write_record( false );
	}

	void DemoStamps::set_start_listener( start_fn_t listener, void* context ) {
		m_start_listener = listener;
		m_start_context  = context;
	}
}
