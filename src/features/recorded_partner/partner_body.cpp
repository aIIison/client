#include "partner_body.h"

#include "console.h"
#include "partner_links.h"
#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

// docs/partner-body-plan.md, Rules 1 and 3.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::int32_t none{ -1 };
		constexpr float        ticks_per_second{ 60.0f };

		vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			path_t path{ };
			path_at( demo.m_moments, tick, path );
			return path.m_position;
		}

		bool open_at( const demos::gate_t& gate, std::int32_t tick ) noexcept {
			return gate.m_open <= tick && ( gate.m_close < 0 || gate.m_close > tick );
		}

		// the other robot's player.
		std::int32_t other_player( const replay_demo_t& demo ) noexcept {
			return 3 - portal_owner( demo.m_robot );
		}

		// ---- what the recording needed (the loader thread) ------------------------------

		body_item_t make( body_item_kind_t kind, std::int32_t first, std::int32_t last ) noexcept {
			body_item_t item{ };
			item.m_kind  = kind;
			item.m_tick  = first;
			item.m_until = last;
			return item;
		}

		// the recorded pair of a trip from one moment to the next: the robot's
		// whose portals are nearest to them.
		void find_pair( const std::vector< demos::gate_t >& gates, const demos::demo_moment_t& from, const demos::demo_moment_t& to, body_item_t& item ) noexcept {
			float best = ( std::numeric_limits< float >::max )( );
			for( const std::int32_t owner : { 1, 2 } ) {
				const demos::gate_t* entry = portal_near( gates, owner, from.m_tick, from.m_position );
				const demos::gate_t* exit  = portal_near( gates, owner, from.m_tick, to.m_position );
				if( !entry || !exit || entry == exit )
					continue;
				const float away = apart( entry->m_position, from.m_position ) + apart( exit->m_position, to.m_position );
				if( away >= best )
					continue;
				best              = away;
				item.m_gates[ 0 ] = static_cast< std::int32_t >( entry - gates.data( ) );
				item.m_gates[ 1 ] = static_cast< std::int32_t >( exit - gates.data( ) );
			}
		}

		// the partner's portal trips, on the step its path jumps on (path_at's
		// middle of the two moments). from the moments, not m_trips: those come
		// a packet later and count the other robot's too.
		void trip_items( const replay_demo_t& demo, std::vector< body_item_t >& out ) {
			for( std::size_t index = 1; index < demo.m_moments.size( ); ++index ) {
				const demos::demo_moment_t& from = demo.m_moments[ index - 1 ];
				const demos::demo_moment_t& to   = demo.m_moments[ index ];
				path_t                      path{ };
				if( from.m_tick >= to.m_tick || !path_at( demo.m_moments, from.m_tick, path ) || !path.m_portal )
					continue;
				const std::int32_t tick = from.m_tick + ( to.m_tick - from.m_tick + 1 ) / 2;
				body_item_t        item = make( body_item_kind_t::trip, tick, tick );
				find_pair( demo.m_gates, from, to, item );
				if( item.m_gates[ 0 ] < 0 )
					console_detail( "[p2sr] recorded partner: its jump at run tick %d isn't checked: the recording has no portals there\n", tick );
				out.push_back( item );
			}
		}

		// the linked pair whose portal the partner is in at a tick, the near one
		// first: within portal_zone of it, it may stand on what is at the other.
		void pair_at( const replay_demo_t& demo, std::int32_t tick, std::int32_t ( &pair )[ 2 ] ) noexcept {
			const vector_t at   = place_at( demo, tick );
			float          best = portal_zone;
			pair[ 0 ] = pair[ 1 ] = none;
			for( std::int32_t owner = 1; owner <= 2; ++owner ) {
				const demos::gate_t* near  = portal_near( demo.m_gates, owner, tick, at );
				const demos::gate_t* other = near && apart( near->m_position, at ) <= best ? paired( demo.m_gates, *near, tick ) : nullptr;
				if( !other )
					continue;
				best      = apart( near->m_position, at );
				pair[ 0 ] = static_cast< std::int32_t >( near - demo.m_gates.data( ) );
				pair[ 1 ] = static_cast< std::int32_t >( other - demo.m_gates.data( ) );
			}
		}

		// the partner's use of a bridge or a funnel at a tick, in m_carriers;
		// -1 for none.
		std::int32_t carrier_at( const replay_demo_t& demo, demos::carrier_kind_t kind, std::int32_t tick ) noexcept {
			for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
				const demos::carrier_use_t& use = demo.m_carriers[ index ];
				if( use.m_player == portal_owner( demo.m_robot ) && use.m_kind == kind && use.m_tick <= tick && ( use.m_until < 0 || use.m_until > tick ) )
					return static_cast< std::int32_t >( index );
			}
			return none;
		}

		// when something was made, and by the partner itself.
		struct made_t {
			bool         m_known;
			std::int32_t m_tick;
			bool         m_own;
		};

		// a stretch's: the pair it came out of, as it stood then, and its
		// projector switched on (one that never changed was on from the start).
		made_t carrier_made( const replay_demo_t& demo, const demos::carrier_use_t& use ) noexcept {
			made_t               made{ true, ( std::numeric_limits< std::int32_t >::min )( ), false };
			const demos::gate_t* source = nullptr;
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::portal && gate.m_entity == use.m_source && open_at( gate, use.m_tick ) )
					source = &gate;
			}
			if( use.m_source >= 0 && !source )
				return { };
			for( const demos::gate_t& gate : demo.m_gates ) {
				const bool pair = source && gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == source->m_owner;
				if( !open_at( gate, use.m_tick ) || gate.m_open <= made.m_tick || ( !pair && ( gate.m_kind != demos::gate_kind_t::projector || gate.m_entity != use.m_projector ) ) )
					continue;
				made.m_tick = gate.m_open;
				made.m_own  = pair && gate.m_owner == portal_owner( demo.m_robot );
			}
			return made;
		}

		// the plan's table: made before the takeoff, the run's partner saw it;
		// after it, it trusted the runner for it, unless it made it itself.
		body_verdict_t verdict_of( const made_t& made, std::int32_t takeoff, body_item_t& item ) noexcept {
			if( !made.m_known )
				return body_verdict_t::ignored;
			item.m_trusted_until = made.m_tick;
			if( made.m_tick <= takeoff )
				return body_verdict_t::required;
			return made.m_own ? body_verdict_t::ignored : body_verdict_t::trusted;
		}

		body_verdict_t verdict_of( const replay_demo_t& demo, body_item_t& item, std::int32_t takeoff, const demos::robot_track_t* runner ) noexcept {
			const bool of_pair = item.m_kind == body_item_kind_t::trip || ( item.m_kind == body_item_kind_t::floor && item.m_gates[ 0 ] >= 0 );
			switch( of_pair ? body_item_kind_t::trip : item.m_kind ) {
			case body_item_kind_t::trip: {
				if( item.m_gates[ 0 ] < 0 )
					return body_verdict_t::ignored;
				const demos::gate_t& entry = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
				const demos::gate_t& exit  = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
				return verdict_of( { true, std::max( entry.m_open, exit.m_open ), entry.m_owner == portal_owner( demo.m_robot ) }, takeoff, item );
			}
			case body_item_kind_t::funnel:
			case body_item_kind_t::floor: {
				if( item.m_carrier >= 0 )
					return verdict_of( carrier_made( demo, demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ] ), takeoff, item );
				// on the runner: required when they stood there already.
				if( !item.m_on_runner || !runner )
					return body_verdict_t::ignored;
				item.m_trusted_until                = item.m_tick;
				const demos::track_moment_t* before = moment_at( runner->m_moments, takeoff );
				const demos::track_moment_t* under  = moment_at( runner->m_moments, item.m_tick );
				if( !before || !under )
					return body_verdict_t::ignored;
				return apart( before->m_position, under->m_position ) <= loiter_reach ? body_verdict_t::required : body_verdict_t::trusted;
			}
			case body_item_kind_t::gate:
				return demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick <= takeoff ? body_verdict_t::required : body_verdict_t::ignored;
			}
			return body_verdict_t::ignored;
		}

		// the state a door or moving part was in at the item's tick: the change
		// that began it and the tick of the next other one. a door's animation
		// says more than its rate, which only counts until it has one. a door
		// already around the partner as it changed (open idle after opening)
		// let it in before: across is the axes the step passes its middle on.
		void find_state( const replay_demo_t& demo, const demos::gate_t& gate, bool across_x, bool across_y, body_item_t& item ) {
			const std::vector< demos::gate_change_t >& changes = demo.m_gate_changes;
			std::vector< std::int32_t >                states;
			const auto                                 inside = [ & ]( std::int32_t tick ) {
                path_t path{ };
                return path_at( demo.m_moments, tick, path ) && ( ( across_x && std::fabs( path.m_position.m_x - gate.m_position.m_x ) <= hull_half ) ||
                                                                  ( across_y && std::fabs( path.m_position.m_y - gate.m_position.m_y ) <= hull_half ) );
			};
			bool animated{ };
			for( std::size_t index = 0; index < changes.size( ); ++index ) {
				const demos::gate_change_t& change = changes[ index ];
				if( change.m_kind != gate.m_kind || !names_part( gate, change.m_name ) || ( animated && change.m_prop == demos::gate_prop_t::playback_rate ) )
					continue;
				if( item.m_state >= 0 ) {
					const demos::gate_change_t& state = changes[ static_cast< std::size_t >( item.m_state ) ];
					if( state.m_prop == change.m_prop && state.m_value == change.m_value )
						continue;
				}
				if( change.m_tick > item.m_tick ) {
					item.m_state_end = change.m_tick;
					break;
				}
				item.m_state = static_cast< std::int32_t >( index );
				states.push_back( item.m_state );
				animated = change.m_prop == demos::gate_prop_t::sequence;
			}
			while( states.size( ) > 1 && inside( changes[ static_cast< std::size_t >( states.back( ) ) ].m_tick ) )
				states.pop_back( );
			if( !states.empty( ) )
				item.m_state = states.back( );
		}

		// the doors and moving parts the partner went past: on a step near one
		// (meets) it passes its middle, along either axis. which of its states
		// let it through only this says: a gate's m_open and m_close take turns
		// with the changes, so an airlock door first seen as it is shut counts as
		// open until it opens.
		void gate_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& out ) {
			for( std::size_t index = 0; index < demo.m_gates.size( ); ++index ) {
				const demos::gate_t& gate = demo.m_gates[ index ];
				const auto           same = [ & ]( const demos::gate_t& one ) {
                    return one.m_kind == gate.m_kind && std::strcmp( one.m_name, gate.m_name ) == 0;
				};
				// one opening of each is enough: its states are its changes'.
				if( ( gate.m_kind != demos::gate_kind_t::door && gate.m_kind != demos::gate_kind_t::mover ) ||
				    std::any_of( demo.m_gates.data( ), &gate, same ) )
					continue;
				const vector_t& middle = gate.m_position;
				path_t          from{ }, to{ };
				path_at( demo.m_moments, 0, to );
				for( std::int32_t tick = 1; tick <= last; ++tick ) {
					from = to;
					path_at( demo.m_moments, tick, to );
					const bool across_x = ( from.m_position.m_x < middle.m_x ) != ( to.m_position.m_x < middle.m_x );
					const bool across_y = ( from.m_position.m_y < middle.m_y ) != ( to.m_position.m_y < middle.m_y );
					if( ( !across_x && !across_y ) || from.m_portal || !meets( { false, { }, { }, middle }, to.m_position ) )
						continue;
					body_item_t item  = make( body_item_kind_t::gate, tick, tick );
					item.m_gates[ 0 ] = static_cast< std::int32_t >( index );
					find_state( demo, gate, across_x, across_y, item );
					if( item.m_state >= 0 )
						out.push_back( item );
				}
			}
		}

		// ---- our game (every server tick) ----------------------------------------------------

		// the body on a step of the track, against some entities: lifted over
		// steps and floors, narrower than the player for the track's own error.
		// what it starts in never holds it, nor hides the others. solid: it
		// starts in one of them.
		struct way_t {
			bool m_blocked;
			bool m_solid;
		};
		way_t sweep_body( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to, float lift, const body_entities_t& entities,
		                  const body_world_t& world ) noexcept {
			const demos::runner_state_t* state = demos::runner_at( demo.m_runner_states, tick );
			const vector_t               mins{ -body_half, -body_half, lift }, maxs{ body_half, body_half, state && state->m_ducked ? body_top_ducked : body_top };
			const auto                   meets = [ & ]( const std::int32_t* only, std::size_t count ) -> way_t {
                sweep_t hit{ };
                if( count == 0 || !world.m_sweep( world.m_context, from, to, mins, maxs, only, count, none, hit ) )
                    return { };
                return { hit.m_hit && !hit.m_start_solid, hit.m_start_solid };
			};
			way_t way = meets( entities.m_indices, entities.m_count );
			for( std::size_t index = 0; way.m_solid && !way.m_blocked && entities.m_count > 1 && index < entities.m_count; ++index )
				way.m_blocked = meets( entities.m_indices + index, 1 ).m_blocked;
			return way;
		}

		// a door or moving part lets the partner by: ours is as the run's was (a
		// door's rate of 0 is said of a shut one too), or not in its way at all.
		// one it lands on must have come.
		bool lets_by( const replay_demo_t& demo, const body_item_t& item, const body_world_t& world ) noexcept {
			const demos::gate_change_t& state = demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];
			const bool                  says  = state.m_prop != demos::gate_prop_t::playback_rate || state.m_value != 0;
			if( says && world.m_gate_open( world.m_context, state ) )
				return true;
			if( state.m_kind == demos::gate_kind_t::mover && item.m_landing )
				return false;
			const way_t way = sweep_body( demo, item.m_tick, place_at( demo, item.m_tick - 1 ), place_at( demo, item.m_tick ), body_lift,
			                              world.m_gate_entities[ item.m_gates[ 0 ] ], world );
			return !way.m_blocked && !way.m_solid;
		}

		// what an item needs on its first step isn't there now; a floor, on the
		// step to a tick.
		body_reason_t missing( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick, const body_world_t& world ) noexcept {
			bool          there{ true };
			body_reason_t reason{ body_reason_t::none };
			switch( item.m_kind ) {
			case body_item_kind_t::trip:
				reason = body_reason_t::portals;
				there  = item.m_gates[ 0 ] < 0 || world.m_pair_serves( world.m_context, demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ],
				                                                       demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ] );
				break;
			case body_item_kind_t::funnel:
				reason = body_reason_t::funnel;
				there  = item.m_carrier < 0 || world.m_carrier_serves( world.m_context, demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ] );
				break;
			case body_item_kind_t::floor: {
				// the player's whole width: its last unit on an edge holds it. that
				// wide it can start in a wall it stands at, which says nothing.
				const vector_t feet = place_at( demo, tick );
				const vector_t from{ feet.m_x, feet.m_y, feet.m_z + floor_reach }, to{ feet.m_x, feet.m_y, feet.m_z - floor_reach };
				sweep_t        hit{ };
				reason = body_reason_t::floor;
				for( const float half : { hull_half, body_half } ) {
					there = !world.m_sweep( world.m_context, from, to, { -half, -half, 0.0f }, { half, half, 1.0f }, nullptr, 0, portal_owner( demo.m_robot ), hit ) || hit.m_hit ||
					        hit.m_start_solid;
					if( !hit.m_start_solid )
						break;
				}
				there = there || ( item.m_gates[ 0 ] >= 0 && world.m_pair_serves( world.m_context, demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ],
				                                                                  demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ] ) );
				break;
			}
			case body_item_kind_t::gate:
				reason = body_reason_t::door;
				there  = lets_by( demo, item, world );
				break;
			}
			return there ? body_reason_t::none : reason;
		}

		// a light bridge is in the way of the body from one place to another, or
		// a door or moving part while the recording had it as the partner went
		// past it (before that it may push against it).
		body_reason_t in_way( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to, const body_world_t& world ) noexcept {
			if( sweep_body( demo, tick, from, to, body_lift, world.m_bridges, world ).m_blocked )
				return body_reason_t::bridge;
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_kind == body_item_kind_t::gate && demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick <= tick &&
				    ( item.m_state_end < 0 || item.m_state_end > tick ) &&
				    sweep_body( demo, tick, from, to, body_lift, world.m_gate_entities[ item.m_gates[ 0 ] ], world ).m_blocked )
					return body_reason_t::door;
			}
			return body_reason_t::none;
		}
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
		}
		return "none";
	}

	bool names_part( const demos::gate_t& gate, const char* name ) noexcept {
		const std::size_t length = std::strlen( gate.m_name );
		return std::strncmp( name, gate.m_name, length ) == 0 &&
		       ( !name[ length ] || ( gate.m_kind == demos::gate_kind_t::door && std::strrchr( name, '-' ) == name + length ) );
	}

	bool was_near( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t to, const vector_t& place, float reach ) noexcept {
		const demos::track_moment_t* one = moment_at( moments, from );
		if( !one )
			return false;
		const demos::track_moment_t* end = moments.data( ) + moments.size( );
		for( ; one != end && one->m_tick <= to; ++one ) {
			if( apart( one->m_position, place ) <= reach )
				return true;
		}
		return false;
	}

	void on_ground_ticks( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, std::vector< bool >& out ) {
		out.clear( );
		if( moments.empty( ) || moments.back( ).m_tick < 0 )
			return;
		out.resize( static_cast< std::size_t >( moments.back( ).m_tick ) + 1 );
		const std::int32_t start = std::max( moments.front( ).m_tick, 0 );
		const auto         left  = [ & ]( std::int32_t tick ) {
            path_t before{ }, now{ };
            path_at( moments, tick - 1, before );
            path_at( moments, tick, now );
            return before.m_portal || std::fabs( now.m_position.m_z - before.m_position.m_z ) * static_cast< float >( ticks_per_second ) > standing_speed;
		};
		std::int32_t first = none;
		for( std::int32_t tick = start; tick <= moments.back( ).m_tick; ++tick ) {
			if( demos::ground_at( track, tick ) != -1 ) {
				out[ static_cast< std::size_t >( tick ) ] = true;
				first                                     = first == none ? tick : first;
				continue;
			}
			if( first == none )
				continue;
			std::int32_t last = tick - 1;
			for( ; last >= first && last >= tick - max_step && left( last ); --last )
				out[ static_cast< std::size_t >( last ) ] = false;
			if( last < first ) {
				path_t       path{ };
				std::int32_t lowest = tick - 1;
				float        height = std::numeric_limits< float >::max( );
				for( std::int32_t at = std::max( first - max_step, start ); at < tick; ++at ) {
					path_at( moments, at, path );
					if( path.m_position.m_z < height ) {
						height = path.m_position.m_z;
						lowest = at;
					}
				}
				out[ static_cast< std::size_t >( lowest ) ] = true;
			}
			first = none;
		}
	}

	void flights_from( const std::vector< bool >& on_ground, std::vector< flight_t >& out ) {
		out.clear( );
		for( std::size_t tick = 1; tick < on_ground.size( ); ++tick ) {
			if( on_ground[ tick - 1 ] && !on_ground[ tick ] )
				out.push_back( { static_cast< std::int32_t >( tick ) - 1, none, 0, 0 } );
			else if( !on_ground[ tick - 1 ] && on_ground[ tick ] && !out.empty( ) )
				out.back( ).m_landing = static_cast< std::int32_t >( tick );
		}
	}

	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner ) {
		std::vector< body_item_t >& items = demo.m_items;
		items.clear( );
		demo.m_runner_moments.clear( );
		if( runner )
			demo.m_runner_moments = runner->m_moments;
		on_ground_ticks( demo.m_moments, partner, demo.m_on_ground );
		flights_from( demo.m_on_ground, demo.m_flights );
		const std::int32_t last = static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;

		trip_items( demo, items );
		gate_items( demo, last, items );
		// the floors: one item for each stretch on the same one. what it stood on
		// is only as new as the demo's last packet, so its last ticks may
		// already be on the next.
		std::size_t  floor{ };
		std::int32_t under{ };
		std::int32_t through{ none };
		for( std::int32_t tick = 0; tick <= last; ++tick ) {
			const std::int32_t ground = demo.m_on_ground[ static_cast< std::size_t >( tick ) ] ? demos::ground_at( partner, tick ) : 0;
			std::int32_t       pair[ 2 ]{ none, none };
			if( ground > 0 )
				pair_at( demo, tick, pair );
			if( ground > 0 && ( ground != under || pair[ 0 ] != through ) ) {
				floor = items.size( );
				items.push_back( make( body_item_kind_t::floor, tick, tick ) );
				std::copy( std::begin( pair ), std::end( pair ), std::begin( items.back( ).m_gates ) );
				items.back( ).m_carrier   = carrier_at( demo, demos::carrier_kind_t::bridge, tick );
				items.back( ).m_on_runner = ground == other_player( demo );
			}
			if( ground > 0 )
				items[ floor ].m_until = std::max( items[ floor ].m_tick, tick - max_step );
			under   = ground;
			through = pair[ 0 ];
		}
		for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
			const demos::carrier_use_t& use = demo.m_carriers[ index ];
			if( use.m_player != portal_owner( demo.m_robot ) || use.m_kind != demos::carrier_kind_t::funnel )
				continue;
			items.push_back( make( body_item_kind_t::funnel, use.m_tick, use.m_until < 0 ? last : use.m_until - 1 ) );
			if( carrier_made( demo, use ).m_known )
				items.back( ).m_carrier = static_cast< std::int32_t >( index );
			else
				console_detail( "[p2sr] recorded partner: its funnel at run tick %d isn't checked: the recording hasn't its portal\n", use.m_tick );
		}
		std::stable_sort( items.begin( ), items.end( ), []( const body_item_t& left, const body_item_t& right ) {
			return left.m_tick < right.m_tick;
		} );

		for( flight_t& flight : demo.m_flights ) {
			const auto from = [ & ]( std::int32_t tick ) {
				return static_cast< std::size_t >( std::find_if( items.begin( ), items.end( ), [ & ]( const body_item_t& item ) {
					                                   return item.m_tick >= tick;
				                                   } ) -
				                                   items.begin( ) );
			};
			const demos::track_moment_t* there = runner ? moment_at( runner->m_moments, flight.m_takeoff ) : nullptr;
			flight.m_first_item                = from( flight.m_takeoff + 1 );
			flight.m_item_count                = from( ( flight.m_landing < 0 ? last : flight.m_landing ) + 1 ) - flight.m_first_item;
			for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
				body_item_t& item = items[ index ];
				item.m_verdict    = verdict_of( demo, item, flight.m_takeoff, runner );
				if( item.m_kind == body_item_kind_t::gate && flight.m_landing >= 0 )
					item.m_landing = demos::ground_at( partner, flight.m_landing ) == demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_entity;
				if( item.m_verdict != body_verdict_t::trusted || there )
					continue;
				item.m_verdict = body_verdict_t::ignored;
				console_detail( "[p2sr] recorded partner: what it needs at run tick %d isn't checked: the recording hasn't the runner at %d\n", item.m_tick, flight.m_takeoff );
			}
		}
	}

	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t from = place_at( demo, tick - 1 ), to = place_at( demo, tick );
		bool           trips{ }, on_runner{ };
		for( const body_item_t& item : demo.m_items ) {
			if( item.m_tick > tick )
				break;
			// a gate is only looked at before a jump: here its entities are in the way or not.
			if( item.m_until < tick || item.m_kind == body_item_kind_t::gate )
				continue;
			const body_reason_t reason = missing( demo, item, tick, world );
			if( reason != body_reason_t::none )
				return reason;
			trips |= item.m_kind == body_item_kind_t::trip;
			on_runner |= item.m_on_runner;
		}
		// the runner is asked about near a portal too: only what the portal is
		// on can't be swept there. they have no step to climb, so down to its
		// feet, unless the run's partner stood on them. out of a portal it is
		// there at once; else an overlap ends by the partner going on.
		if( world.m_players_collide ) {
			const way_t way = sweep_body( demo, tick, trips ? to : from, to, on_runner ? body_lift : 0.0f, { &world.m_runner_entity, 1 }, world );
			if( way.m_blocked || ( trips && way.m_solid ) )
				return body_reason_t::runner;
		}
		if( trips || world.m_portal_near( world.m_context, from, portal_zone ) || world.m_portal_near( world.m_context, to, portal_zone ) )
			return body_reason_t::none;
		return in_way( demo, tick, from, to, world );
	}

	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept {
		for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
			const body_item_t& item = demo.m_items[ index ];
			if( item.m_verdict == body_verdict_t::ignored )
				continue;
			const body_reason_t reason = missing( demo, item, item.m_tick, world );
			if( reason == body_reason_t::none )
				continue;
			if( item.m_verdict == body_verdict_t::required )
				return reason;
			if( !world.m_runner.m_known || !was_near( demo.m_runner_moments, flight.m_takeoff, item.m_trusted_until, world.m_runner.m_position, ready_reach ) )
				return body_reason_t::ready;
		}
		return body_reason_t::none;
	}

	body_step_t next_step( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		if( tick < 0 || static_cast< std::size_t >( tick ) + 1 >= demo.m_on_ground.size( ) )
			return { body_choice_t::go, body_reason_t::none };
		const bool    grounded = demo.m_on_ground[ static_cast< std::size_t >( tick ) ];
		body_reason_t reason   = step_blocked( demo, tick + 1, world );
		if( reason == body_reason_t::none && grounded && !demo.m_on_ground[ static_cast< std::size_t >( tick ) + 1 ] ) {
			const auto flight = std::lower_bound( demo.m_flights.begin( ), demo.m_flights.end( ), tick, []( const flight_t& one, std::int32_t wanted ) {
				return one.m_takeoff < wanted;
			} );
			if( flight != demo.m_flights.end( ) && flight->m_takeoff == tick )
				reason = flight_blocked( demo, *flight, world );
		}
		if( reason == body_reason_t::none )
			return { body_choice_t::go, reason };
		return { grounded ? body_choice_t::stand : body_choice_t::release, reason };
	}
}
