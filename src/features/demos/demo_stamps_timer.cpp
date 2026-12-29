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

		timer_message( stamp::text_message( stamp::message_timer, text ) );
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
}
