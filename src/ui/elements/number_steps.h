#pragma once

#include "screen_input.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// how every number control steps: its - and + buttons, Up and Down in its field, the wheel on its pressed row. by default a
// step suits the value (0.1s below 1, 1s up to 10, 10s up to 100) and crosses the range in 30 presses at most, else it
// is fixed or from a list (settings/row_steps.h). Shift and the page keys go ten steps, Alt a tenth of one.
namespace p2sr {
	inline constexpr double large_steps{ 10.0 };
	inline constexpr double fine_steps{ 0.1 };

	// the smallest difference a decimal row keeps.
	inline constexpr double finest_decimal{ 0.01 };

	// how a control's presses move its number.
	enum class step_rule_t : std::uint8_t {
		automatic,  // scaled, but never more than range_step
		scaled,     // follows the value's size: the decade it is in, toward zero the one below
		fixed,      // the same step everywhere
		listed,     // the next of a list of values, the range's ends included
	};

	// a control's step policy; value-initialized it is automatic.
	struct step_policy_t {
		step_rule_t   m_rule{ step_rule_t::automatic };
		double        m_size{ };       // fixed: one press; scaled: the least a press moves (0: the range's own)
		double        m_share{ 1.0 };  // scaled: a press as a share of the value's decade (0.1: 0.01s below 1)
		double        m_most{ };       // scaled: the most a press moves; 0 for no limit
		const double* m_values{ };     // listed: ascending, with static storage
		std::size_t   m_count{ };
	};

	constexpr step_policy_t scaled_steps( double least = 0.0, double share = 1.0, double most = 0.0 ) noexcept {
		return { step_rule_t::scaled, least, share, most, nullptr, 0 };
	}

	constexpr step_policy_t fixed_steps( double size ) noexcept {
		return { step_rule_t::fixed, size, 1.0, 0.0, nullptr, 0 };
	}

	template < std::size_t count >
	constexpr step_policy_t listed_steps( const double ( &values )[ count ] ) noexcept {
		return { step_rule_t::listed, 0.0, 1.0, 0.0, values, count };
	}

	// the frame rates a rate control's - and + walk (fps_max, the
	// performance rows' rates, a graph's top): the common caps and
	// refresh rates.
	inline constexpr double frame_rates[]{ 30, 60, 120, 144, 165, 240, 300, 360, 500, 1000 };

	// the power of ten at or below magnitude (above 0); with below, the one
	// under a magnitude that is itself one, so going down from 1 takes 0.1s.
	// a float's 0.1, a hair over or under, counts as 0.1.
	inline double decade( double magnitude, bool below ) noexcept {
		constexpr double slack{ 1e-4 };

		// the logarithm can land one power off, so it is put right.
		double power = std::pow( 10.0, std::floor( std::log10( magnitude ) ) );
		if( power * 10.0 <= magnitude * ( 1.0 + slack ) )
			power *= 10.0;
		else if( power > magnitude * ( 1.0 + slack ) )
			power /= 10.0;

		if( below && power >= magnitude * ( 1.0 - slack ) )
			power /= 10.0;

		return power;
	}

	// one press of a scaled policy at value toward direction's sign: its
	// share of the value's decade (the one below going toward zero from a
	// power of ten), within its least and most.
	inline double scaled_step( double value, double direction, const step_policy_t& policy ) noexcept {
		const double magnitude = std::fabs( value );
		double       size      = policy.m_size;

		if( magnitude > policy.m_size && magnitude > 0.0 )
			size = std::max( policy.m_size,
			                 policy.m_share * decade( magnitude, ( value > 0.0 ) != ( direction > 0.0 ) ) );

		return policy.m_most > 0.0 ? std::min( size, policy.m_most ) : size;
	}

	// the smallest of these that crosses a range in at most 30 presses,
	// never finer than finest: an automatic control's largest step.
	inline double range_step( double minimum, double maximum, double finest ) noexcept {
		constexpr double sizes[]{ 0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0,
		                          10.0, 25.0, 50.0, 100.0, 250.0, 500.0, 1000.0, 2500.0, 5000.0 };
		constexpr double most{ 30.0 };

		for( const double size : sizes ) {
			if( size >= finest * ( 1.0 - 1e-9 ) && ( maximum - minimum ) / size <= most )
				return size;
		}

		return std::max( finest, std::ceil( ( maximum - minimum ) / most ) );
	}

	// the policy a control with this range and finest value steps by: an automatic one made scaled, with range_step
	// its most; a scaled one's least filled in: its finest value, or 0.1 for a decimal one (less for a range under 1).
	inline step_policy_t resolved_steps( const step_policy_t& policy, double minimum, double maximum,
	                                     double finest ) noexcept {
		const double  range = maximum - minimum;
		double        least = finest;
		step_policy_t steps = policy;

		// a small range gets a smaller least step.
		if( range > 0.0 )
			least = std::max( finest, std::min( 0.1, decade( range, false ) / 10.0 ) );

		switch( policy.m_rule ) {
		case step_rule_t::automatic: {
			const double most = range_step( minimum, maximum, finest );
			steps             = scaled_steps( std::min( least, most ) );
			steps.m_most      = most;

			return steps;
		}
		case step_rule_t::scaled:
			steps.m_size  = policy.m_size > 0.0 ? std::max( policy.m_size, finest ) : least;
			steps.m_share = policy.m_share > 0.0 ? policy.m_share : 1.0;

			return steps;
		case step_rule_t::fixed:
			return fixed_steps( std::max( policy.m_size, finest ) );
		case step_rule_t::listed:
			break;
		}

		return policy;
	}

	// where a value is along its slider, 0 to 1. listed values are evenly far apart, whatever is between them, and are
	// the slider's whole range.
	inline double slider_place( double value, const step_policy_t& policy, double minimum, double maximum ) noexcept {
		if( policy.m_rule != step_rule_t::listed )
			return maximum > minimum ? std::clamp( ( value - minimum ) / ( maximum - minimum ), 0.0, 1.0 ) : 0.0;

		const double* const values = policy.m_values;
		const std::size_t   last   = policy.m_count - 1;
		const std::size_t   above  = std::upper_bound( values, values + policy.m_count, value ) - values;

		if( above == 0 )
			return 0.0;

		if( above > last )
			return 1.0;

		// a typed value between two of them.
		const std::size_t below = above - 1;
		const double      part  = ( value - values[ below ] ) / ( values[ above ] - values[ below ] );

		return ( static_cast< double >( below ) + part ) / static_cast< double >( last );
	}

	// the step nearest to a place along the slider.
	inline double slider_value( double place, const step_policy_t& policy, double minimum, double maximum,
	                            double finest ) noexcept {
		const double at = std::clamp( place, 0.0, 1.0 );

		if( policy.m_rule == step_rule_t::listed ) {
			const double last = static_cast< double >( policy.m_count - 1 );
			return policy.m_values[ static_cast< std::size_t >( std::lround( at * last ) ) ];
		}

		const bool   fixed = policy.m_rule == step_rule_t::fixed;
		const double step  = fixed ? std::max( policy.m_size, finest ) : range_step( minimum, maximum, finest );
		const double value = minimum + at * ( maximum - minimum );

		return std::clamp( std::round( value / step ) * step, minimum, maximum );
	}

	// the steps a control asks for, as the last thing an event's method takes (model_binder_t::event).
	struct control_steps_t {
		double m_count{ };
	};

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

		if( shift != 0 )
			return direction * large_steps;

		return alt != 0 ? direction * fine_steps : direction;
	}

	// value moved by steps of size, on the grid of steps from origin, so
	// presses never leave 0.30000001 behind and a typed 0.42 goes to 0.45.
	// finest is the smallest difference the control keeps.
	inline double stepped( double value, double steps, double origin, double size, double finest ) noexcept {
		// a part of a step makes the grid finer, not finer than the control's values.
		const double count = std::fabs( steps );
		const double grid  = count < 1.0 ? std::max( size * count, std::min( size, finest ) ) : size;

		// the grid lines past the value, a hair of tolerance either side.
		const double whole  = std::max( count, 1.0 );
		const double offset = ( value - origin ) / grid;
		const double line   = steps < 0.0 ? std::ceil( offset - 1e-3 ) - whole : std::floor( offset + 1e-3 ) + whole;

		return origin + grid * line;
	}

	// from value, the next of values (ascending) in the steps' direction,
	// however many steps a press asks for; value itself past the list's end
	// that way.
	inline double listed_step( double value, double steps, const double* values, std::size_t count ) noexcept {
		if( !values || count == 0 || steps == 0.0 )
			return value;

		// a decimal row keeps floats: its 0.7, a hair under, is on the list's 0.7.
		constexpr double slack{ 1e-4 };

		// up: the first one above.
		if( steps > 0.0 ) {
			for( std::size_t index = 0; index < count; ++index ) {
				if( values[ index ] > value + slack )
					return values[ index ];
			}

			return value;
		}

		// down: the last one below.
		for( std::size_t index = count; index > 0; --index ) {
			if( values[ index - 1 ] < value - slack )
				return values[ index - 1 ];
		}

		return value;
	}

	// value moved by one press of steps (+-1, +-10 with Shift, +-0.1 with Alt) under policy, within minimum and
	// maximum. finest is the smallest difference the control keeps (1 for whole numbers). The one path every number
	// control steps through.
	inline double step_number( double value, double steps, const step_policy_t& policy, double minimum, double maximum,
	                           double finest ) noexcept {
		if( steps == 0.0 )
			return value;

		// the rule with its sizes worked out.
		const step_policy_t rule = resolved_steps( policy, minimum, maximum, finest );
		double              next = value;

		switch( rule.m_rule ) {
		case step_rule_t::listed:
			// the range's ends count as the list's first and last values.
			next = listed_step( value, steps, rule.m_values, rule.m_count );
			if( steps > 0.0 && ( next <= value || next > maximum ) )
				next = maximum;
			else if( steps < 0.0 && ( next >= value || next < minimum ) )
				next = minimum;

			break;
		case step_rule_t::scaled:
			next = stepped( value, steps, 0.0, scaled_step( value, steps, rule ), finest );
			break;
		case step_rule_t::fixed:
		case step_rule_t::automatic:
			next = stepped( value, steps, 0.0, rule.m_size, finest );
			break;
		}

		return std::clamp( next, minimum, maximum );
	}
}
