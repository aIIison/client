#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "screen_input.h"

// how every number control steps (#650): its - and + buttons, and Up and Down
// in its field. Shift, and the page keys, go ten steps at once; Alt goes a
// tenth of one, never finer than the control's values. Header-only, like
// screen_input.h.
namespace p2sr {
	inline constexpr double large_steps{ 10.0 };
	inline constexpr double fine_steps{ 0.1 };

	// a Settings number's step (one press of - or +): the smallest of these
	// that crosses its range in at most 30 presses; a whole number's at
	// least 1. a wide range (a rate up to 1000) also takes a typed value.
	inline double number_step( double minimum, double maximum, bool whole ) noexcept {
		constexpr double sizes[]{ 0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0 };
		constexpr double most{ 30.0 };
		for( const double size : sizes ) {
			if( ( !whole || size >= 1.0 ) && ( maximum - minimum ) / size <= most )
				return size;
		}

		return whole ? std::ceil( ( maximum - minimum ) / most ) : ( maximum - minimum ) / most;
	}

	// the steps an event asks for: its direction at index, then whether Shift
	// and Alt are down. 0 without a direction.
	//   step(row.id, 1, ev.shift_key, ev.alt_key)
	inline double argument_steps( const char* const* arguments, std::size_t count, std::size_t index ) noexcept {
		std::int32_t direction{ };
		std::int32_t shift{ };
		std::int32_t alt{ };
		argument_number( arguments, count, direction, index );
		argument_number( arguments, count, shift, index + 1 );
		argument_number( arguments, count, alt, index + 2 );

		return direction * ( shift != 0 ? large_steps : alt != 0 ? fine_steps
		                                                         : 1.0 );
	}

	// value moved by steps of size, on the grid of steps from origin, so
	// presses never leave 0.30000001 behind and a typed 0.42 goes to 0.45.
	// finest is the smallest difference the control keeps.
	inline double stepped( double value, double steps, double origin, double size, double finest ) noexcept {
		const double count  = std::fabs( steps );
		const double grid   = count < 1.0 ? std::max( size * count, std::min( size, finest ) ) : size;
		const double whole  = std::max( count, 1.0 );
		const double offset = ( value - origin ) / grid;

		return origin + grid * ( steps < 0.0 ? std::ceil( offset - 1e-3 ) - whole : std::floor( offset + 1e-3 ) + whole );
	}

	// a control whose presses walk a list (#788): from value, the next of
	// values (ascending) in the steps' direction, however many steps a
	// press asks for; value itself past the list's end that way.
	inline double listed_step( double value, double steps, const double* values, std::size_t count ) noexcept {
		if( !values || count == 0 || steps == 0.0 )
			return value;
		if( steps > 0.0 ) {
			for( std::size_t index = 0; index < count; ++index ) {
				if( values[ index ] > value )
					return values[ index ];
			}
			return value;
		}
		for( std::size_t index = count; index > 0; --index ) {
			if( values[ index - 1 ] < value )
				return values[ index - 1 ];
		}
		return value;
	}
}
