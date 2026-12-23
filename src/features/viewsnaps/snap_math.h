#pragma once

#include "routes.h"

#include <cmath>
#include <algorithm>
#include <cstdint>

// the settings that make a step's mouse counts turn the view exactly to its target
// (docs/viewsnaps-plan.md, "How a snap works"). It means what srconfigs' viewsnap.cfg means; the
// code is our own. Worked out once per arm, and every value is finite for any finite step.
namespace p2sr::viewsnaps {
	// degrees a count turns at sensitivity 1: m_yaw's default, and always so for pitch, since the
	// game holds m_pitch to 0.022 without sv_cheats (docs/viewsnaps-audit.md).
	inline constexpr float default_turn{ 0.022f };

	// the least and most sensitivity the game keeps. srconfigs uses the least to hold pitch still.
	inline constexpr float held_sensitivity{ 0.0001f };
	inline constexpr float most_sensitivity{ 1e7f };

	// cl_pitchup and cl_pitchdown.
	inline constexpr float pitch_clamp{ 89.0f };

	// srconfigs' minisnap_size: the most degrees of pitch a mini-snap count turns.
	inline constexpr float default_mini_size{ 2.0f };

	// what an armed step sets. sensitivity and m_yaw are never negative: the hint says which way to move.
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

	// -- angles --

	// a yaw in [-180, 180).
	inline float wrap_yaw( double yaw ) noexcept {
		double wrapped = std::fmod( yaw + 180.0, 360.0 );
		if( wrapped < 0.0 )
			wrapped += 360.0;

		return static_cast< float >( wrapped - 180.0 );
	}

	inline float clamp_pitch( float pitch ) noexcept {
		if( pitch < -pitch_clamp )
			return -pitch_clamp;

		if( pitch > pitch_clamp )
			return pitch_clamp;

		return pitch;
	}

	// the yaw change the shorter way round, in [-180, 180).
	inline double yaw_change( double from, double to ) noexcept {
		return wrap_yaw( to - from );
	}

	// the turn a snap or mini-snap takes on each axis: pitch down, yaw the shorter way round, and 0
	// on a locked axis.
	inline view_t step_turn( const snap_step_t& step ) noexcept {
		view_t turn;

		if( step.m_lock != axis_lock_t::yaw_only )
			turn.m_pitch = static_cast< float >( static_cast< double >( clamp_pitch( step.m_to_pitch ) ) -
			                                     clamp_pitch( step.m_from_pitch ) );

		if( step.m_lock != axis_lock_t::pitch_only )
			turn.m_yaw = static_cast< float >( yaw_change( step.m_from_yaw, step.m_to_yaw ) );

		return turn;
	}

	// -- a step's values --

	// the sensitivity the game keeps for a value: clamped to its bounds, as a float.
	inline float game_sensitivity( double value ) noexcept {
		if( value < held_sensitivity )
			return held_sensitivity;

		if( value > most_sensitivity )
			return most_sensitivity;

		return static_cast< float >( value );
	}

	// the counts a mini-snap splits a turn into, at least 1. srconfigs' angles are decimal text and
	// ours floats, whose last bit mustn't add a count: 90.0000076 / 2 is 45 counts, as 90 / 2 is.
	inline double mini_counts( double turn, double size ) noexcept {
		return std::fmax( 1.0, std::ceil( std::fabs( turn ) / size - 1e-4 ) );
	}

	// srconfigs' sens_horiz_only_snap: pitch held, and m_turn degrees of yaw a count. Without a turn
	// it is sens_horiz_only, which turns at the player's own speed.
	inline void turn_values( const snap_step_t& step, float player_sensitivity, snap_values_t& out ) noexcept {
		const double own  = static_cast< double >( default_turn ) * player_sensitivity;
		const double turn = step.m_turn > 0.0f ? step.m_turn : own;

		out.m_sensitivity = held_sensitivity;
		out.m_yaw         = static_cast< float >( turn / held_sensitivity );
	}

	// srconfigs' viewsnap: from a view to a view, in one count each way or a mini-snap's few.
	inline void view_values( const snap_step_t& step, snap_values_t& out ) noexcept {
		// how far does the view turn, and which kind of snap is it?
		const view_t turn       = step_turn( step );
		const double pitch      = turn.m_pitch;
		const double yaw        = turn.m_yaw;
		const bool   mini       = step.m_kind == snap_kind_t::mini;
		const bool   pitch_held = step.m_lock == axis_lock_t::yaw_only;
		const double size       = step.m_turn > 0.0f ? step.m_turn : default_mini_size;

		// a mini-snap that doesn't turn pitch takes its counts from the yaw, as srconfigs does: pitch
		// then turns as much a count as yaw and is free, unless the step locks it.
		const double steps_from = mini && pitch == 0.0 && !pitch_held ? yaw : pitch;

		double vertical   = 1.0;
		double horizontal = 1.0;

		// a mini-snap takes several counts, the yaw's in proportion to the pitch's.
		if( mini && pitch_held ) {
			horizontal = mini_counts( yaw, size );
		}
		else if( mini && steps_from != 0.0 ) {
			vertical   = mini_counts( steps_from, size );
			horizontal = std::fmax( 1.0, std::round( std::fabs( yaw * vertical / steps_from ) ) );
		}

		// the sensitivity as the game keeps it (0 becomes its least), and m_yaw against that.
		out.m_sensitivity = game_sensitivity( pitch_held ? 0.0 : std::fabs( steps_from ) / vertical / default_turn );
		out.m_yaw         = static_cast< float >( std::fabs( yaw ) / horizontal / out.m_sensitivity );

		// which way does the mouse move? an axis that doesn't turn takes no counts.
		if( pitch != 0.0 )
			out.m_counts_y = static_cast< std::int32_t >( pitch > 0.0 ? vertical : -vertical );

		if( yaw != 0.0 )
			out.m_counts_x = static_cast< std::int32_t >( yaw > 0.0 ? -horizontal : horizontal );
	}

	// a step's settings for a player with this sensitivity of their own, and the Settings row's count
	// divider. false for a sensitivity or step that isn't finite and positive.
	inline bool snap_values( const snap_step_t& step, float player_sensitivity, std::uint32_t row_divider,
	                         snap_values_t& out ) noexcept {
		out = { };

		const bool finite = std::isfinite( step.m_from_pitch ) && std::isfinite( step.m_from_yaw ) &&
		                    std::isfinite( step.m_to_pitch ) && std::isfinite( step.m_to_yaw ) &&
		                    std::isfinite( step.m_turn );
		if( !finite || !std::isfinite( player_sensitivity ) || player_sensitivity <= 0.0f )
			return false;

		// a step with a sensitivity and m_yaw of its own can't turn backwards.
		if( step.m_kind == snap_kind_t::fixed && ( step.m_to_pitch < 0.0f || step.m_to_yaw < 0.0f ) )
			return false;

		out.m_divider = row_divider ? row_divider : 1;

		switch( step.m_kind ) {
		case snap_kind_t::fixed:
			out.m_sensitivity = step.m_to_pitch;
			out.m_yaw         = step.m_to_yaw;

			return true;
		case snap_kind_t::turn:
			turn_values( step, player_sensitivity, out );

			return true;
		default:
			view_values( step, out );

			return std::isfinite( out.m_sensitivity ) && std::isfinite( out.m_yaw );
		}
	}

	// -- count dividers --

	// how many raw mouse counts make one game count, on each axis on its own.
	struct axis_dividers_t {
		std::uint32_t m_x{ 1 };
		std::uint32_t m_y{ 1 };
	};

	// a count divider from a ratio of raw counts to game counts: rounded,
	// at least 1, at most a billion.
	inline std::uint32_t divider_for( double ratio ) noexcept {
		if( ratio < 1.5 )
			return 1;

		return static_cast< std::uint32_t >( ratio > 1e9 ? 1e9 : std::round( ratio ) );
	}

	// the dividers with which the snap fires after the same hand movement as an ordinary turn of that
	// size at the player's own sensitivity and m_yaw. An axis the step doesn't turn gets 1.
	inline axis_dividers_t auto_dividers( const snap_values_t& values, float own_sensitivity, float own_yaw ) noexcept {
		// what one game count turns: the player's own way, and while the snap is armed.
		const double own_x = std::fabs( static_cast< double >( own_sensitivity ) * own_yaw );
		const double own_y = std::fabs( static_cast< double >( own_sensitivity ) * default_turn );
		const double x     = std::fabs( static_cast< double >( values.m_sensitivity ) * values.m_yaw );
		const double y     = std::fabs( static_cast< double >( values.m_sensitivity ) * default_turn );

		axis_dividers_t dividers;

		if( own_x > 0.0 && std::isfinite( x / own_x ) )
			dividers.m_x = divider_for( x / own_x );

		if( own_y > 0.0 && std::isfinite( y / own_y ) )
			dividers.m_y = divider_for( y / own_y );

		return dividers;
	}

	// the count dividers an armed step sets: picked for each axis with Auto count divider on, else
	// srconfigs' one value on both.
	inline axis_dividers_t snap_dividers( const snap_step_t& step, const snap_values_t& values, float own_sensitivity,
	                                      float own_yaw, bool auto_divider ) noexcept {
		const double own        = static_cast< double >( own_sensitivity );
		const bool   pitch_held = values.m_sensitivity <= held_sensitivity;

		if( auto_divider ) {
			axis_dividers_t dividers = auto_dividers( values, own_sensitivity, own_yaw );

			// held pitch takes the larger divider, so a hand's stray vertical movement barely turns it.
			if( step.m_kind != snap_kind_t::fixed && pitch_held )
				dividers.m_y = std::max( dividers.m_x, values.m_divider );

			return dividers;
		}

		// a snap and set_sens take the Settings row's.
		std::uint32_t divider = values.m_divider;

		// a turn and a mini-snap move at the player's own speed. srconfigs never holds a mini-snap's
		// pitch; here its yaw then sets the speed.
		if( step.m_kind == snap_kind_t::turn && own > 0.0 )
			divider = divider_for( static_cast< double >( values.m_sensitivity ) * values.m_yaw /
			                       ( static_cast< double >( default_turn ) * own ) );
		else if( step.m_kind == snap_kind_t::mini && pitch_held )
			divider = auto_dividers( values, own_sensitivity, own_yaw ).m_x;
		else if( step.m_kind == snap_kind_t::mini && own > 0.0 )
			divider = divider_for( values.m_sensitivity / own );

		return { divider, divider };
	}

	// the view after the game takes counts with these settings, in float as the game does it.
	inline view_t apply_counts( const view_t& from, const snap_values_t& values, std::int32_t right,
	                            std::int32_t down ) noexcept {
		const float x = static_cast< float >( right ) * values.m_sensitivity;
		const float y = static_cast< float >( down ) * values.m_sensitivity;

		return { clamp_pitch( from.m_pitch + default_turn * y ), wrap_yaw( from.m_yaw - values.m_yaw * x ) };
	}
}
