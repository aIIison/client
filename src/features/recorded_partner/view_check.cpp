#include "view_check.h"

#include "console.h"

#include <cmath>

// compares a player's view with its run's, tick by tick.
namespace p2sr::recorded_partner {
	void check_view( view_check_t& check, const replay_demo_t& demo, const vector_t& angles, double tick ) noexcept {
		const std::int32_t lag = demo.m_lag > 0 ? demo.m_lag : 0;
		vector_t           run{ };

		if( !view_at( demo.m_commands, demo.m_moments, lag, tick, run ) )
			return;

		// how far off is it at the same tick?
		const float apart = view_apart( angles, run );
		check.m_most      = check.m_samples == 0 || apart > check.m_most ? apart : check.m_most;
		check.m_pitch += static_cast< double >( angles.m_x - run.m_x );
		check.m_yaw += static_cast< double >( std::remainder( angles.m_y - run.m_y, 360.0f ) );

		// and how far some ticks either side?
		for( std::int32_t shift = -view_check_lags; shift <= view_check_lags; ++shift ) {
			vector_t shifted{ };

			if( !view_at( demo.m_commands, demo.m_moments, lag, tick + static_cast< double >( shift ), shifted ) )
				shifted = run;

			check.m_apart[ shift + view_check_lags ] += static_cast< double >( view_apart( angles, shifted ) );
		}

		++check.m_samples;
	}

	void print_view_check( const char* name, const char* what, const view_check_t& check ) {
		if( check.m_samples == 0 ) {
			console_detail( "[p2sr] %s: %s: not known\n", name, what );
			return;
		}

		// at which lag was it closest?
		const double samples = static_cast< double >( check.m_samples );
		std::int32_t closest = 0;

		for( std::int32_t shift = -view_check_lags; shift <= view_check_lags; ++shift ) {
			if( check.m_apart[ shift + view_check_lags ] < check.m_apart[ closest + view_check_lags ] )
				closest = shift;
		}

		const char* way = closest < 0 ? "earlier" : "later";

		console_detail( "[p2sr] %s: %s against the run's view, %u ticks: %.2f degrees apart on average, %.2f at most; "
		                "pitch %+.2f and yaw %+.2f off on average; "
		                "closest to the run's view %d ticks %s (%.2f apart)\n",
		                name, what, check.m_samples, check.m_apart[ view_check_lags ] / samples,
		                static_cast< double >( check.m_most ), check.m_pitch / samples, check.m_yaw / samples,
		                closest < 0 ? -closest : closest, way, check.m_apart[ closest + view_check_lags ] / samples );
	}
}
