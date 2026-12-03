#include "hud_readouts.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace p2sr::hud {
	namespace {
		constexpr double powers[]{ 1.0, 10.0, 100.0, 1000.0 };
		static_assert( sizeof( powers ) / sizeof( powers[ 0 ] ) == max_readout_decimals + 1, "one power per decimal place" );

		std::size_t places( std::size_t decimals ) noexcept {
			return decimals > max_readout_decimals ? max_readout_decimals : decimals;
		}
	}

	std::size_t shown_decimals( std::size_t decimals, run_mode_t mode ) noexcept {
		const std::size_t limit = mode == run_mode_t::run ? run_readout_decimals : max_readout_decimals;
		return decimals > limit ? limit : decimals;
	}

	std::int64_t readout_steps( float value, std::size_t decimals ) noexcept {
		if( !std::isfinite( value ) )
			return no_reading;

		// far past any map's size; keeps the steps inside an int64.
		constexpr double limit{ 1e15 };
		const double     scaled = std::clamp( static_cast< double >( value ) * powers[ places( decimals ) ], -limit, limit );
		return static_cast< std::int64_t >( std::llround( scaled ) );
	}

	void format_readout( std::int64_t steps, std::size_t decimals, char* buffer, std::size_t size ) noexcept {
		if( steps == no_reading || steps == stale_reading ) {
			copy_text( buffer, size, display::missing_text );
			return;
		}

		const std::size_t shown = places( decimals );
		format_fixed( buffer, size, static_cast< double >( steps ) / powers[ shown ], static_cast< int >( shown ) );
	}

	bool read_axis( readout_axis_t& axis, float value, bool known, std::size_t decimals, bool force ) noexcept {
		const std::int64_t steps = known ? readout_steps( value, decimals ) : no_reading;
		if( steps == axis.m_steps && !force )
			return false;

		axis.m_steps = steps;
		format_readout( steps, decimals, axis.m_text, sizeof( axis.m_text ) );
		return true;
	}
}
