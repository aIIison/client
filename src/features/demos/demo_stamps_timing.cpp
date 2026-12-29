#include "demo_stamps.h"

#include <cstdio>

// the timing in a demo: how fast the game ran, the frames the engine clamped, what they were counted under, and what each
// clock made of a pause.
namespace p2sr::demos {
	namespace {
		// the clamped frames go in together, this often at most.
		constexpr double clamped_seconds{ 1.0 };

		// a level is played, also while it is paused.
		bool plays_level( const game_state_t& state ) noexcept {
			return state.m_map[ 0 ] && !state.m_loading && !state.m_demo_playback;
		}
	}

	// -- a file --

	// also after a savestate load took the file back: what was measured since is gone from it.
	void DemoStamps::start_timing( ) {
		m_speed.start( m_first_frame.m_tick );
		m_clamped_count       = 0;
		m_setup_written       = false;
		m_first_frame_written = !m_playing;

		// a pause that is on already.
		if( m_pause.going( ) ) {
			m_pause.split( );
			timer_entry( "pause", "" );
		}
	}

	void DemoStamps::finish_timing( ) {
		write_clamped( );
		interrupt_speed( );

		// the rest of the pause is another file's.
		if( m_pause.going( ) ) {
			write_pause( true );
			m_pause.split( );
		}

		write( stamp::measured_speed( m_speed, m_interval, m_server_ticks ), stream_t::timing );
	}

	// -- a frame --

	// a pause and a level's first frame are followed without a recording too: one that starts later asks for them.
	void DemoStamps::time_frame( const frame_event_t& event ) {
		const game_state_t& state   = *event.m_state;
		const bool          playing = plays_level( state );
		const bool          came_in = playing && !m_playing;

		stamp_frame_t frame{ };

		if( m_sources.m_frame )
			m_sources.m_frame( m_sources.m_context, frame );

		if( came_in ) {
			keep_first_frame( event, frame );
			m_speed.level_started( state.m_tick );
		}

		m_playing      = playing;
		m_server_ticks = state.m_server_visible;

		// the ones of a pause are told apart from the ones of play.
		const bool paused = playing && state.m_paused;

		if( paused != m_clamped_paused || !playing )
			write_clamped( );

		m_clamped_paused = paused;
		follow_pause( event, frame, came_in );

		if( m_stamping && playing )
			write_frame( event, frame );
		else
			interrupt_speed( );

		m_setup = frame.m_setup;
	}

	// it was counted under what held at the end of the load.
	void DemoStamps::keep_first_frame( const frame_event_t& event, const stamp_frame_t& frame ) {
		m_first_frame_written = false;

		m_first_frame.m_tick    = event.m_state->m_tick;
		m_first_frame.m_real    = event.m_frame_time;
		m_first_frame.m_known   = frame.m_times_known;
		m_first_frame.m_passed  = frame.m_passed;
		m_first_frame.m_counted = frame.m_counted;
		m_first_frame.m_setup   = m_setup;
	}

	void DemoStamps::write_frame( const frame_event_t& event, const stamp_frame_t& frame ) {
		// how the level came in.
		if( !m_first_frame_written ) {
			m_first_frame_written = true;
			write( stamp::first_frame( m_first_frame ), stream_t::timing );
		}

		add_clamped( event, frame );
		measure_speed( event );

		// what frames are counted under.
		if( !m_sources.m_frame || ( m_setup_written && frame.m_setup == m_setup ) )
			return;

		m_setup_written = true;
		write( stamp::frame_setup( frame.m_setup ), stream_t::timing );
	}

	void DemoStamps::add_clamped( const frame_event_t& event, const stamp_frame_t& frame ) {
		if( m_clamped_count > 0 )
			m_clamped_time += event.m_frame_time;

		// did the engine's limits change it?
		if( frame.m_times_known && frame.m_passed != frame.m_counted )
			m_clamped[ m_clamped_count++ ] = { event.m_state->m_tick, frame.m_passed, frame.m_counted };

		if( m_clamped_count == m_clamped.size( ) || m_clamped_time >= clamped_seconds )
			write_clamped( );
	}

	void DemoStamps::write_clamped( ) {
		if( m_clamped_count > 0 )
			write( stamp::clamped_frames( m_clamped_paused, m_clamped.data( ), m_clamped_count ), stream_t::timing );

		m_clamped_count = 0;
		m_clamped_time  = 0.0;
	}

	// -- the game's speed --

	void DemoStamps::measure_speed( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;

		// the game stands still, or how long a tick is isn't known.
		if( state.m_paused || !( state.m_interval_per_tick > 0.0f ) ) {
			interrupt_speed( );
			return;
		}

		speed_departure_t departure{ };

		if( m_speed.play( state.m_tick, event.m_frame_time, m_interval, departure ) )
			write( stamp::speed_departure( departure, m_interval ), stream_t::timing );
	}

	void DemoStamps::interrupt_speed( ) {
		speed_departure_t departure{ };

		if( m_speed.interrupt( departure ) )
			write( stamp::speed_departure( departure, m_interval ), stream_t::timing );
	}

	// -- a pause --

	void DemoStamps::follow_pause( const frame_event_t& event, const stamp_frame_t& frame, bool came_in ) {
		const game_state_t& state  = *event.m_state;
		const bool          paused = m_playing && state.m_paused;

		// the time since the last frame is the pause's, unless a load began in it.
		m_pause.frame( m_playing ? event.m_frame_time : 0.0, frame.m_pause_counts );

		if( paused && !m_pause.going( ) ) {
			m_pause.begin( state.m_tick, came_in );

			if( m_stamping )
				timer_entry( "pause", "" );
		}

		if( paused ) {
			describe_pause( state, frame );
			return;
		}

		if( m_pause.going( ) && m_stamping )
			write_pause( false );

		m_pause.end( );
	}

	// a run can start while the game is paused, and what paused it can show a frame later.
	void DemoStamps::describe_pause( const game_state_t& state, const stamp_frame_t& frame ) {
		pause_part_t& part = m_pause.part( );

		// the clocks.
		part.m_policy    = part.m_policy || frame.m_pauses_count;
		part.m_fullgame  = part.m_fullgame || m_fullgame.m_running;
		part.m_challenge = part.m_challenge || m_challenge.m_running;

		// where it came from.
		part.m_cause  = part.m_cause ? part.m_cause : frame.m_pause_cause;
		part.m_role   = state.m_coop_role;
		part.m_server = state.m_server_visible;
	}

	// goes_on: the file ends in it.
	void DemoStamps::write_pause( bool goes_on ) {
		const pause_part_t& part     = m_pause.part( );
		const auto          ticks    = static_cast< std::uint32_t >( part.m_seconds / m_interval + 0.5 );
		const auto          credited = static_cast< std::uint32_t >( part.m_credited );

		if( !goes_on ) {
			char fields[ 32 ]{ };
			std::snprintf( fields, sizeof( fields ), "%u", static_cast< unsigned >( ticks ) );
			timer_entry( "resume", fields );
		}

		write( stamp::pause( ticks, credited ), stream_t::timer );
		write( stamp::pause_part( part, goes_on ), stream_t::timing );
	}
}
