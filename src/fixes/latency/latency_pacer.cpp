#include "latency_pacer.h"

#include <algorithm>
#include <cmath>

namespace p2sr {

	// -- the display --

	void DisplayClock::set_rate( std::int32_t rate ) noexcept {
		if( rate == m_rate )
			return;

		*this    = DisplayClock{ };
		m_rate   = rate;
		m_period = rate > 0 ? 1.0 / rate : 0.0;
	}

	void DisplayClock::shown( double reported ) noexcept {
		if( !( m_period > 0.0 ) )
			return;

		// counted from the refresh, as two late reports say little about the time between them.
		const double passed    = ( reported - m_refresh ) / m_period;
		const double refreshes = std::max( 1.0, std::floor( passed + early_room ) );

		m_skipped = refreshes == 2.0;
		m_refresh += m_period * refreshes;

		// one far from any refresh is the first one, or came at its own pace.
		const double error = reported - m_refresh;
		if( std::abs( error ) > m_period * lost )
			m_refresh = reported;
		else
			m_refresh += error * ( error < 0.0 ? follow_early : follow_late );

		measure( reported, refreshes );
	}

	void DisplayClock::measure( double reported, double refreshes ) noexcept {
		const double length = reported - m_measured_from;
		m_measured += refreshes;

		if( length < m_look )
			return;

		const double period = length / m_measured;
		if( m_look > 0.0 && std::abs( period * m_rate - 1.0 ) < most_off ) {
			m_period = period;
			m_look   = length * 2.0;

			return;
		}

		// the first report, or no steady ones: from here on.
		m_period        = 1.0 / m_rate;
		m_measured_from = reported;
		m_measured      = 0.0;
		m_look          = first_look;
	}

	// -- a queue --

	void FrameQueue::arrived( double travel, double spare, double margin ) noexcept {
		if( m_lead < 0.0 ) {
			m_travel = travel;
			m_lead   = travel + margin;
		}

		m_travel += ( travel - m_travel ) * average_weight;

		// too early: the next ones start later. too late: earlier, but no earlier than a frame that waits nowhere has to.
		const double error = std::clamp( spare - margin, -m_interval, m_interval );
		m_lead -= error * ( error > 0.0 ? early_gain : late_gain );
		m_lead = std::clamp( m_lead, 0.0, m_travel + margin );
	}

	// -- the pacing --

	const char* pacer_state_name( pacer_state_t state ) noexcept {
		switch( state ) {
		case pacer_state_t::waiting:
			return "waiting";
		case pacer_state_t::usable:
			return "usable";
		case pacer_state_t::lost:
			return "lost";
		default:
			return "off";
		}
	}

	pacer_state_t LatencyPacer::state( double now ) const noexcept {
		if( !m_on )
			return pacer_state_t::off;

		if( usable( now ) )
			return pacer_state_t::usable;

		return m_was_usable ? pacer_state_t::lost : pacer_state_t::waiting;
	}

	void LatencyPacer::started( std::uint64_t frame, double ready, double at, bool ticks ) noexcept {
		const start_t& last = m_starts[ ( frame - 1 ) % kept_starts ];
		if( last.m_frame == frame - 1 ) {
			const double busy = std::min( ready - last.m_at, stale_after );
			if( last.m_ticks )
				m_tick_cost += ( std::max( busy - m_busy, 0.0 ) - m_tick_cost ) * FrameQueue::average_weight;
			else
				m_busy += ( busy - m_busy ) * FrameQueue::average_weight;
		}

		m_starts[ frame % kept_starts ] = { frame, at, ticks };
	}

	void LatencyPacer::finished( const paced_frame_t& frame ) noexcept {
		const double since    = frame.m_finished - m_last.m_finished;
		const bool   display  = frame.m_shown > 0.0;
		const bool   compares = m_last.m_frame && since > 0.0 && since < stale_after &&
		                      display == ( m_last.m_shown > 0.0 );

		// the first one after a load, or after a change of vsync.
		if( !compares ) {
			m_last           = frame;
			m_gpu            = { };
			m_display        = { };
			m_display_margin = least_display_margin;
			m_skips          = 0.0;

			return;
		}

		// where it started, if the one ahead of it is known too.
		const start_t& kept  = m_starts[ frame.m_frame % kept_starts ];
		const bool     known = kept.m_frame == frame.m_frame && frame.m_frame == m_last.m_frame + 1;

		reached_gpu( frame, known ? &kept : nullptr );
		if( display )
			reached_display( frame, known ? &kept : nullptr );

		m_last = frame;
		m_was_usable |= m_gpu.lead( ) >= 0.0;
	}

	void LatencyPacer::reached_gpu( const paced_frame_t& frame, const start_t* start ) noexcept {
		const double free     = m_last.m_finished;
		double       interval = m_gpu.interval( );

		// one long frame doesn't say much about the next ones.
		const double took = frame.m_finished - free;
		if( start )
			interval += interval > 0.0 ? ( std::min( took, 2.0 * interval ) - interval ) * FrameQueue::average_weight
			                           : took;

		m_gpu.set_turns( frame.m_finished, interval );
		if( start )
			m_gpu.arrived( frame.m_submitted - start->m_at, free - frame.m_submitted, gpu_margin );
	}

	void LatencyPacer::reached_display( const paced_frame_t& frame, const start_t* start ) noexcept {
		const double free = m_clock.refresh( ) + m_clock.period( );
		m_clock.shown( frame.m_shown );

		const double period = m_clock.period( );
		m_display.set_turns( m_clock.refresh( ) + period, period );
		if( !start || !( period > 0.0 ) )
			return;

		// a late frame costs a refresh, so the next ones come a little earlier for a while.
		if( m_clock.skipped( ) && m_skips < most_skips )
			m_display_margin = std::min( m_display_margin + late_step, std::max( period / 2.0, least_display_margin ) );
		else
			m_display_margin = std::max( m_display_margin - late_step / margin_frames, least_display_margin );

		m_skips += ( ( m_clock.skipped( ) ? 1.0 : 0.0 ) - m_skips ) * skips_weight;
		m_display.arrived( frame.m_finished - start->m_at, free - frame.m_finished, m_display_margin );
	}

	double LatencyPacer::start( std::uint64_t frame, double now, double next_tick ) const noexcept {
		if( frame <= m_last.m_frame || !usable( now ) )
			return 0.0;

		// the frames between it and the last one that ended have their turns first.
		const std::uint64_t others   = frame - m_last.m_frame - 1;
		const bool          vsync    = m_display.lead( ) >= 0.0 && m_skips < most_skips;
		const double        start    = vsync ? m_display.start( others ) : m_gpu.start( others );
		const double        interval = std::max( m_gpu.interval( ), m_display.interval( ) );

		// where most frames simulate, it is just a part of them.
		if( !( start > 0.0 ) || !( next_tick > 0.0 ) || interval > shortest_tick / 2.0 )
			return start;

		// how many frames before the next one that simulates, and how much time each gives it by starting right after
		// the last.
		const double frames = start < next_tick ? std::ceil( ( next_tick - start ) / interval ) : 0.0;
		const double early  = m_tick_cost - frames * std::max( interval - m_busy, 0.0 );

		return start - std::max( early, 0.0 );
	}

}
