#include "partner_body.h"

#include "partner_links.h"
#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

// what the partner's body does about its next step, asked of our game every
// server tick (docs/recorded_partner.md, "The partner's body").
namespace p2sr::recorded_partner {
	// -- asking the demo --

	vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		path_t path{ };
		path_at( demo.m_moments, tick, path );

		return path.m_position;
	}

	vector_t place_beside( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t at = place_at( demo, tick );

		// only there and on the next tick is it known how far beside.
		if( world.m_aside_tick < 0 || tick < world.m_aside_tick || tick > world.m_aside_tick + 1 )
			return at;

		return offset_by( at, world.m_aside[ tick - world.m_aside_tick ] );
	}

	bool on_ground_at( const std::vector< bool >& on_ground, std::int32_t tick ) noexcept {
		return tick >= 0 && static_cast< std::size_t >( tick ) < on_ground.size( ) &&
		       on_ground[ static_cast< std::size_t >( tick ) ];
	}

	bool on_ground_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return on_ground_at( demo.m_on_ground, tick );
	}

	bool rests_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return on_ground_at( demo.m_rests, tick );
	}

	bool trips_on( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return std::any_of( demo.m_items.begin( ), demo.m_items.end( ), [ & ]( const body_item_t& item ) {
			return item.m_kind == body_item_kind_t::trip && item.m_tick == tick;
		} );
	}

	std::int32_t last_tick( const replay_demo_t& demo ) noexcept {
		return static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;
	}

	const demos::gate_t& entry_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
	}

	const demos::gate_t& exit_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
	}

	const demos::gate_change_t& state_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];
	}

	// -- the sweeps --

	namespace {
		// the body on a step to a tick of the track: from one place to another, its
		// lowest point that far over its feet, that wide to each side.
		struct body_move_t {
			std::int32_t m_tick;
			vector_t     m_from;
			vector_t     m_to;
			float        m_lift;
			float        m_half{ body_half };
		};

		// what a sweep of it says about some entities. solid: it starts in one of them.
		struct way_t {
			bool m_blocked;
			bool m_solid;
		};

		// lifted over steps and floors, and mostly narrower than the player for the track's own error.
		struct body_box_t {
			vector_t m_mins;
			vector_t m_maxs;
		};

		body_box_t body_box( const replay_demo_t& demo, std::int32_t tick, float lift, float half = body_half ) noexcept {
			const demos::runner_state_t* state = demos::runner_at( demo.m_runner_states, tick );
			const float                  top   = state && state->m_ducked ? body_top_ducked : body_top;

			body_box_t box{ };
			box.m_mins = { -half, -half, lift };
			box.m_maxs = { half, half, top };

			return box;
		}

		way_t sweep_box( const body_move_t& move, const body_box_t& box, const body_entities_t& entities,
		                 const body_world_t& world ) noexcept {
			sweep_t hit{ };

			if( entities.m_count == 0 )
				return { };

			if( !world.m_sweep( world.m_context, move.m_from, move.m_to, box.m_mins, box.m_maxs, entities.m_indices,
			                    entities.m_count, none, hit ) )
				return { };

			return { hit.m_hit && !hit.m_start_solid, hit.m_start_solid };
		}

		// what the body starts in never holds it, nor hides the others.
		way_t sweep_body( const replay_demo_t& demo, const body_move_t& move, const body_entities_t& entities,
		                  const body_world_t& world ) noexcept {
			const body_box_t box = body_box( demo, move.m_tick, move.m_lift, move.m_half );
			way_t            way = sweep_box( move, box, entities, world );

			if( !way.m_solid || entities.m_count <= 1 )
				return way;

			// in one of them: each of them alone.
			for( std::size_t index = 0; !way.m_blocked && index < entities.m_count; ++index )
				way.m_blocked = sweep_box( move, box, { entities.m_indices + index, 1 }, world ).m_blocked;

			return way;
		}

		// what a step passes can be swept: it is no trip, and no portal is near,
		// whose hole the sweep doesn't know.
		bool can_sweep( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			path_t from{ };

			if( !path_at( demo.m_moments, tick - 1, from ) || from.m_portal )
				return false;

			return !world.m_portal_near( world.m_context, place_beside( demo, tick - 1, world ), portal_zone ) &&
			       !world.m_portal_near( world.m_context, place_beside( demo, tick, world ), portal_zone );
		}
	}

	bool step_free( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
	                const body_world_t& world, std::int32_t* met ) noexcept {
		if( !can_sweep( demo, tick, world ) )
			return true;

		// what is there, the world too?
		const body_box_t   box  = body_box( demo, tick, body_lift );
		const std::int32_t self = portal_owner( demo.m_robot );
		sweep_t            hit{ };

		if( !world.m_sweep( world.m_context, from, to, box.m_mins, box.m_maxs, nullptr, 0, self, hit ) )
			return true;

		if( met )
			*met = hit.m_entity;

		if( !hit.m_hit && !hit.m_start_solid )
			return true;

		// the runner and what it holds aren't in the way.
		return hit.m_entity == world.m_runner_entity || ( hit.m_entity >= 0 && hit.m_entity == world.m_held_entity );
	}

	bool stands_up( const replay_demo_t& demo, std::int32_t at, const vector_t& place,
	                const body_world_t& world ) noexcept {
		const demos::runner_state_t* runner = demos::runner_at( demo.m_runner_states, at );

		// on the ground the game does it.
		if( !runner || runner->m_ducked || runner->m_grounded )
			return false;

		// without a jump ours may crouch a tick before its run. in a portal's hole neither the packets nor a sweep say.
		if( !runner->m_jumped && ( crouched_near( demo.m_runner_states, at ) ||
		                           world.m_portal_near( world.m_context, place, portal_zone ) ) )
			return false;

		// what was in the way of the run's legs or head can still be there in our game.
		return step_free( demo, at, place, place, world );
	}

	bool floor_below( const replay_demo_t& demo, std::int32_t tick, float depth, bool with_world,
	                  const body_world_t& world, std::int32_t* met ) noexcept {
		// a floor that takes it up is still under the place it leaves: it
		// moves in the same tick (Propulsion Retrieval's plates, 12 a tick).
		const vector_t feet = place_beside( demo, tick, world );
		path_t         before{ };
		const bool     rises = path_at( demo.m_moments, tick - 1, before ) && !before.m_portal &&
		                   before.m_position.m_z < feet.m_z;

		// from over its feet down.
		const vector_t     from = raised( feet, floor_over );
		const vector_t     to{ feet.m_x, feet.m_y, ( rises ? before.m_position.m_z : feet.m_z ) - depth };
		const std::size_t  count = with_world ? 0 : 1;
		const std::int32_t self  = portal_owner( demo.m_robot );

		// a hull as wide as the player and the track's error: its last unit on an
		// edge holds it. starting in something says nothing, that may be a door
		// beside it or the column of the button it stands on: then a narrower one.
		for( const float half : { hull_half + ( hull_half - body_half ), hull_half, body_half } ) {
			const vector_t mins{ -half, -half, 0.0f };
			const vector_t maxs{ half, half, 1.0f };
			sweep_t        hit{ };

			if( !world.m_sweep( world.m_context, from, to, mins, maxs, nullptr, count, self, hit ) )
				return true;

			if( met )
				*met = hit.m_entity;

			if( !hit.m_start_solid )
				return hit.m_hit;
		}

		return true;
	}

	// -- what an item needs --

	namespace {
		// ours is as the run's was, for as long but for a few ticks, so it is as far along. a door's
		// rate of 0 is said of a shut one too.
		bool as_in_run( const demos::gate_change_t& state, std::int32_t age, std::int32_t late,
		                const body_world_t& world ) noexcept {
			return ( state.m_prop != demos::gate_prop_t::playback_rate || state.m_value != 0 ) &&
			       world.m_gate_open( world.m_context, state, age - late );
		}

		// the last step of the flight past a door on which it is as the run's partner left it.
		std::int32_t last_past( const replay_demo_t& demo, const body_item_t& item ) noexcept {
			std::int32_t tick = item.m_tick;

			while( tick < last_tick( demo ) && !on_ground_at( demo, tick ) &&
			       ( item.m_state_end < 0 || tick + 1 < item.m_state_end ) )
				++tick;

			return tick;
		}

		// a door or moving part lets the partner by.
		bool lets_by( const replay_demo_t& demo, const body_item_t& item, const body_world_t& world ) noexcept {
			const demos::gate_change_t& state = state_of( demo, item );

			// ours is as in the run.
			if( as_in_run( state, item.m_state_age, max_step, world ) )
				return true;

			// one it lands on must have come, and one that held it up must have opened.
			if( state.m_kind == demos::gate_kind_t::mover && ( item.m_landing || item.m_dropped ) )
				return false;

			// or not in its way on any step of the flight in_way asks about it: also after its middle, up to the landing
			// (Separation's airlock door, whose middle it passes three ticks before it reaches the leaf).
			for( std::int32_t tick = state.m_tick + std::max( item.m_state_age, 0 ); tick <= last_past( demo, item ); ++tick ) {
				if( !can_sweep( demo, tick, world ) )
					continue;

				const body_move_t move{ tick, place_at( demo, tick - 1 ), place_at( demo, tick ), body_lift };
				const way_t       way = sweep_body( demo, move, world.m_gate_entities[ item.m_gates[ 0 ] ], world );

				if( way.m_blocked || ( way.m_solid && tick == item.m_tick ) )
					return false;
			}

			return true;
		}

		// the recorded pair is there: some robot's serves it, or one the partner's way
		// goes through beside its path does.
		bool pair_there( const replay_demo_t& demo, const body_item_t& item, const body_world_t& world ) noexcept {
			const demos::gate_t& entry = entry_of( demo, item );
			const demos::gate_t& exit  = exit_of( demo, item );

			if( world.m_pair_serves( world.m_context, entry, exit ) )
				return true;

			vector_t in{ };
			vector_t out{ };

			return world.m_way_free && world.m_pair_shift &&
			       world.m_pair_shift( world.m_context, entry, exit, in, out );
		}

		// what it stands on that isn't the world: with it, a hull as wide as the
		// player would start in the wall it stands at.
		bool stands_on_it( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
		                   const body_world_t& world ) noexcept {
			const demos::carrier_use_t* bridge = nullptr;

			if( item.m_carrier >= 0 )
				bridge = &demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];

			// the runner in its place hides it, and is no floor unless the run's was.
			std::int32_t met{ none };
			const bool   below  = floor_below( demo, tick, bridge ? floor_under : floor_over, false, world, &met );
			const bool   hidden = below && !item.m_on_runner && met >= 0 && met == world.m_runner_entity;

			if( below && !hidden )
				return true;

			// a bridge out of a portal lies as far off the run's as that portal, which is near enough.
			const bool from_portal = bridge && bridge->m_source >= 0;

			if( from_portal && world.m_carrier_serves( world.m_context, *bridge, tick ) )
				return true;

			// or it is seen through a pair.
			const bool through_pair = item.m_gates[ 0 ] >= 0;

			if( through_pair && pair_there( demo, item, world ) )
				return true;

			// a hidden one that no portal makes is taken to be there.
			return hidden && !from_portal && !through_pair;
		}
	}

	body_reason_t missing( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
	                       const body_world_t& world ) noexcept {
		switch( item.m_kind ) {
		case body_item_kind_t::trip:
			if( item.m_gates[ 0 ] < 0 || pair_there( demo, item, world ) )
				return body_reason_t::none;

			return body_reason_t::portals;

		case body_item_kind_t::funnel: {
			if( item.m_carrier < 0 )
				return body_reason_t::none;

			const demos::carrier_use_t& use = demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];

			return world.m_carrier_serves( world.m_context, use, tick ) ? body_reason_t::none : body_reason_t::funnel;
		}
		case body_item_kind_t::floor:
			return stands_on_it( demo, item, tick, world ) ? body_reason_t::none : body_reason_t::floor;

		case body_item_kind_t::gate:
			return lets_by( demo, item, world ) ? body_reason_t::none : body_reason_t::door;
		}

		return body_reason_t::none;
	}

	// -- what is in its way --

	namespace {
		// the run's robots touched there, in the air: going on through the
		// runner is what the recording did.
		bool touched( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const demos::track_moment_t* one = moment_at( demo.m_runner_moments, tick );

			if( !one || ( on_ground_at( demo, tick ) && !rests_at( demo, tick ) ) )
				return false;

			// how far on their way to their next packet were they?
			const demos::track_moment_t* const end  = demo.m_runner_moments.data( ) + demo.m_runner_moments.size( );
			const demos::track_moment_t*       two  = one + 1 < end ? one + 1 : one;
			const std::int32_t                 step = two->m_tick - one->m_tick;
			float                              part = 0.0f;

			if( step > 0 && step <= max_step )
				part = static_cast< float >( tick - one->m_tick ) / static_cast< float >( step );

			// were the two boxes that near on every axis?
			const vector_t at   = place_at( demo, tick );
			const auto     near = [ & ]( float from, float to, float place, float size ) {
                return std::fabs( from + ( to - from ) * part - place ) <= size + robots_touch;
			};

			return near( one->m_position.m_x, two->m_position.m_x, at.m_x, 2.0f * hull_half ) &&
			       near( one->m_position.m_y, two->m_position.m_y, at.m_y, 2.0f * hull_half ) &&
			       near( one->m_position.m_z, two->m_position.m_z, at.m_z, player_height );
		}

		// what the items say of a step to a tick that may meet the runner.
		struct runner_step_t {
			std::int32_t m_tick;
			bool         m_trips;      // it goes through a portal
			bool         m_on_runner;  // it stands on them
		};

		// it meets the runner on its way to a place.
		bool hits_runner( const replay_demo_t& demo, const runner_step_t& step, const vector_t& to,
		                  const body_world_t& world ) noexcept {
			body_move_t move{ };
			move.m_tick = step.m_tick;
			move.m_to   = to;

			// out of a portal it is there at once.
			move.m_from = step.m_trips ? to : place_beside( demo, step.m_tick - 1, world );

			// they have no step to climb, so down to its feet, unless the run's partner stood on them.
			move.m_lift = step.m_on_runner ? body_lift : 0.0f;

			// an overlap else ends by the partner going on.
			const way_t way = sweep_body( demo, move, { &world.m_runner_entity, 1 }, world );

			return way.m_blocked || ( step.m_trips && way.m_solid );
		}

		// the runner is in the way of a step of the track. asked near a portal
		// too: only what the portal is on can't be swept there.
		bool runner_blocks( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			if( !world.m_players_collide || touched( demo, tick ) )
				return false;

			// what is this step?
			runner_step_t step{ };
			step.m_tick = tick;

			for( const body_item_t& item : demo.m_items ) {
				if( item.m_tick > tick )
					break;

				if( item.m_until < tick )
					continue;

				step.m_trips |= item.m_kind == body_item_kind_t::trip;
				step.m_on_runner |= item.m_on_runner;
			}

			const vector_t to = place_beside( demo, tick, world );

			if( !hits_runner( demo, step, to, world ) )
				return false;

			// they move on in the same tick: one flying ahead as fast is in nobody's way.
			// one who comes at it is, only where its own step goes into them.
			const vector_t moves = world.m_runner.m_velocity;
			const vector_t after{ to.m_x - moves.m_x / ticks_per_second, to.m_y - moves.m_y / ticks_per_second,
			                      to.m_z - moves.m_z / ticks_per_second };

			return hits_runner( demo, step, after, world );
		}

		// a door holds a player at their full width, where the narrower body would go on into its leaf. only one it is about
		// to walk into: the track's error alone may bring it that near an open one.
		bool walks_into( const replay_demo_t& demo, const body_item_t& item, body_move_t move,
		                 const body_world_t& world ) noexcept {
			const body_entities_t& door = world.m_gate_entities[ item.m_gates[ 0 ] ];
			const vector_t         at   = move.m_to;

			move.m_half = hull_half;

			// pressed against it, the track's error may have it start in the leaf.
			const way_t wide = sweep_body( demo, move, door, world );

			if( !wide.m_blocked && !wide.m_solid )
				return false;

			// does the narrower one meet it on its next steps, before it is past the door's middle?
			for( std::int32_t tick = move.m_tick + 1; tick <= item.m_tick; ++tick ) {
				const body_move_t next{ tick, place_at( demo, tick - 1 ), place_at( demo, tick ), body_lift };

				if( apart( next.m_from, at ) > hull_half || !can_sweep( demo, tick, world ) )
					return false;

				if( sweep_body( demo, next, door, world ).m_blocked )
					return true;
			}

			return false;
		}

		// how far the moving part takes its run up in a tick, by the ticks around one that are all on it.
		float rise_at( const replay_demo_t& demo, const body_item_t& ride, std::int32_t tick ) noexcept {
			const std::int32_t from = std::max( std::min( tick, ride.m_until - max_step ), ride.m_tick );
			const std::int32_t to   = std::min( from + max_step, ride.m_until );
			const float        rose = place_at( demo, to ).m_z - place_at( demo, from ).m_z;

			return rose / static_cast< float >( std::max( to - from, 1 ) );
		}

		// how high its feet were in the last packet up to a tick: between two packets the path already rises onto what it
		// steps on next.
		float stood_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const auto after = std::upper_bound( demo.m_moments.begin( ), demo.m_moments.end( ), tick,
			                                     []( std::int32_t wanted, const demos::demo_moment_t& one ) {
				                                     return wanted < one.m_tick;
			                                     } );

			return after == demo.m_moments.begin( ) ? place_at( demo, tick ).m_z : std::prev( after )->m_position.m_z;
		}

		// the moving part it steps onto on this step comes down to it, and is still more than a step over its feet. put into
		// the part's side, it would be crushed (Rat Maze).
		bool still_over( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
		                 const body_world_t& world ) noexcept {
			if( item.m_kind != body_item_kind_t::floor || item.m_tick != tick || !on_ground_at( demo, tick - 1 ) )
				return false;

			// shortcut: a brush that hangs on the part isn't swept, as only the part has its name; find those too when a run
			// steps onto one that comes down.
			const std::int32_t part = part_of( demo, item );

			if( part < 0 || rise_at( demo, item, tick + 1 ) > -lies_rise )
				return false;

			vector_t at = place_beside( demo, tick, world );
			at.m_z      = stood_at( demo, tick - 1 );

			const body_move_t move{ tick, at, at, body_lift, hull_half };

			return sweep_body( demo, move, world.m_gate_entities[ part ], world ).m_solid;
		}

		// a light bridge is in the way of the body from one place to another, or
		// a door or moving part.
		body_reason_t in_way( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
		                      const body_world_t& world ) noexcept {
			const body_move_t move{ tick, from, to, body_lift };
			const bool        walks = on_ground_at( demo, tick - 1 );

			if( sweep_body( demo, move, world.m_bridges, world ).m_blocked )
				return body_reason_t::bridge;

			for( const body_item_t& item : demo.m_items ) {
				if( still_over( demo, item, tick, world ) )
					return body_reason_t::door;

				if( item.m_kind != body_item_kind_t::gate )
					continue;

				// only while the recording had it as the partner went past it: before that it may push against it.
				const demos::gate_change_t& state = state_of( demo, item );

				if( state.m_tick > tick || ( item.m_state_end >= 0 && item.m_state_end <= tick ) )
					continue;

				// a door as far along as the run's is no more in its way than that one was. in the air it can't wait for it.
				const bool         door = state.m_kind == demos::gate_kind_t::door;
				const std::int32_t late = walks ? door_late : max_step;

				if( door && as_in_run( state, tick - state.m_tick, late, world ) )
					continue;

				if( sweep_body( demo, move, world.m_gate_entities[ item.m_gates[ 0 ] ], world ).m_blocked )
					return body_reason_t::door;

				if( door && walks_into( demo, item, move, world ) )
					return body_reason_t::door;
			}

			return body_reason_t::none;
		}
	}

	// -- a step --

	namespace {
		// a moving floor it lands on may come a few ticks later than the run's (Funnel Maze's ramp), and a bridge of its
		// own shot in the air as late as the shot may (Bridge Fling). any other bridge has to be there.
		bool just_lands( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick ) noexcept {
			if( item.m_kind != body_item_kind_t::floor || item.m_tick <= 0 || on_ground_at( demo, item.m_tick - 1 ) )
				return false;

			if( item.m_carrier < 0 )
				return tick < item.m_tick + max_step;

			// what it makes itself in the air is ignored at the jump.
			return item.m_verdict == body_verdict_t::ignored && item.m_trusted_until >= 0 &&
			       tick < item.m_trusted_until + outcome_late + max_step;
		}

		// the runner had yet to make it: it is trusted for it as at the jump.
		bool still_trusted( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
		                    const body_world_t& world ) noexcept {
			if( !world.m_trusts || item.m_kind == body_item_kind_t::trip || item.m_verdict != body_verdict_t::trusted )
				return false;

			// a floor it steps onto from another it can wait for on that one (Bridge Repulsion).
			if( item.m_kind == body_item_kind_t::floor && on_ground_at( demo, item.m_tick - 1 ) )
				return false;

			const std::int32_t now = tick - world.m_behind;

			return item.m_trusted_until > now &&
			       in_time( demo.m_runner_moments, now - 1, item.m_trusted_until, 1, world.m_runner );
		}
	}

	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		// is what it needs there?
		for( const body_item_t& item : demo.m_items ) {
			if( item.m_tick > tick )
				break;

			// a gate is only looked at before a jump: here its entities are in the way or not.
			if( item.m_until < tick || item.m_kind == body_item_kind_t::gate )
				continue;

			if( just_lands( demo, item, tick ) )
				continue;

			const body_reason_t reason = missing( demo, item, tick, world );

			if( reason != body_reason_t::none && !still_trusted( demo, item, tick, world ) )
				return reason;
		}

		// is something in its way?
		if( runner_blocks( demo, tick, world ) )
			return body_reason_t::runner;

		if( !can_sweep( demo, tick, world ) )
			return body_reason_t::none;

		const vector_t from = place_beside( demo, tick - 1, world );
		const vector_t to   = place_beside( demo, tick, world );

		return in_way( demo, tick, from, to, world );
	}

	// -- a jump --

	namespace {
		// the last tick of a flight, or of the track that ends in it.
		std::int32_t last_of( const replay_demo_t& demo, const flight_t& flight ) noexcept {
			return flight.m_landing < 0 ? last_tick( demo ) : flight.m_landing;
		}

		// the item goes through a portal that was moved during the flight, by a tick in it.
		bool pair_moved( const replay_demo_t& demo, const flight_t& flight, const body_item_t& item,
		                 std::int32_t done ) noexcept {
			for( const std::int32_t index : item.m_gates ) {
				if( index < 0 )
					continue;

				const demos::gate_t& gate = demo.m_gates[ static_cast< std::size_t >( index ) ];

				if( gate.m_kind == demos::gate_kind_t::portal && gate.m_close > flight.m_takeoff &&
				    gate.m_close <= done )
					return true;
			}

			return false;
		}

		// the need of a jump that goes through a portal the runner had moved by a tick
		// in it; null for none. what they made with the moved one can't be there before.
		const body_item_t* moved_by( const replay_demo_t& demo, const flight_t& flight, std::int32_t done ) noexcept {
			for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
				const body_item_t& item = demo.m_items[ index ];

				if( item.m_verdict != body_verdict_t::ignored && pair_moved( demo, flight, item, done ) )
					return &item;
			}

			return nullptr;
		}

		// the runner is past every place the run's had up to a tick, and has to come back to make what they made by it.
		bool past_making( const replay_demo_t& demo, std::int32_t tick, const player_state_t& runner ) noexcept {
			if( demo.m_runner_moments.empty( ) )
				return false;

			const std::int32_t first = std::max( demo.m_run_start, demo.m_runner_moments.front( ).m_tick );
			const std::int32_t last  = demo.m_runner_moments.back( ).m_tick;

			return !was_near( demo.m_runner_moments, first, tick, runner.m_position, ready_reach ) &&
			       was_near( demo.m_runner_moments, tick, last, runner.m_position, ready_reach );
		}

		// how many ticks late the runner may make what it needs: as many as the run had left, less what our game may take
		// for it. a moving part needs all of those to come. a few are always left (just_lands).
		std::int32_t most_late( const body_item_t& item, bool moving_part ) noexcept {
			const std::int32_t left  = item.m_tick - item.m_trusted_until;
			const std::int32_t spare = moving_part ? left : outcome_late;

			return std::max( left - spare, std::min( left, max_step ) );
		}

		// why it doesn't jump for one need of the flight.
		body_reason_t need_blocked( const replay_demo_t& demo, const flight_t& flight, const body_item_t& item,
		                            const body_world_t& world ) noexcept {
			if( item.m_verdict == body_verdict_t::ignored )
				return body_reason_t::none;

			const body_reason_t reason = missing( demo, item, item.m_tick, world );

			if( reason == body_reason_t::none )
				return body_reason_t::none;

			// a moving part on its way since as long as the run's will be there.
			// shortcut: ours is "moving" once away from where it started, so a part's second move isn't checked;
			// compare its places if a run falls there.
			const bool moving_part = item.m_kind == body_item_kind_t::floor && item.m_state >= 0;

			if( moving_part && as_in_run( state_of( demo, item ), item.m_state_age, max_step, world ) )
				return body_reason_t::none;

			if( item.m_verdict == body_verdict_t::required )
				return reason;

			// they made the one before it for this jump: they are at it, from wherever.
			const body_item_t* before = moved_by( demo, flight, item.m_trusted_until );

			if( before && before->m_verdict == body_verdict_t::trusted &&
			    missing( demo, *before, before->m_tick, world ) == body_reason_t::none )
				return body_reason_t::none;

			// are they in time to make it?
			const std::int32_t now    = flight.m_takeoff - world.m_behind;
			const std::int32_t slack  = most_late( item, moving_part );
			const bool         intime = in_time( demo.m_runner_moments, now, item.m_trusted_until, slack, world.m_runner );

			if( intime )
				return body_reason_t::none;

			// one who made it the first time isn't told to get in place, but what is missing now.
			return world.m_again && past_making( demo, item.m_trusted_until, world.m_runner ) ? reason : body_reason_t::ready;
		}

		// a bridge went as one of the partner's own portals did.
		bool ended_by_partner( const replay_demo_t& demo, const demos::bridge_box_t& bridge ) noexcept {
			for( const demos::gate_t& gate : demo.m_gates ) {
				const bool own = gate.m_owner == portal_owner( demo.m_robot );

				if( own && std::abs( gate.m_close - bridge.m_until ) <= outcome_late )
					return true;
			}

			return false;
		}

		// a light bridge is across the jump's way that the run's runner had ended by
		// then (their next shot, their death), and ours won't have.
		bool bridge_stays( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept {
			const std::int32_t last = last_of( demo, flight );
			const std::int32_t now  = flight.m_takeoff - world.m_behind;

			for( const demos::bridge_box_t& bridge : demo.m_bridges ) {
				if( bridge.m_until < 0 || ended_by_partner( demo, bridge ) )
					continue;

				const volume_t volume = volume_of_box( bridge.m_mins, bridge.m_maxs );

				for( std::int32_t tick = std::max( flight.m_takeoff + 1, bridge.m_until ); tick <= last; ++tick ) {
					const body_move_t move{ tick, place_at( demo, tick - 1 ), place_at( demo, tick ), body_lift };

					// is one of ours there where the run's was?
					if( !meets( volume, move.m_to ) || !can_sweep( demo, tick, world ) ||
					    !sweep_body( demo, move, world.m_bridges, world ).m_blocked )
						continue;

					// will they have ended it in time?
					if( bridge.m_until <= flight.m_takeoff ||
					    !in_time( demo.m_runner_moments, now, bridge.m_until, tick - bridge.m_until, world.m_runner ) )
						return true;

					break;
				}
			}

			return false;
		}

		// the runner stands still in a flight's way.
		bool runner_stands_in( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept {
			const player_state_t& runner = world.m_runner;

			// one who moves will have moved on.
			if( !world.m_players_collide || !runner.m_grounded || apart( runner.m_velocity, { } ) >= standing_speed )
				return false;

			// and one who stood there in the run too was in nobody's way.
			if( was_near( demo.m_runner_moments, flight.m_takeoff, flight.m_takeoff, runner.m_position, loiter_reach ) )
				return false;

			const std::int32_t last = last_of( demo, flight );

			for( std::int32_t tick = flight.m_takeoff + 1; tick <= last; ++tick ) {
				if( apart( place_at( demo, tick ), runner.m_position ) <= ready_reach &&
				    runner_blocks( demo, tick, world ) )
					return true;
			}

			return false;
		}
	}

	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight,
	                              const body_world_t& world ) noexcept {
		for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
			const body_reason_t reason = need_blocked( demo, flight, demo.m_items[ index ], world );

			if( reason != body_reason_t::none )
				return reason;
		}

		if( bridge_stays( demo, flight, world ) )
			return body_reason_t::bridge;

		return runner_stands_in( demo, flight, world ) ? body_reason_t::runner : body_reason_t::none;
	}

	// -- what it does --

	body_step_t next_step( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		if( tick < 0 || tick >= last_tick( demo ) )
			return { body_choice_t::go, body_reason_t::none };

		const bool    grounded = on_ground_at( demo, tick );
		body_reason_t reason   = step_blocked( demo, tick + 1, world );

		// does it jump there? then the whole flight has to be free. what is missing for it comes before the runner in its
		// way: without that it couldn't go if they made room either.
		const bool goes = reason == body_reason_t::none || reason == body_reason_t::runner;

		if( goes && grounded && !on_ground_at( demo, tick + 1 ) ) {
			const auto flight =
			    std::lower_bound( demo.m_flights.begin( ), demo.m_flights.end( ), tick,
			                      []( const flight_t& one, std::int32_t wanted ) { return one.m_takeoff < wanted; } );
			const bool jumps = flight != demo.m_flights.end( ) && flight->m_takeoff == tick;

			const body_reason_t blocked = jumps ? flight_blocked( demo, *flight, world ) : body_reason_t::none;

			if( blocked != body_reason_t::none )
				reason = blocked;
		}

		if( reason == body_reason_t::none )
			return { body_choice_t::go, reason };

		return { grounded ? body_choice_t::stand : body_choice_t::release, reason };
	}

	namespace {
		// every item of a kind around a tick is there; one counts for late ticks after its last.
		bool all_there( const replay_demo_t& demo, body_item_kind_t kind, std::int32_t tick, std::int32_t late,
		                const body_world_t& world ) noexcept {
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_kind != kind || item.m_tick > tick || item.m_until + late < tick )
					continue;

				if( missing( demo, item, tick, world ) != body_reason_t::none )
					return false;
			}

			return true;
		}
	}

	bool floor_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		if( !on_ground_at( demo, tick ) )
			return true;

		if( rests_at( demo, tick ) )
			return all_there( demo, body_item_kind_t::funnel, tick, 0, world ) ||
			       step_blocked( demo, tick + 1, world ) == body_reason_t::none;

		return all_there( demo, body_item_kind_t::floor, tick, max_step, world );
	}

	loose_body_t moved_on( const loose_body_t& before, const player_state_t& player ) noexcept {
		const bool lay = before.m_grounded && player.m_grounded;

		return { player.m_position, player.m_grounded, lay, lay ? player.m_position.m_z - before.m_at.m_z : 0.0f };
	}

	namespace {
		// the moving part its run stands on at a tick, as long as floor_there asks for it; null for none.
		const body_item_t* ride_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_kind == body_item_kind_t::floor && item.m_state >= 0 && item.m_tick <= tick &&
				    tick <= item.m_until + max_step )
					return &item;
			}

			return nullptr;
		}

		bool moves( float rise ) noexcept {
			return std::fabs( rise ) >= lies_rise;
		}

		// the nearest place of the rest of the flight; for one on the ground only where that lands.
		std::int32_t nearest_flying( const replay_demo_t& demo, std::int32_t tick, std::int32_t last,
		                             const loose_body_t& body ) noexcept {
			std::int32_t best{ none };
			float        nearest{ jump_reach };

			for( ; tick >= 0 && tick <= last; ++tick ) {
				if( on_ground_at( demo, tick ) && !rests_at( demo, tick ) )
					break;

				const std::int32_t on = body.m_grounded ? tick + 1 : tick;

				if( body.m_grounded && ( on > last || !on_ground_at( demo, on ) ) )
					continue;

				const vector_t place = place_at( demo, on );
				const float    away  = apart( body.m_at, place );

				if( away > nearest || ( body.m_grounded && std::fabs( body.m_at.m_z - place.m_z ) > floor_under ) )
					continue;

				best    = on;
				nearest = away;
			}

			return best;
		}

		// the nearest place of its ride on a moving part, once ours has taken it as high as the run's was there, and not on
		// one that has to turn first.
		std::int32_t nearest_riding( const replay_demo_t& demo, std::int32_t tick, std::int32_t last,
		                             const loose_body_t& body ) noexcept {
			const float  within = std::max( std::fabs( body.m_rise ), 1.0f );
			std::int32_t best{ none };
			float        nearest{ jump_reach };

			for( const body_item_t* ride = ride_at( demo, tick ); ride && tick <= last; ride = ride_at( demo, ++tick ) ) {
				const vector_t place = place_at( demo, tick );
				const float    away  = apart( body.m_at, place );
				const float    rises = rise_at( demo, *ride, tick );
				const bool     turns = moves( rises ) && moves( body.m_rise ) && ( rises > 0.0f ) != ( body.m_rise > 0.0f );

				if( turns || away > nearest || std::fabs( body.m_at.m_z - place.m_z ) > within )
					continue;

				best    = tick;
				nearest = away;
			}

			return best;
		}
	}

	std::int32_t takes_up( const replay_demo_t& demo, std::int32_t tick, std::int32_t last, const loose_body_t& body,
	                       const body_world_t& world ) noexcept {
		last = std::min( last, last_tick( demo ) );

		// where does it land?
		std::int32_t lands = tick;

		while( lands <= last && !on_ground_at( demo, lands ) )
			++lands;

		// about there will do, but not while a lift only takes it past that.
		const bool   carried = moves( body.m_rise ) && ride_at( demo, lands );
		std::int32_t best    = carried ? none : nearest_flying( demo, tick, last, body );

		if( best < 0 && body.m_lay )
			best = nearest_riding( demo, lands, last, body );

		if( best < 0 )
			return none;

		// is the step after it free? back on its path, not beside it.
		body_world_t on_path = world;
		on_path.m_aside_tick = none;

		if( next_step( demo, best, on_path ).m_choice != body_choice_t::go )
			return none;

		// and the way there?
		const vector_t    to = place_at( demo, best );
		const body_move_t move{ best, body.m_at, to, 0.0f };
		const way_t       way = sweep_body( demo, move, { &world.m_runner_entity, 1 }, world );

		if( way.m_blocked || way.m_solid )
			return none;

		return in_way( demo, best, body.m_at, to, world ) == body_reason_t::none ? best : none;
	}

	const char* body_reason_name( body_reason_t reason ) noexcept {
		switch( reason ) {
		case body_reason_t::none:
			break;
		case body_reason_t::portals:
			return "portals";
		case body_reason_t::runner:
			return "runner";
		case body_reason_t::door:
			return "door";
		case body_reason_t::bridge:
			return "bridge";
		case body_reason_t::floor:
			return "floor";
		case body_reason_t::funnel:
			return "funnel";
		case body_reason_t::ready:
			return "ready";
		case body_reason_t::keep:
			return "keep";
		case body_reason_t::sync:
			return "sync";
		case body_reason_t::object:
			return "object";
		case body_reason_t::aside:
			return "aside";
		case body_reason_t::back:
			return "comes back";
		}

		return "none";
	}
}
