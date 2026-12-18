#pragma once

#include "routes.h"

#include <cmath>
#include <cstdint>
#include <limits>

// a step's settings (docs/viewsnaps-plan.md, "How a snap works"): the
// sensitivity, m_yaw and count divider that make one count on each axis
// (or a minisnap's few) take the step's view to its target, worked out as
// srconfigs' viewsnap.cfg does (its sar_function viewsnap and friends; only
// the meaning is srconfigs', the code is our own). sensitivity and m_yaw are
// always positive: the hint says which way to move. A mini-snap takes many
// counts of at most mini_sensitivity each, so the hand turns at the player's
// own speed (the divider per axis, auto_dividers) and lands exactly. An
// axis lock holds the other axis still: a held sensitivity with m_yaw
// carrying the turn for pitch locked (srconfigs' sens_horiz_only), m_yaw 0
// for yaw locked (sens_vert_only), and either way the locked axis's count
// divider takes no counts (locked_dividers). Every value is finite
// for any finite step, so arming never breaks the finite rule. Pure and
// header-only; worked out once per arm, never per frame.
namespace p2sr::viewsnaps {
	inline constexpr float default_turn{ 0.022f };  // m_pitch's and m_yaw's default: degrees per count at sensitivity 1
	// the sensitivity for pitch held still, near srconfigs' 0.0001 but a
	// power of two (2^-13): m_yaw is then the turn times 8192 exactly, so
	// the game's float m_yaw * ( counts * sensitivity ) is exactly the turn
	// times the counts, however many counts a frame brings.
	inline constexpr float held_sensitivity{ 1.0f / 8192.0f };
	// a count divider that takes no counts on its axis (CountDivider::hold).
	inline constexpr std::uint32_t held_divider{ std::numeric_limits< std::uint32_t >::max( ) };
	inline constexpr float         pitch_clamp{ 89.0f };       // cl_pitchup and cl_pitchdown
	inline constexpr float         mini_sensitivity{ 20.0f };  // a mini-snap's most per count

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
		return pitch < -pitch_clamp ? -pitch_clamp : pitch > pitch_clamp ? pitch_clamp
		                                                                 : pitch;
	}

	// the yaw change the shorter way round, in [-180, 180).
	inline double yaw_change( double from, double to ) noexcept {
		return wrap_yaw( to - from );
	}

	// a count divider from a ratio of raw counts to game counts: rounded,
	// at least 1, at most a billion.
	inline std::uint32_t divider_for( double ratio ) noexcept {
		return ratio < 1.5 ? std::uint32_t{ 1 } : static_cast< std::uint32_t >( ratio > 1e9 ? 1e9 : std::round( ratio ) );
	}

	// the turn a snap or mini-snap takes on each axis, its lock's axis 0:
	// pitch down, yaw the shorter way round.
	inline view_t step_turn( const snap_step_t& step ) noexcept {
		view_t turn;
		if( step.m_lock != axis_lock_t::yaw_only )
			turn.m_pitch = static_cast< float >( static_cast< double >( clamp_pitch( step.m_to_pitch ) ) - clamp_pitch( step.m_from_pitch ) );
		if( step.m_lock != axis_lock_t::pitch_only )
			turn.m_yaw = static_cast< float >( yaw_change( step.m_from_yaw, step.m_to_yaw ) );
		return turn;
	}

	// a step's settings for a player whose own sensitivity is
	// player_sensitivity, with the Settings row's count divider. false, and
	// nothing to set, for a sensitivity or step that isn't finite and positive.
	inline bool snap_values( const snap_step_t& step, float player_sensitivity, std::uint32_t row_divider, snap_values_t& out, float m_pitch = default_turn ) noexcept {
		out               = { };
		const bool finite = std::isfinite( step.m_from_pitch ) && std::isfinite( step.m_from_yaw ) && std::isfinite( step.m_to_pitch ) && std::isfinite( step.m_to_yaw ) &&
		                    std::isfinite( step.m_turn );
		if( !finite || !std::isfinite( player_sensitivity ) || player_sensitivity <= 0.0f || !std::isfinite( m_pitch ) || m_pitch <= 0.0f )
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
			// sens_horiz_only_snap: pitch held, a set yaw per count; the
			// auto count divider makes a count take the hand as far as the
			// player's own turn of that size would.
			const double own  = static_cast< double >( default_turn ) * player_sensitivity;
			const double turn = step.m_turn > 0.0f ? step.m_turn : own;
			out.m_sensitivity = held_sensitivity;
			out.m_yaw         = static_cast< float >( static_cast< float >( turn ) / static_cast< double >( held_sensitivity ) );
			out.m_divider     = divider;
			return true;
		}

		default:
			break;
		}

		const view_t turn  = step_turn( step );
		const double pitch = turn.m_pitch;
		const double yaw   = turn.m_yaw;

		// one count each way, or for a mini-snap as many as keep each count
		// at most mini_sensitivity's turn: the sensitivity from the pitch's
		// counts, m_yaw from the yaw's. With no pitch turn the sensitivity is
		// held (pitch barely turns) unless an unlocked mini-snap turns pitch
		// at its most, as srconfigs' does.
		const bool   mini        = step.m_kind == snap_kind_t::mini;
		const bool   held        = pitch == 0.0 && ( !mini || step.m_lock == axis_lock_t::yaw_only );
		const double most        = static_cast< double >( mini_sensitivity ) * m_pitch;
		const double vertical    = mini && pitch != 0.0 ? std::ceil( std::fabs( pitch ) / most ) : 1.0;
		const double horizontal  = mini && yaw != 0.0 ? std::ceil( std::fabs( yaw ) / most ) : 1.0;
		const double sensitivity = pitch != 0.0 ? std::fabs( pitch ) / vertical / m_pitch : held ? held_sensitivity
		                                                                                         : static_cast< double >( mini_sensitivity );
		// m_yaw against the sensitivity the game will have, as a float.
		out.m_sensitivity = static_cast< float >( sensitivity );
		out.m_yaw         = static_cast< float >( std::fabs( yaw ) / horizontal / out.m_sensitivity );
		out.m_divider     = divider;
		out.m_counts_y    = static_cast< std::int32_t >( pitch > 0.0 ? vertical : pitch < 0.0 ? -vertical
		                                                                                      : 0.0 );
		out.m_counts_x    = static_cast< std::int32_t >( yaw > 0.0 ? -horizontal : yaw < 0.0 ? horizontal
		                                                                                     : 0.0 );

		return std::isfinite( out.m_sensitivity ) && std::isfinite( out.m_yaw );
	}

	// the auto count divider's (docs/viewsnaps-plan.md): for each axis, the
	// raw counts the player's own sensitivity and m_yaw (x) or m_pitch (y)
	// need to turn as far as one of the step's game counts does, so the snap
	// fires after the same hand movement as an ordinary turn of that size.
	// an axis the step doesn't turn gets 1, the player's own 1:1.
	struct axis_dividers_t {
		std::uint32_t m_x{ 1 };
		std::uint32_t m_y{ 1 };
	};

	inline axis_dividers_t auto_dividers( const snap_values_t& values, float own_sensitivity, float own_yaw, float m_pitch = default_turn ) noexcept {
		const double own_x = std::fabs( static_cast< double >( own_sensitivity ) * own_yaw );
		const double own_y = std::fabs( static_cast< double >( own_sensitivity ) * m_pitch );
		const double x     = std::fabs( static_cast< double >( values.m_sensitivity ) * values.m_yaw );
		const double y     = std::fabs( static_cast< double >( values.m_sensitivity ) * m_pitch );
		return { own_x > 0.0 && std::isfinite( x / own_x ) ? divider_for( x / own_x ) : 1u, own_y > 0.0 && std::isfinite( y / own_y ) ? divider_for( y / own_y ) : 1u };
	}

	// a step's locked axis takes no counts at all while it is armed, so it
	// stays exactly where it is: pitch for a pitch-locked snap or mini-snap
	// and a turn (their held sensitivity would still move it a little), yaw
	// for a yaw-locked one.
	inline axis_dividers_t locked_dividers( const snap_step_t& step, axis_dividers_t dividers ) noexcept {
		if( step.m_kind == snap_kind_t::turn || ( step.m_kind != snap_kind_t::fixed && step.m_lock == axis_lock_t::yaw_only ) )
			dividers.m_y = held_divider;
		if( step.m_kind != snap_kind_t::fixed && step.m_kind != snap_kind_t::turn && step.m_lock == axis_lock_t::pitch_only )
			dividers.m_x = held_divider;
		return dividers;
	}

	// the view after the game takes counts with these settings, in float as
	// the game does: pitch += m_pitch * sensitivity * down, yaw -= m_yaw *
	// sensitivity * right, the pitch clamped.
	inline view_t apply_counts( const view_t& from, const snap_values_t& values, std::int32_t right, std::int32_t down, float m_pitch = default_turn ) noexcept {
		const float x = static_cast< float >( right ) * values.m_sensitivity;
		const float y = static_cast< float >( down ) * values.m_sensitivity;

		return { clamp_pitch( from.m_pitch + m_pitch * y ), wrap_yaw( from.m_yaw - values.m_yaw * x ) };
	}
}
