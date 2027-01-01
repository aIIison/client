#pragma once

#include "bridge/bridge_logic.h"
#include "callback.h"
#include "carried_objects.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

// the engine's side of a replay, bound once by its owner (Replay::set_sources).
namespace p2sr::recorded_partner {
	// what a replay asks of the engine, all with m_context: for one player (0, 1), or for one of the
	// server's entities by index. the optional ones may be null.
	struct replay_sources_t {
		// the player's commands come from source (null: its own again), and it is teleported.
		bool ( *m_set_source )( void* context, std::int32_t player, command_source_fn_t source, void* source_context );
		bool ( *m_teleport )( void* context, std::int32_t player, const vector_t* position, const vector_t* angles,
		                      const vector_t* velocity );

		// a console command, for its signals and outcomes.
		run_command_fn_t m_run;

		// one of the server's entities, and a teleport of it. optional: without them a dropped object goes
		// where the inputs put it.
		entity_fn_t m_entity;
		bool ( *m_move )( void* context, std::int32_t index, const vector_t* position, const vector_t* angles,
		                  const vector_t* velocity );

		// says once why something can't be done.
		void ( *m_problem )( void* context, const char* why );
		void* m_context;

		// the player's own view on its client. optional: false when that player's view isn't this client's to set.
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );

		// placement every tick: the player put at a place with a
		// velocity without a teleport.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );

		// the value of a server entity's data map field by name (EngineBridge::server_entity_field). optional:
		// without it a gate link that reads a field is never waited for.
		bool ( *m_field )( void* context, std::int32_t index, const char* field, std::int64_t& value );

		// the gel under a place (EngineBridge::paint_at). optional: without it a gel link is never waited for.
		bool ( *m_paint )( void* context, const vector_t& place, std::int32_t& power );

		// what a box meets on its way, and whether the robots block each other (EngineBridge::sweep,
		// players_collide). optional: without the sweep (or where it answers nothing) the partner has no body
		// and the timing is Exact.
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out );
		bool ( *m_players_collide )( void* context );

		// what a box meets but the count entities listed in past (EngineBridge::sweep_past). optional: without it a
		// partner off its run finds no way on foot.
		bool ( *m_sweep_past )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                        const vector_t& maxs, const std::int32_t* past, std::size_t count, sweep_t& out );

		// a player's m_takedamage (EngineBridge::set_player_damage), DAMAGE_NO while its run plays: a turret's spread is
		// random. optional: without it, or without m_field, the game can kill it.
		bool ( *m_set_damage )( void* context, std::int32_t player, std::uint8_t mode );

		// a player counts as one who jumped (EngineBridge::set_player_jumped). optional: without it the crouch key
		// crouches it in a jump of its run that didn't count for ours.
		bool ( *m_set_jumped )( void* context, std::int32_t player );

		// its crouch is over at once (EngineBridge::end_player_crouch), or takes that many milliseconds more
		// (EngineBridge::set_player_crouch_time). optional: without them it may crouch where its run stood.
		bool ( *m_end_crouch )( void* context, std::int32_t player );
		bool ( *m_set_crouch_time )( void* context, std::int32_t player, std::int32_t left );

		// a player fades out (shown false) or in again, over fade_ticks (way_back.h). optional: without it a partner
		// that gets back to its run is only teleported.
		bool ( *m_fade )( void* context, std::int32_t player, bool shown );
	};
}
