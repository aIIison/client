#include "latency_pacer.h"

#include <algorithm>
#include <cmath>

namespace p2sr {

	void LatencyPacer::present( double held, double since_previous ) noexcept {
		if( !std::isfinite( held ) || !std::isfinite( since_previous ) || held < 0.0 || since_previous < 0.0 )
			return;

		if( since_previous > stale_after ) {
			reset( );
			since_previous = 0.0;
		}

		// DXVK's own cost: the shortest recent Present, rising slowly so a
		// change in it is followed.
		m_cost = m_cost < 0.0 ? held : std::min( held, m_cost + cost_rise );

		if( since_previous > 0.0 )
			m_present_interval = m_present_interval > 0.0
			                         ? m_present_interval + ( since_previous - m_present_interval ) * 0.1
			                         : since_previous;

		const double backlog = held - std::min( m_cost, cost_limit );
		m_held_in_row        = backlog > backlog_threshold ? m_held_in_row + 1 : 0;
		if( m_held_in_row >= backlog_presents && m_present_interval > 0.0 )
			// Presents leave one bottleneck interval apart; start frames that
			// far apart, plus a share of the backlog until it is gone.
			m_interval = m_present_interval + backlog / drain_frames;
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
