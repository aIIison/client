#include "hud_readouts.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace p2sr::hud {
	namespace {
		constexpr double powers[]{ 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9 };
		static_assert( sizeof( powers ) / sizeof( powers[ 0 ] ) == max_readout_decimals + 1,
		               "one power per decimal place" );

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

		// a million at 9 decimals, far past any map's size or speed; a double
		// holds every step up to here exactly.
		constexpr double limit{ 1e15 };
		const double     scaled = std::clamp( static_cast< double >( value ) * powers[ places( decimals ) ], -limit,
		                                      limit );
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

	std::size_t text_length( const char* text ) noexcept {
		std::size_t          length{ };
		const unsigned char* at = reinterpret_cast< const unsigned char* >( text ? text : "" );
		while( next_character( at ) != 0 )
			++length;
		return length;
	}

	bool fit_length( fit_t& fit, std::size_t length, double now, bool at_once ) noexcept {
		const auto shown = static_cast< std::int32_t >( length );
		fit.m_length     = shown;
		if( shown >= fit.m_width || at_once ) {
			const bool changed = shown != fit.m_width;
			fit.m_width        = shown;
			fit.m_narrow_at    = 0.0;
			return changed;
		}

		// shorter: narrow to the longest text seen meanwhile once the hold is over.
		if( fit.m_narrow_at == 0.0 ) {
			fit.m_held      = shown;
			fit.m_narrow_at = now + fit_hold_seconds;
		} else {
			fit.m_held = std::max< std::int32_t >( fit.m_held, shown );
		}
		return false;
	}

	bool settle_fit( fit_t& fit, double now ) noexcept {
		if( fit.m_narrow_at == 0.0 || now < fit.m_narrow_at )
			return false;

		fit.m_width     = fit.m_held;
		fit.m_narrow_at = 0.0;
		// a text shorter still holds afresh from now.
		if( fit.m_length < fit.m_width ) {
			fit.m_held      = fit.m_length;
			fit.m_narrow_at = now + fit_hold_seconds;
		}
		return true;
	}

	double next_narrowing( double due, const fit_t& fit ) noexcept {
		if( fit.m_narrow_at == 0.0 )
			return due;
		return due == 0.0 ? fit.m_narrow_at : std::min< double >( due, fit.m_narrow_at );
	}

	bool fit_axis( readout_axis_t& axis, double now, bool at_once ) noexcept {
		return fit_length( axis.m_fit, text_length( axis.m_text ), now, at_once );
	}
}
