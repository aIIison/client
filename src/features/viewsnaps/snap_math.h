#pragma once

#include "routes.h"

#include <cmath>
#include <algorithm>
#include <cstdint>

// a step's settings (docs/viewsnaps-plan.md, "How a snap works"): the
// sensitivity, m_yaw and count divider that make one count on each axis
// (or a mini-snap's few) take the step's view to its target, worked out as
// srconfigs' viewsnap.cfg does (its sar_function viewsnap, __viewsnap_h and
// friends; only the meaning is srconfigs', the code is our own). Pitch turns
// 0.022 degrees a count at sensitivity 1 whatever m_pitch says: the game
// bounds m_pitch to 0.022 without sv_cheats (docs/viewsnaps-audit.md), and
// srconfigs divides by 0.022 too. sensitivity and m_yaw are always
// positive: the hint says which way to move. A snap that doesn't turn pitch
// sets sensitivity 0, which the game clamps to its least, 0.0001 (pitch
// held, srconfigs' sens_horiz_only); one that doesn't turn yaw gets m_yaw 0.
// Every value is finite for any finite step, so arming never breaks the
// finite rule. Pure and header-only; worked out once per arm, never per
// frame.
namespace p2sr::viewsnaps {
	inline constexpr float default_turn{
	    0.022f };  // m_yaw's default and the game's pitch factor: degrees per count at sensitivity 1
	inline constexpr float held_sensitivity{
	    0.0001f };                                    // sensitivity's least in the game, and srconfigs' for pitch held
	inline constexpr float most_sensitivity{ 1e7f };  // sensitivity's most in the game
	inline constexpr float pitch_clamp{ 89.0f };      // cl_pitchup and cl_pitchdown
	inline constexpr float default_mini_size{
	    2.0f };  // srconfigs' minisnap_size: the most degrees of pitch a mini-snap count turns

	struct snap_values_t {
		float         m_sensitivity{ };
		float         m_yaw{ };
		std::uint32_t m_divider{ 1 };
		std::int32_t  m_counts_x{ };  // game counts to move right; negative: left
		std::int32_t  m_counts_y{ };  // game counts to move down; negative: up
	};

	struct view_t {
		float m_pitch{ };
		float m_yaw{ };
	};

	// a yaw in [-180, 180).
	inline float wrap_yaw( double yaw ) noexcept {
		double wrapped = std::fmod( yaw + 180.0, 360.0 );
		if( wrapped < 0.0 )
			wrapped += 360.0;

		return static_cast< float >( wrapped - 180.0 );
	}

	inline float clamp_pitch( float pitch ) noexcept {
		return pitch < -pitch_clamp ? -pitch_clamp : pitch > pitch_clamp ? pitch_clamp : pitch;
	}

	// the yaw change the shorter way round, in [-180, 180).
	inline double yaw_change( double from, double to ) noexcept {
		return wrap_yaw( to - from );
	}

	// a count divider from a ratio of raw counts to game counts: rounded,
	// at least 1, at most a billion.
	inline std::uint32_t divider_for( double ratio ) noexcept {
		return ratio < 1.5 ? std::uint32_t{ 1 }
		                   : static_cast< std::uint32_t >( ratio > 1e9 ? 1e9 : std::round( ratio ) );
	}

	// the turn a snap or mini-snap takes on each axis, its lock's axis 0:
	// pitch down, yaw the shorter way round.
	inline view_t step_turn( const snap_step_t& step ) noexcept {
		view_t turn;

		if( step.m_lock != axis_lock_t::yaw_only )
			turn.m_pitch = static_cast< float >( static_cast< double >( clamp_pitch( step.m_to_pitch ) ) -
			                                     clamp_pitch( step.m_from_pitch ) );

		if( step.m_lock != axis_lock_t::pitch_only )
			turn.m_yaw = static_cast< float >( yaw_change( step.m_from_yaw, step.m_to_yaw ) );

		return turn;
	}

	// the sensitivity the game keeps for a value: clamped to its bounds, as a float.
	inline float game_sensitivity( double value ) noexcept {
		return static_cast< float >( value < held_sensitivity   ? held_sensitivity
		                             : value > most_sensitivity ? most_sensitivity
		                                                        : value );
	}

	// a step's settings for a player whose own sensitivity is
	// player_sensitivity, with the Settings row's count divider. false, and
	// nothing to set, for a sensitivity or step that isn't finite and positive.
	inline bool snap_values( const snap_step_t& step, float player_sensitivity, std::uint32_t row_divider,
	                         snap_values_t& out ) noexcept {
		out = { };

		const bool finite = std::isfinite( step.m_from_pitch ) && std::isfinite( step.m_from_yaw ) &&
		                    std::isfinite( step.m_to_pitch ) && std::isfinite( step.m_to_yaw ) &&
		                    std::isfinite( step.m_turn );
		if( !finite || !std::isfinite( player_sensitivity ) || player_sensitivity <= 0.0f )
			return false;

		const std::uint32_t divider = row_divider ? row_divider : 1;

		switch( step.m_kind ) {
		case snap_kind_t::fixed:
			if( step.m_to_pitch < 0.0f || step.m_to_yaw < 0.0f )
				return false;

			out.m_sensitivity = step.m_to_pitch;
			out.m_yaw         = step.m_to_yaw;
			out.m_divider     = divider;

			return true;

		case snap_kind_t::turn: {
			// sens_horiz_only_snap: sensitivity 0.0001 (pitch held), m_yaw the
			// turn per count over it; sens_horiz_only (no turn) turns at the
			// player's own speed.
			const double own  = static_cast< double >( default_turn ) * player_sensitivity;
			const double turn = step.m_turn > 0.0f ? step.m_turn : own;
			out.m_sensitivity = held_sensitivity;
			out.m_yaw         = static_cast< float >( turn / held_sensitivity );
			out.m_divider     = divider;

			return true;
		}

		default:
			break;
		}

		// viewsnap <from> <to> [minisnap] [size]: dP and dY the turn (a
		// locked axis's 0); one count each way, or for a mini-snap
		// ceil( |dP| / size ) pitch counts and as many yaw counts as keep
		// srconfigs' ratio, at least 1. A mini-snap that doesn't turn pitch
		// takes its counts from the yaw (srconfigs sets dP to dY): pitch
		// turns as much a count as yaw and is free, unless the step locks it.
		const view_t turn       = step_turn( step );
		const double pitch      = turn.m_pitch;
		const double yaw        = turn.m_yaw;
		const bool   mini       = step.m_kind == snap_kind_t::mini;
		const bool   pitch_held = step.m_lock == axis_lock_t::yaw_only;
		const double size       = step.m_turn > 0.0f ? step.m_turn : default_mini_size;
		const double steps_from = mini && pitch == 0.0 && !pitch_held ? yaw : pitch;

		// srconfigs' angles are decimal text; ours are floats, whose last bit
		// mustn't add a count: 90.0000076 / 2 is 45 counts, as 90 / 2 is.
		const auto counts_for = [ size ]( double turn ) {
			return std::fmax( 1.0, std::ceil( std::fabs( turn ) / size - 1e-4 ) );
		};

		double vertical   = 1.0;
		double horizontal = 1.0;

		if( mini && pitch_held ) {
			horizontal = counts_for( yaw );
		}
		else if( mini && steps_from != 0.0 ) {
			vertical   = counts_for( steps_from );
			horizontal = std::fmax( 1.0, std::round( std::fabs( yaw * vertical / steps_from ) ) );
		}

		// the sensitivity as the game keeps it (0 clamps to 0.0001), and m_yaw against that.
		out.m_sensitivity = game_sensitivity( pitch_held ? 0.0 : std::fabs( steps_from ) / vertical / default_turn );
		out.m_yaw         = static_cast< float >( std::fabs( yaw ) / horizontal / out.m_sensitivity );
		out.m_divider     = divider;
		out.m_counts_y    = static_cast< std::int32_t >( pitch > 0.0 ? vertical : pitch < 0.0 ? -vertical : 0.0 );
		out.m_counts_x    = static_cast< std::int32_t >( yaw > 0.0 ? -horizontal : yaw < 0.0 ? horizontal : 0.0 );

		return std::isfinite( out.m_sensitivity ) && std::isfinite( out.m_yaw );
	}

	// the auto count divider's (docs/viewsnaps-plan.md): for each axis, the
	// raw counts the player's own sensitivity and m_yaw (x) or 0.022 (y)
	// need to turn as far as one of the step's game counts does, so the snap
	// fires after the same hand movement as an ordinary turn of that size.
	// an axis the step doesn't turn gets 1, the player's own 1:1.
	struct axis_dividers_t {
		std::uint32_t m_x{ 1 };
		std::uint32_t m_y{ 1 };
	};

	inline axis_dividers_t auto_dividers( const snap_values_t& values, float own_sensitivity, float own_yaw ) noexcept {
		const double own_x = std::fabs( static_cast< double >( own_sensitivity ) * own_yaw );
		const double own_y = std::fabs( static_cast< double >( own_sensitivity ) * default_turn );
		const double x     = std::fabs( static_cast< double >( values.m_sensitivity ) * values.m_yaw );
		const double y     = std::fabs( static_cast< double >( values.m_sensitivity ) * default_turn );

		return { own_x > 0.0 && std::isfinite( x / own_x ) ? divider_for( x / own_x ) : 1u,
		         own_y > 0.0 && std::isfinite( y / own_y ) ? divider_for( y / own_y ) : 1u };
	}

	// the count divider an armed step sets, on each axis.
	// - Auto count divider on: auto_dividers, except that pitch held at
	//   sensitivity 0.0001 gets the larger of the other axis's divider and
	//   the row's, so a hand's stray vertical movement barely turns it (as
	//   srconfigs' one divider on both axes does).
	// - off: srconfigs' one value on both axes: the row's for a snap and
	//   set_sens; for a turn round( turn / ( 0.022 * own ) ) (its
	//   45.454545 / old sens); for a mini-snap round( sensitivity / own )
	//   (with pitch held, which srconfigs never does, its yaw's own speed).
	// every value is a whole number of raw counts a game count, on each axis
	// on its own: what a mouse with X and Y DPI of its own does.
	inline axis_dividers_t snap_dividers( const snap_step_t& step, const snap_values_t& values, float own_sensitivity,
	                                      float own_yaw, bool auto_divider ) noexcept {
		const double own = static_cast< double >( own_sensitivity );

		if( auto_divider ) {
			axis_dividers_t dividers = auto_dividers( values, own_sensitivity, own_yaw );

			if( step.m_kind != snap_kind_t::fixed && values.m_sensitivity <= held_sensitivity )
				dividers.m_y = std::max( dividers.m_x, values.m_divider );

			return dividers;
		}

		std::uint32_t divider = values.m_divider;

		if( step.m_kind == snap_kind_t::turn && own > 0.0 )
			divider = divider_for( static_cast< double >( values.m_sensitivity ) * values.m_yaw /
			                       ( static_cast< double >( default_turn ) * own ) );
		else if( step.m_kind == snap_kind_t::mini && values.m_sensitivity <= held_sensitivity )
			divider =
			    auto_dividers( values, own_sensitivity, own_yaw ).m_x;  // pitch held: the yaw at the player's speed
		else if( step.m_kind == snap_kind_t::mini && own > 0.0 )
			divider = divider_for( values.m_sensitivity / own );

		return { divider, divider };
	}

	// the view after the game takes counts with these settings, in float as
	// the game does: pitch += 0.022 * sensitivity * down, yaw -= m_yaw *
	// sensitivity * right, the pitch clamped.
	inline view_t apply_counts( const view_t& from, const snap_values_t& values, std::int32_t right,
	                            std::int32_t down ) noexcept {
		const float x = static_cast< float >( right ) * values.m_sensitivity;
		const float y = static_cast< float >( down ) * values.m_sensitivity;

		return { clamp_pitch( from.m_pitch + default_turn * y ), wrap_yaw( from.m_yaw - values.m_yaw * x ) };
	}
}
