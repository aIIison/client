#pragma once

#include "../../sdk/p2sr_mod.h"
#include "events.h"
#include "game_state.h"

#include <cstring>

// the client's events and its snapshot of the game as the mod API's structs; plain copies.
namespace p2sr::mods {
	// -- the game's state --

	inline p2sr_vector_t mirror( const vector_t& from ) noexcept {
		return { from.m_x, from.m_y, from.m_z };
	}

	inline void mirror_player( const player_state_t& from, p2sr_player_state_t& to ) noexcept {
		to.m_position     = mirror( from.m_position );
		to.m_velocity     = mirror( from.m_velocity );
		to.m_angles       = mirror( from.m_angles );
		to.m_buttons      = from.m_buttons;
		to.m_forward_move = from.m_forward_move;
		to.m_side_move    = from.m_side_move;
		to.m_grounded     = from.m_grounded ? 1 : 0;
		to.m_ducked       = from.m_ducked ? 1 : 0;
		to.m_known        = from.m_known ? 1 : 0;
		to.m_reserved     = 0;
	}

	inline void mirror_state( const game_state_t& from, p2sr_game_state_t& to ) noexcept {
		static_assert( sizeof( to.m_map ) == sizeof( from.m_map ), "the map names have the same limit" );
		std::memcpy( to.m_map, from.m_map, sizeof( to.m_map ) );

		to.m_size              = sizeof( to );
		to.m_tick              = from.m_tick;
		to.m_interval_per_tick = from.m_interval_per_tick;
		to.m_loading           = from.m_loading ? 1 : 0;
		to.m_paused            = from.m_paused ? 1 : 0;
		to.m_challenge_mode    = from.m_challenge_mode ? 1 : 0;
		to.m_demo_recording    = from.m_demo_recording ? 1 : 0;
		to.m_demo_playback     = from.m_demo_playback ? 1 : 0;
		to.m_server_visible    = from.m_server_visible ? 1 : 0;
		to.m_coop_role         = static_cast< std::uint8_t >( from.m_coop_role );
		to.m_splitscreen       = from.m_splitscreen ? 1 : 0;
		mirror_player( from.m_player, to.m_player );
		mirror_player( from.m_partner, to.m_partner );
	}

	// -- the events --

	inline p2sr_timer_t convert( timer_kind_t timer ) noexcept {
		return timer == timer_kind_t::fullgame ? P2SR_TIMER_FULLGAME : P2SR_TIMER_CHALLENGE_MODE;
	}

	inline p2sr_run_mode_t convert( run_mode_t mode ) noexcept {
		return mode == run_mode_t::practice ? P2SR_RUN_MODE_PRACTICE : P2SR_RUN_MODE_RUN;
	}

	inline p2sr_map_loaded_event_t convert( const map_loaded_event_t& event ) noexcept {
		return { sizeof( p2sr_map_loaded_event_t ), event.m_map };
	}

	inline p2sr_level_start_event_t convert( const level_start_event_t& event ) noexcept {
		return { sizeof( p2sr_level_start_event_t ), event.m_map, event.m_tick };
	}

	inline p2sr_level_end_event_t convert( const level_end_event_t& event ) noexcept {
		return { sizeof( p2sr_level_end_event_t ), event.m_map, event.m_tick };
	}

	inline p2sr_cm_timer_start_event_t convert( const cm_timer_start_event_t& event ) noexcept {
		return { sizeof( p2sr_cm_timer_start_event_t ), event.m_tick };
	}

	inline p2sr_cm_timer_stop_event_t convert( const cm_timer_stop_event_t& event ) noexcept {
		p2sr_cm_timer_stop_event_t to{ };
		to.m_size     = sizeof( to );
		to.m_tick     = event.m_tick;
		to.m_ticks    = event.m_ticks;
		to.m_finished = event.m_finished ? P2SR_TRUE : P2SR_FALSE;

		return to;
	}

	inline p2sr_player_spawn_event_t convert( const player_spawn_event_t& event ) noexcept {
		return { sizeof( p2sr_player_spawn_event_t ), event.m_player, event.m_tick };
	}

	inline p2sr_restart_event_t convert( const restart_event_t& event ) noexcept {
		return { sizeof( p2sr_restart_event_t ), event.m_map, event.m_tick };
	}

	inline p2sr_demo_start_event_t convert( const demo_start_event_t& event ) noexcept {
		return { sizeof( p2sr_demo_start_event_t ), event.m_name, event.m_tick };
	}

	inline p2sr_demo_stop_event_t convert( const demo_stop_event_t& event ) noexcept {
		return { sizeof( p2sr_demo_stop_event_t ), event.m_name, event.m_ticks };
	}

	inline p2sr_mode_changed_event_t convert( const mode_changed_event_t& event ) noexcept {
		return { sizeof( p2sr_mode_changed_event_t ), convert( event.m_mode ), convert( event.m_previous ) };
	}

	inline p2sr_entity_input_event_t convert( const entity_input_event_t& event ) noexcept {
		p2sr_entity_input_event_t to{ };
		to.m_size        = sizeof( to );
		to.m_target_name = event.m_target_name;
		to.m_class_name  = event.m_class_name;
		to.m_input_name  = event.m_input_name;
		to.m_parameter   = event.m_parameter;
		to.m_tick        = event.m_tick;

		return to;
	}

	inline p2sr_portal_placed_event_t convert( const portal_placed_event_t& event ) noexcept {
		p2sr_portal_placed_event_t to{ };
		to.m_size     = sizeof( to );
		to.m_player   = event.m_player;
		to.m_portal   = event.m_portal;
		to.m_position = mirror( event.m_position );
		to.m_tick     = event.m_tick;

		return to;
	}

	inline p2sr_cm_flags_event_t convert( const cm_flags_event_t& event ) noexcept {
		return { sizeof( p2sr_cm_flags_event_t ), event.m_player, event.m_tick };
	}

	inline p2sr_timer_start_event_t convert( const timer_start_event_t& event ) noexcept {
		p2sr_timer_start_event_t to{ };
		to.m_size     = sizeof( to );
		to.m_timer    = convert( event.m_timer );
		to.m_map      = event.m_map;
		to.m_category = event.m_category;
		to.m_tick     = event.m_tick;

		return to;
	}

	inline p2sr_timer_split_event_t convert( const timer_split_event_t& event ) noexcept {
		p2sr_timer_split_event_t to{ };
		to.m_size    = sizeof( to );
		to.m_timer   = convert( event.m_timer );
		to.m_name    = event.m_name;
		to.m_index   = event.m_index;
		to.m_ticks   = event.m_ticks;
		to.m_segment = event.m_segment;
		to.m_trigger = event.m_trigger ? P2SR_TRUE : P2SR_FALSE;

		return to;
	}

	inline p2sr_timer_reset_event_t convert( const timer_reset_event_t& event ) noexcept {
		return { sizeof( p2sr_timer_reset_event_t ), convert( event.m_timer ), event.m_ticks };
	}

	inline p2sr_timer_finish_event_t convert( const timer_finish_event_t& event ) noexcept {
		p2sr_timer_finish_event_t to{ };
		to.m_size              = sizeof( to );
		to.m_timer             = convert( event.m_timer );
		to.m_ticks             = event.m_ticks;
		to.m_interval_per_tick = event.m_interval_per_tick;
		to.m_seconds           = event.m_seconds;

		return to;
	}
}
