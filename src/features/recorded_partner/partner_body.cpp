#include "partner_body.h"

#include "console.h"
#include "partner_links.h"
#include "replay.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

// docs/partner-body-plan.md, Rules 1 and 3.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::int32_t none{ -1 };

		vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			path_t path{ };
			path_at( demo.m_moments, tick, path );
			return path.m_position;
		}

		bool open_at( const demos::gate_t& gate, std::int32_t tick ) noexcept {
			return gate.m_open <= tick && ( gate.m_close < 0 || gate.m_close > tick );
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
		body_verdict_t verdict_of( const made_t& made, std::int32_t takeoff ) noexcept {
			if( !made.m_known )
				return body_verdict_t::ignored;
			if( made.m_tick <= takeoff )
				return body_verdict_t::required;
			return made.m_own ? body_verdict_t::ignored : body_verdict_t::trusted;
		}

		body_verdict_t verdict_of( const replay_demo_t& demo, const body_item_t& item, std::int32_t takeoff, const demos::robot_track_t& partner,
		                           const demos::robot_track_t* runner ) noexcept {
			switch( item.m_kind ) {
			case body_item_kind_t::trip: {
				if( item.m_gates[ 0 ] < 0 )
					return body_verdict_t::ignored;
				const demos::gate_t& entry = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
				const demos::gate_t& exit  = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
				return verdict_of( { true, std::max( entry.m_open, exit.m_open ), entry.m_owner == portal_owner( demo.m_robot ) }, takeoff );
			}
			case body_item_kind_t::funnel:
			case body_item_kind_t::floor: {
				if( item.m_carrier >= 0 )
					return verdict_of( carrier_made( demo, demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ] ), takeoff );
				// on the runner: required when they stood there already.
				if( item.m_kind != body_item_kind_t::floor || !runner || demos::ground_at( partner, item.m_tick ) != portal_owner( runner->m_robot ) )
					return body_verdict_t::ignored;
				const demos::track_moment_t* before = moment_at( runner->m_moments, takeoff );
				const demos::track_moment_t* under  = moment_at( runner->m_moments, item.m_tick );
				if( !before || !under )
					return body_verdict_t::ignored;
				return apart( before->m_position, under->m_position ) <= loiter_reach ? body_verdict_t::required : body_verdict_t::trusted;
			}
			case body_item_kind_t::gel:
				return body_verdict_t::required;
			case body_item_kind_t::gate:
				return demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick <= takeoff ? body_verdict_t::required : body_verdict_t::ignored;
			}
			return body_verdict_t::ignored;
		}

		// the change is of the door or moving part: its name, or a door's part
		// (gates_from: the name up to its last '-').
		bool change_of( const demos::gate_change_t& change, const demos::gate_t& gate ) noexcept {
			const std::size_t length = std::strlen( gate.m_name );
			return change.m_kind == gate.m_kind && std::strncmp( change.m_name, gate.m_name, length ) == 0 &&
			       ( !change.m_name[ length ] || ( gate.m_kind == demos::gate_kind_t::door && std::strrchr( change.m_name, '-' ) == change.m_name + length ) );
		}

		// the state a door or moving part was in at the item's tick: the change
		// that began it and the tick of the next other one. a door's animation
		// says more than its rate, which only counts until it has one.
		void find_state( const std::vector< demos::gate_change_t >& changes, const demos::gate_t& gate, body_item_t& item ) noexcept {
			bool animated{ };
			for( std::size_t index = 0; index < changes.size( ); ++index ) {
				const demos::gate_change_t& change = changes[ index ];
				if( !change_of( change, gate ) || ( animated && change.m_prop == demos::gate_prop_t::playback_rate ) )
					continue;
				if( item.m_state >= 0 ) {
					const demos::gate_change_t& state = changes[ static_cast< std::size_t >( item.m_state ) ];
					if( state.m_prop == change.m_prop && state.m_value == change.m_value )
						continue;
				}
				if( change.m_tick > item.m_tick ) {
					item.m_state_end = change.m_tick;
					return;
				}
				item.m_state = static_cast< std::int32_t >( index );
				animated     = change.m_prop == demos::gate_prop_t::sequence;
			}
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
					const bool past = ( from.m_position.m_x < middle.m_x ) != ( to.m_position.m_x < middle.m_x ) ||
					                  ( from.m_position.m_y < middle.m_y ) != ( to.m_position.m_y < middle.m_y );
					if( !past || from.m_portal || !meets( { false, { }, { }, middle }, to.m_position ) )
						continue;
					body_item_t item  = make( body_item_kind_t::gate, tick, tick );
					item.m_gates[ 0 ] = static_cast< std::int32_t >( index );
					find_state( demo.m_gate_changes, gate, item );
					if( item.m_state >= 0 )
						out.push_back( item );
				}
			}
		}

		// ---- our game (every server tick) ----------------------------------------------------

		// what an item needs isn't there now, with the partner at feet.
		body_reason_t missing( const replay_demo_t& demo, const body_item_t& item, const vector_t& feet, const body_world_t& world ) noexcept {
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
				const vector_t from{ feet.m_x, feet.m_y, feet.m_z + floor_up }, to{ feet.m_x, feet.m_y, feet.m_z - floor_down };
				const vector_t mins{ -body_half, -body_half, 0.0f }, maxs{ body_half, body_half, 1.0f };
				sweep_t        hit{ };
				reason = body_reason_t::floor;
				there  = !world.m_sweep( world.m_context, from, to, mins, maxs, nullptr, 0, portal_owner( demo.m_robot ), hit ) || hit.m_hit || hit.m_start_solid;
				break;
			}
			case body_item_kind_t::gel: {
				std::int32_t power{ };
				reason = body_reason_t::gel;
				there  = world.m_paint( world.m_context, item.m_place, power ) && power == item.m_power;
				break;
			}
			case body_item_kind_t::gate:
				reason = body_reason_t::door;
				there  = world.m_gate_open( world.m_context, demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ] );
				break;
			}
			return there ? body_reason_t::none : reason;
		}

		// what is in the way of the body from one place to another: the runner,
		// a light bridge, or a door or moving part while the recording had it as
		// the partner went past it (before that it may push against it). only
		// those can differ from the recording.
		body_reason_t in_way( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to, const body_world_t& world ) noexcept {
			const demos::runner_state_t*    state = demos::runner_at( demo.m_runner_states, tick );
			const vector_t                  mins{ -body_half, -body_half, body_lift };
			const vector_t                  maxs{ body_half, body_half, state && state->m_ducked ? body_top_ducked : body_top };
			std::array< std::int32_t, 128 > only{ };
			std::size_t                     count{ };
			body_reason_t                   reason{ body_reason_t::none };
			const auto                      sweep = [ & ] {
                sweep_t    hit{ };
                const bool hits = count > 0 && reason == body_reason_t::none && world.m_sweep( world.m_context, from, to, mins, maxs, only.data( ), count, none, hit ) &&
                                  hit.m_hit && !hit.m_start_solid;
                count = 0;
                if( !hits )
                    return;
                const std::int32_t* bridges_end = world.m_bridges.m_indices + world.m_bridges.m_count;
                if( hit.m_entity == world.m_runner_entity )
                    reason = body_reason_t::runner;
                else if( std::find( world.m_bridges.m_indices, bridges_end, hit.m_entity ) != bridges_end )
                    reason = body_reason_t::bridge;
                else
                    reason = body_reason_t::door;
			};
			// more than one sweep holds goes into the next.
			const auto add = [ & ]( const body_entities_t& entities ) {
				for( std::size_t index = 0; index < entities.m_count; ++index ) {
					only[ count++ ] = entities.m_indices[ index ];
					if( count == only.size( ) )
						sweep( );
				}
			};
			if( world.m_players_collide )
				add( { &world.m_runner_entity, 1 } );
			add( world.m_bridges );
			for( const body_item_t& item : demo.m_items ) {
				if( item.m_kind == body_item_kind_t::gate && demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick <= tick &&
				    ( item.m_state_end < 0 || item.m_state_end > tick ) )
					add( world.m_gate_entities[ item.m_gates[ 0 ] ] );
			}
			sweep( );
			return reason;
		}
	}

	void on_ground_ticks( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, std::vector< bool >& out ) {
		out.clear( );
		if( moments.empty( ) || moments.back( ).m_tick < 0 )
			return;
		out.resize( static_cast< std::size_t >( moments.back( ).m_tick ) + 1 );
		std::size_t index{ };
		for( std::int32_t tick = std::max( moments.front( ).m_tick, 0 ); tick <= moments.back( ).m_tick; ++tick ) {
			while( index + 1 < moments.size( ) && moments[ index + 1 ].m_tick <= tick )
				++index;
			bool stays = true;
			for( std::int32_t ahead = 1; ahead <= max_step; ++ahead )
				stays &= demos::ground_at( track, tick + ahead ) != -1;
			out[ static_cast< std::size_t >( tick ) ] = demos::ground_at( track, tick ) != -1 && ( stays || grounded( moments, index ) );
		}
	}

	void flights_from( const std::vector< bool >& on_ground, std::vector< flight_t >& out ) {
		out.clear( );
		for( std::size_t tick = 1; tick < on_ground.size( ); ++tick ) {
			if( on_ground[ tick - 1 ] && !on_ground[ tick ] )
				out.push_back( { static_cast< std::int32_t >( tick ) - 1, none, 0, 0, {} } );
			else if( !on_ground[ tick - 1 ] && on_ground[ tick ] && !out.empty( ) )
				out.back( ).m_landing = static_cast< std::int32_t >( tick );
		}
	}

	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner ) {
		std::vector< body_item_t >& items = demo.m_items;
		items.clear( );
		on_ground_ticks( demo.m_moments, partner, demo.m_on_ground );
		flights_from( demo.m_on_ground, demo.m_flights );
		const std::int32_t last = static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;

		trip_items( demo, items );
		gate_items( demo, last, items );
		// the floors: one item for each stretch on the same one.
		std::size_t  floor{ };
		std::int32_t under{ };
		for( std::int32_t tick = 0; tick <= last; ++tick ) {
			const std::int32_t ground = demo.m_on_ground[ static_cast< std::size_t >( tick ) ] ? demos::ground_at( partner, tick ) : 0;
			if( ground > 0 && ground != under ) {
				floor = items.size( );
				items.push_back( make( body_item_kind_t::floor, tick, tick ) );
				items.back( ).m_carrier = carrier_at( demo, demos::carrier_kind_t::bridge, tick );
			}
			if( ground > 0 )
				items[ floor ].m_until = tick;
			under = ground;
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
		for( const link_t& link : demo.m_links ) {
			if( link.m_kind != link_kind_t::gel )
				continue;
			items.push_back( make( body_item_kind_t::gel, link.m_used, link.m_used ) );
			items.back( ).m_place = link.m_place;
			items.back( ).m_power = link.m_power;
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
			if( there )
				flight.m_runner = there->m_position;
			for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
				body_item_t& item = items[ index ];
				item.m_verdict    = verdict_of( demo, item, flight.m_takeoff, partner, runner );
				if( item.m_verdict != body_verdict_t::trusted || there )
					continue;
				item.m_verdict = body_verdict_t::ignored;
				console_detail( "[p2sr] recorded partner: what it needs at run tick %d isn't checked: the recording hasn't the runner at %d\n", item.m_tick, flight.m_takeoff );
			}
		}
	}

	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t from = place_at( demo, tick - 1 ), to = place_at( demo, tick );
		bool           trips{ };
		for( const body_item_t& item : demo.m_items ) {
			if( item.m_tick > tick )
				break;
			// a gate is only looked at before a jump: here its entities are in the way or not.
			if( item.m_until < tick || item.m_kind == body_item_kind_t::gate )
				continue;
			const body_reason_t reason = missing( demo, item, to, world );
			if( reason != body_reason_t::none )
				return reason;
			trips |= item.m_kind == body_item_kind_t::trip;
		}
		if( trips || world.m_portal_near( world.m_context, from, portal_zone ) || world.m_portal_near( world.m_context, to, portal_zone ) )
			return body_reason_t::none;
		return in_way( demo, tick, from, to, world );
	}

	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept {
		const bool ready = world.m_runner.m_known && apart( world.m_runner.m_position, flight.m_runner ) <= ready_reach;
		for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
			const body_item_t& item = demo.m_items[ index ];
			if( item.m_verdict == body_verdict_t::ignored || ( item.m_verdict == body_verdict_t::trusted && ready ) )
				continue;
			const body_reason_t reason = missing( demo, item, place_at( demo, item.m_tick ), world );
			if( reason != body_reason_t::none )
				return item.m_verdict == body_verdict_t::required ? reason : body_reason_t::ready;
		}
		return body_reason_t::none;
	}
}
