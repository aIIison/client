#include "demo_stamps.h"

#include "text.h"

#include <cstdio>
#include <filesystem>

// the runs in a demo: each timer entry, a fullgame run's id and save in every file of it, and a finished run's result.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		const char* timer_name( timer_kind_t timer ) noexcept {
			return timer == timer_kind_t::fullgame ? "fullgame" : "cm";
		}

		const char* text_or_empty( const char* text ) noexcept {
			return text ? text : "";
		}
	}

	void DemoStamps::timer_entry( const char* event, const char* fields ) {
		char text[ 256 ]{ };
		stamp::timer_text( text, sizeof( text ), event, m_sources.m_unix_milliseconds( ), fields );

		write( stamp::text_message( stamp::message_timer, text ), stream_t::timer );
	}

	void DemoStamps::on_timer_start( const timer_start_event_t& event ) {
		// a new run: what an earlier one left waiting is stale.
		if( !m_recording )
			m_held = { };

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
		say_run_id( );
	}

	// once in each file.
	void DemoStamps::say_run_id( ) {
		if( m_sources.m_run && !m_id_written && !m_held.holds( m_run_id ) )
			m_id_written = write( m_run_id, stream_t::run );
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
			write( m_run_save, stream_t::run );

		write_splits( m_fullgame, false );
	}

	// a run's splits, and what is after the last one when the run doesn't end on it.
	void DemoStamps::write_splits( const run_t& run, bool finished, std::int32_t rest ) {
		std::array< stamp::segment_t, max_segments + 1 > segments{ };
		std::size_t                                      count = 0;

		for( ; count < run.m_segment_count; ++count )
			segments[ count ] = { run.m_segments[ count ].m_name, run.m_segments[ count ].m_ticks };

		if( rest > 0 )
			segments[ count++ ] = { "finish", rest };

		for( const stamp::MessageWriter& message : stamp::speedrun( finished, segments.data( ), count ) )
			write( message, stream_t::timer );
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

		write( m_run_save, stream_t::run );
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
		partner_finished( event );
		speedrun( event.m_timer, true, event.m_ticks );
	}

	// a challenge mode run ends at the game's own stop, which the demos feature also stops its recording at: the
	// result goes in first.
	void DemoStamps::on_cm_timer_stop( const cm_timer_stop_event_t& event ) {
		if( event.m_finished )
			speedrun( timer_kind_t::challenge_mode, true, event.m_ticks );

		m_finish_told = false;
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
			write_splits( run, true, whole ? 0 : ticks - run.m_split_ticks );
	}
}
