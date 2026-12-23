#include "latency_pacer.h"

#include <algorithm>
#include <cmath>

namespace p2sr {

	void LatencyPacer::present( double held, double since_previous ) noexcept {
		if( !std::isfinite( held ) || !std::isfinite( since_previous ) )
			return;

		if( held < 0.0 || since_previous < 0.0 )
			return;

		// too long ago to say anything about this one: start over.
		if( since_previous > stale_after ) {
			reset( );
			since_previous = 0.0;
		}

		// DXVK's own cost: the shortest recent Present, rising slowly so a change in it is followed.
		m_cost = m_cost < 0.0 ? held : std::min( held, m_cost + cost_rise );

		// the bottleneck's interval: a running average, from the second Present on.
		if( since_previous > 0.0 ) {
			if( m_present_interval > 0.0 )
				m_present_interval += ( since_previous - m_present_interval ) * interval_weight;
			else
				m_present_interval = since_previous;
		}

		// was this Present held for longer than DXVK itself needs?
		const double backlog = held - std::min( m_cost, cost_limit );
		m_held_in_row        = backlog > backlog_threshold ? m_held_in_row + 1 : 0;

		// Presents leave one bottleneck interval apart: start frames that far apart, plus a share of the backlog until
		// it is gone.
		if( m_held_in_row >= backlog_presents && m_present_interval > 0.0 )
			m_interval = m_present_interval + backlog / drain_frames;

		// nothing is held: give way a little each frame.
		else if( !m_held_in_row )
			m_interval -= m_interval * release;

		if( m_interval < min_interval )
			m_interval = 0.0;

		m_interval = std::min( m_interval, max_interval );
	}

	void LatencyPacer::reset( ) noexcept {
		m_interval         = 0.0;
		m_cost             = -1.0;
		m_present_interval = 0.0;
		m_held_in_row      = 0;
	}

}
