#include "replay.h"

#include "console.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>

// the objects a run's player held, caught and let go of: read from what its demo carried, then ours of each
// kept in the player's hands, on the run's flight, or on the way it went once dropped.
namespace p2sr::recorded_partner {
	namespace {
		// a flight's speed is taken over this many ticks of its packets.
		constexpr std::int32_t flight_speed_ticks{ 6 };

		// the strike ended at something held then, on a path that isn't a guess.
		bool on_held( const std::vector< partner_held_t >& held, const demos::laser_strike_t& strike ) noexcept {
			for( const partner_held_t& span : held ) {
				if( span.m_guessed || strike.m_tick < span.m_from || strike.m_tick > span.m_to )
					continue;

				path_t object{ };

				if( path_at( span.m_path, strike.m_tick, object ) &&
				    apart( object.m_position, strike.m_end ) <= laser_reach )
					return true;
			}

			return false;
		}

		// the run's last tick ours is kept in the player's hands: with a known path up to the run's drop, from
		// where the drop plays its way (place_drops); a guessed one holds until ours drops.
		std::int32_t held_until( const partner_held_t& held ) noexcept {
			if( held.m_to == ( std::numeric_limits< std::int32_t >::max )( ) )
				return held.m_path.back( ).m_tick;

			return held.m_guessed ? held.m_to + held_grace : held.m_to;
		}
	}

	// -- from the demo --

	void drops_from( const std::vector< demos::carried_t >& carried, std::vector< partner_drop_t >& drops ) {
		drops.clear( );

		for( auto one = carried.begin( ); one != carried.end( ); ++one ) {
			if( one->m_dropped < 0 || one->m_rest <= one->m_held )
				continue;

			// the path from the last packet in hand: the drop starts after it.
			const auto from = std::lower_bound(
			    one->m_path.begin( ), one->m_path.end( ), one->m_held,
			    []( const demos::demo_moment_t& point, std::int32_t tick ) { return point.m_tick < tick; } );

			if( from == one->m_path.end( ) || one->m_path.back( ).m_tick <= one->m_held )
				continue;

			// its rest is compared before the run's player takes it again.
			std::int32_t check  = one->m_rest + rest_check_ticks;
			const auto   picked = std::find_if( one + 1, carried.end( ), [ one ]( const demos::carried_t& next ) {
                return next.m_entity == one->m_entity;
            } );

			if( picked != carried.end( ) )
				check = std::max( one->m_rest + 1, std::min( check, picked->m_picked - pickup_margin ) );

			partner_drop_t drop{ };
			drop.m_entity = one->m_entity;
			drop.m_from   = one->m_held + 1;
			drop.m_to     = one->m_rest;
			drop.m_check  = check;
			drop.m_path.assign( from, one->m_path.end( ) );

			drops.push_back( std::move( drop ) );
		}
	}

	void held_from( const std::vector< demos::carried_t >& carried, std::vector< partner_held_t >& held ) {
		held.clear( );

		for( const demos::carried_t& one : carried ) {
			partner_held_t span{ };
			span.m_entity  = one.m_entity;
			span.m_from    = one.m_picked;
			span.m_to      = one.m_dropped >= 0 ? one.m_dropped : ( std::numeric_limits< std::int32_t >::max )( );
			span.m_moved   = one.m_moved;
			span.m_coming  = one.m_coming;
			span.m_guessed = one.m_guessed;
			copy_text( span.m_name, sizeof( span.m_name ), one.m_name );

			// its places in hand only.
			for( const demos::demo_moment_t& point : one.m_path ) {
				if( point.m_tick <= one.m_held )
					span.m_path.push_back( point );
			}

			if( !span.m_path.empty( ) )
				held.push_back( std::move( span ) );
		}
	}

	void taken_from( const std::vector< demos::carried_t >& carried, std::vector< demos::taken_t >& taken ) {
		taken.clear( );

		for( const demos::carried_t& one : carried ) {
			demos::taken_t made{ };
			made.m_entity  = one.m_entity;
			made.m_tick    = one.m_picked;
			made.m_dropped = one.m_dropped;
			copy_text( made.m_class, sizeof( made.m_class ), one.m_class );
			copy_text( made.m_name, sizeof( made.m_name ), one.m_name );
			taken.push_back( made );
		}
	}

	void guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried ) {
		if( !carried.m_path.empty( ) )
			return;

		carried.m_guessed = true;

		for( const demos::demo_moment_t& moment : moments ) {
			if( moment.m_tick < carried.m_picked || moment.m_tick > carried.m_held )
				continue;

			// in front of the player's eye then.
			const vector_t       forward = forward_of( moment.m_angles );
			demos::demo_moment_t point{ };

			point.m_tick         = moment.m_tick;
			point.m_command_tick = moment.m_tick;
			point.m_position     = { moment.m_position.m_x + forward.m_x * held_distance,
			                         moment.m_position.m_y + forward.m_y * held_distance,
			                         moment.m_position.m_z + eye_height + forward.m_z * held_distance };
			point.m_angles       = moment.m_angles;
			carried.m_path.push_back( point );
		}
	}

	void strikes_on_held( std::vector< demos::laser_strike_t >& strikes, const std::vector< partner_held_t >& held ) {
		strikes.erase(
		    std::remove_if( strikes.begin( ), strikes.end( ),
		                    [ & ]( const demos::laser_strike_t& strike ) { return !on_held( held, strike ); } ),
		    strikes.end( ) );

		std::stable_sort( strikes.begin( ), strikes.end( ),
		                  []( const demos::laser_strike_t& left, const demos::laser_strike_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	bool had_since( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick ) noexcept {
		return std::any_of( demo.m_held.begin( ), demo.m_held.end( ), [ & ]( const partner_held_t& one ) {
			return one.m_entity == held.m_entity && one.m_from > tick && one.m_from < held.m_from;
		} );
	}

	std::int32_t brought_by_runner( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
		std::int32_t brought = none;

		for( const demos::taken_t& taken : demo.m_taken ) {
			if( taken.m_entity == held.m_entity && taken.m_tick < held.m_from )
				brought = taken.m_tick;
		}

		return had_since( demo, held, brought ) ? none : brought;
	}

	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick,
	                 vector_t& place ) noexcept {
		const std::vector< demos::demo_moment_t >& flight = held.m_coming;

		if( flight.empty( ) || held.m_from <= demo.m_run_start || held.m_path.empty( ) )
			return false;

		// what the runner brings comes when they do.
		if( brought_by_runner( demo, held ) >= 0 )
			return false;

		// did it come from far enough?
		if( apart( flight.front( ).m_position, held.m_path.front( ).m_position ) < catch_travel )
			return false;

		// where did the player last stand before the catch?
		tick = standing_tick( demo, std::max( flight.front( ).m_tick, held.m_from - demos::catch_window ),
		                      held.m_from - catch_lead );

		if( tick <= demo.m_run_start )
			return false;

		// and was the object still away from them then?
		path_t object{ }, player{ };

		if( !path_at( flight, tick, object ) || !path_at( demo.m_moments, tick, player ) )
			return false;

		if( apart( player.m_position, object.m_position ) < catch_apart )
			return false;

		place = object.m_position;

		return true;
	}

	bool flight_start( const replay_demo_t& demo, const partner_held_t& held, demos::demo_moment_t& start,
	                   vector_t& velocity ) noexcept {
		std::int32_t tick{ };
		vector_t     place{ };

		if( !held.m_name[ 0 ] || held.m_coming.size( ) < 2 || !catch_hold( demo, held, tick, place ) )
			return false;

		start = held.m_coming.front( );

		// its speed over the first packets of the flight: a guest's come every
		// 3 or 4 ticks, each place rounded.
		const demos::demo_moment_t* next = &held.m_coming[ 1 ];

		for( const demos::demo_moment_t& one : held.m_coming ) {
			next = &one;

			if( one.m_tick - start.m_tick >= flight_speed_ticks )
				break;
		}

		const float ticks = static_cast< float >( next->m_tick - start.m_tick );

		if( ticks <= 0.0f )
			return false;

		const float per_second = ticks_per_second / ticks;

		velocity.m_x = ( next->m_position.m_x - start.m_position.m_x ) * per_second;
		velocity.m_y = ( next->m_position.m_y - start.m_position.m_y ) * per_second;
		velocity.m_z = ( next->m_position.m_z - start.m_position.m_z ) * per_second;

		return true;
	}

	// -- ours of the run's object --

	bool carriable( const char* class_name ) noexcept {
		constexpr const char* classes[]{ "prop_weighted_cube", "prop_monster_box", "npc_portal_turret_floor",
		                                 "prop_glass_futbol", "prop_exploding_futbol" };

		if( !class_name )
			return false;

		if( std::strncmp( class_name, "prop_physics", 12 ) == 0 )
			return true;

		for( const char* carried : classes ) {
			if( std::strcmp( class_name, carried ) == 0 )
				return true;
		}

		return false;
	}

	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context,
	                           float reach ) {
		server_entity_t found{ };

		if( !entity )
			return -1;

		// the one in the run's own index.
		if( entity( context, recorded, found ) && carriable( found.m_class ) &&
		    apart( found.m_position, position ) <= std::max( reach, own_reach ) )
			return recorded;

		// else the nearest.
		std::int32_t nearest{ -1 };
		float        nearest_distance{ reach };

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !entity( context, index, found ) || !carriable( found.m_class ) )
				continue;

			const float away = apart( found.m_position, position );

			if( away <= nearest_distance ) {
				nearest          = index;
				nearest_distance = away;
			}
		}

		return nearest;
	}

	bool Replay::ours( std::int32_t entity, const vector_t& position, std::int32_t& index,
	                   server_entity_t& found ) const {
		if( !m_sources.m_entity )
			return false;

		// the one the held sync keeps in its hands.
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity != entity || held.m_ours < 0 )
				continue;

			if( m_sources.m_entity( m_sources.m_context, held.m_ours, found ) && carriable( found.m_class ) ) {
				index = held.m_ours;
				return true;
			}
		}

		// else the nearest.
		index = match_entity( entity, position, m_sources.m_entity, m_sources.m_context );

		return index >= 0 && m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class;
	}

	bool Replay::holds( std::int32_t slot, std::int32_t index ) const {
		std::int64_t held{ -1 };

		if( index < 0 || !m_sources.m_field )
			return false;

		return m_sources.m_field( m_sources.m_context, slot + 1, "m_hAttachedObject", held ) && held == index;
	}

	bool Replay::coming( const link_t& link ) const {
		server_entity_t found{ };

		if( !m_sources.m_entity )
			return false;

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !m_sources.m_entity( m_sources.m_context, index, found ) || !carriable( found.m_class ) ||
			    apart( found.m_position, link.m_place ) > link.m_near )
				continue;

			if( !link.m_let_go || !holds( 1 - m_slot, index ) )
				return true;
		}

		return false;
	}

	// -- in its hands --

	vector_t held_in_front( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick,
	                        const path_t& player ) noexcept {
		float distance{ held_distance };

		// going through a portal, one of the two is on the far side first: the last packet that shows it in reach.
		for( const demos::demo_moment_t& packet : held.m_path ) {
			path_t then{ };

			if( packet.m_tick > tick || !path_at( demo.m_moments, packet.m_tick, then ) )
				break;

			then.m_position.m_z += eye_height;
			const float away = apart( packet.m_position, then.m_position );

			if( away <= held_reach )
				distance = away;
		}

		const vector_t forward = forward_of( player.m_angles );

		return { player.m_position.m_x + distance * forward.m_x, player.m_position.m_y + distance * forward.m_y,
		         player.m_position.m_z + eye_height + distance * forward.m_z };
	}

	namespace {
		// how the run held it, for one that comes through a portal with the player: its packet before the tick can
		// still be on the near side, so it is the nearer of the two around it. null with neither at place.
		const vector_t* angles_at( const partner_held_t& held, std::int32_t tick, const vector_t& place ) noexcept {
			if( held.m_guessed )
				return nullptr;

			const auto after = std::upper_bound(
			    held.m_path.begin( ), held.m_path.end( ), tick,
			    []( std::int32_t wanted, const demos::demo_moment_t& one ) { return wanted < one.m_tick; } );
			const vector_t* angles = nullptr;
			float           nearest{ held_reach };

			for( auto one = after == held.m_path.begin( ) ? after : std::prev( after );
			     one != held.m_path.end( ) && one <= after; ++one ) {
				const float away = apart( one->m_position, place );

				if( away > nearest )
					continue;

				nearest = away;
				angles  = &one->m_angles;
			}

			return angles;
		}
	}

	// while the run holds an object, the game's own hold carries ours, and it is put back where the run's was
	// only once it was left behind. moved each tick, the hold would turn it with the player's view: Catapult
	// Catch's cube came 55 degrees off the run's and reached the fizzler beside it; left alone it stays within 9 units.
	void Replay::hold_objects( std::int32_t tick, const path_t& player ) {
		const bool jumped = m_jumped;
		m_jumped          = false;

		if( !m_sources.m_entity || !m_sources.m_move )
			return;

		for( partner_held_t& held : m_demo.m_held )
			hold_object( held, tick, player, jumped );
	}

	void look_anew( partner_held_t& held ) noexcept {
		held.m_ours  = -2;
		held.m_off   = 0;
		held.m_flown = false;
	}

	void Replay::hold_object( partner_held_t& held, std::int32_t tick, const path_t& player, bool jumped ) {
		if( held.m_done )
			return;

		// from the pickup's turn to be done (outcome_late) on.
		if( tick <= held.m_from + outcome_late || tick > held_until( held ) || held.m_ours == -1 )
			return;

		// the run's last packet in hand up to the tick.
		const auto point = std::prev( std::upper_bound(
		    held.m_path.begin( ), held.m_path.end( ), tick,
		    []( std::int32_t wanted, const demos::demo_moment_t& one ) { return wanted < one.m_tick; } ) );

		if( point->m_tick > tick )
			return;

		path_t now{ }, object{ };

		if( !path_at( m_demo.m_moments, tick, now ) || !path_at( held.m_path, tick, object ) )
			return;

		// can the recording say where it was? not across a teleport, past its last packet in hand or on a
		// guessed path: then it goes along the player's view, at the run's distance from the eye.
		const bool crossed = jumped || now.m_portal || object.m_portal;
		const bool known   = !held.m_guessed && !crossed && tick <= held.m_path.back( ).m_tick;
		now.m_position     = player.m_position;

		const vector_t expected = known ? offset_by( object.m_position, aside_at( tick ).m_off )
		                                : held_in_front( m_demo, held, tick, now );

		if( !find_held( held, expected, point->m_position, tick ) ) {
			if( had_object( held ) )
				lose( held, tick );

			return;
		}

		// never out of the runner's hands, nor from where they put it.
		if( !m_exact && holds( 1 - m_slot, held.m_ours ) )
			return;

		if( recovers( ) && runner_had( held.m_ours ) )
			return;

		server_entity_t ours{ };

		if( !m_sources.m_entity( m_sources.m_context, held.m_ours, ours ) || !carriable( ours.m_class ) ) {
			held.m_ours = -1;
			lose( held, tick );
			return;
		}

		// is it still there?
		const float away = apart( ours.m_position, expected );

		if( away <= held_reach ) {
			held.m_off = 0;
			return;
		}

		// left behind: put back at once after a teleport (Bridge Testing's ball), else after held_grace ticks
		// (a pickup that didn't take).
		if( !jumped && ++held.m_off < held_grace )
			return;

		held.m_off = 0;

		// through a portal it is turned as the run's was, or a reflection cube sends its laser the other way.
		const vector_t  on_path  = offset_by( expected, aside_at( tick ).m_off, -1.0f );
		const vector_t* angles   = known ? &object.m_angles : angles_at( held, tick, on_path );
		const vector_t* velocity = known ? &object.m_velocity : &player.m_velocity;

		if( m_sources.m_move( m_sources.m_context, held.m_ours, &expected, angles, velocity ) )
			console_detail( "[p2sr] %s: what it holds (ours %d, the run's %d) was %.0f units from its hands at run "
			                "tick %d; it is put back there (%.1f %.1f %.1f)\n",
			                m_name, held.m_ours, held.m_entity, static_cast< double >( away ), tick,
			                static_cast< double >( expected.m_x ), static_cast< double >( expected.m_y ),
			                static_cast< double >( expected.m_z ) );
	}

	// ours of what it holds, looked for once: where it should be now, else where the run last had it.
	bool Replay::find_held( partner_held_t& held, const vector_t& expected, const vector_t& last_seen,
	                        std::int32_t tick ) {
		if( held.m_ours != -2 )
			return true;

		held.m_ours = match_entity( held.m_entity, expected, m_sources.m_entity, m_sources.m_context );

		if( held.m_ours < 0 )
			held.m_ours = match_entity( held.m_entity, last_seen, m_sources.m_entity, m_sources.m_context );

		if( held.m_ours >= 0 )
			return true;

		console_detail( "[p2sr] %s: nothing of ours near what the run holds at run tick %d (its entity "
		                "%d), so none is kept in its hands\n",
		                m_name, tick, held.m_entity );

		return false;
	}

	// -- on its flight --

	// on the tick its kept flight starts, ours is put where the run's was with its speed, unless it is there
	// already. back in time (a savestate) it comes again; one passed over by a jump ahead is left.
	void Replay::fly( std::int32_t tick ) {
		if( !m_sources.m_entity || !m_sources.m_move )
			return;

		for( partner_held_t& held : m_demo.m_held ) {
			// is it its turn?
			if( held.m_flown || held.m_coming.empty( ) || tick < held.m_coming.front( ).m_tick )
				continue;

			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			if( !flight_start( m_demo, held, start, velocity ) )
				continue;

			held.m_flown = true;

			// one that is where the run took it already stays there.
			if( redoing( held.m_from ) && carry_done( held ) )
				finish_carry( held );
			else if( tick - start.m_tick <= outcome_late )
				put_on_flight( held, start, velocity );
		}
	}

	void Replay::put_on_flight( partner_held_t& held, const demos::demo_moment_t& start,
	                            const vector_t& velocity ) {
		// which of ours is it?
		float              away{ };
		const std::int32_t nearest = nearest_named( held.m_name, start.m_position, away );

		if( nearest < 0 ) {
			console_detail( "[p2sr] %s: nothing of ours is named %s, the run's object it catches at run tick %d, "
			                "to put on the run's flight\n",
			                m_name, held.m_name, held.m_from );
			return;
		}

		held.m_had = nearest;

		// near enough to be caught as it is.
		if( away <= catch_reach )
			return;

		if( m_sources.m_move( m_sources.m_context, nearest, &start.m_position, nullptr, &velocity ) )
			console_detail( "[p2sr] %s: ours of %s (%d), the run's object it catches at run tick %d, was %.0f "
			                "units from the run's at run tick %d; it is put on the run's "
			                "flight there (%.1f %.1f %.1f, %.0f units a second)\n",
			                m_name, held.m_name, nearest, held.m_from, static_cast< double >( away ), start.m_tick,
			                static_cast< double >( start.m_position.m_x ),
			                static_cast< double >( start.m_position.m_y ),
			                static_cast< double >( start.m_position.m_z ),
			                static_cast< double >( std::hypot( velocity.m_x, velocity.m_y, velocity.m_z ) ) );
	}

	// our nearest carriable object of a name to a place, and how far away it is; -1 for none.
	std::int32_t Replay::nearest_named( const char* name, const vector_t& place, float& away ) const {
		std::int32_t    nearest{ -1 };
		server_entity_t found{ };

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( !m_sources.m_entity( m_sources.m_context, index, found ) || !carriable( found.m_class ) )
				continue;

			if( !found.m_name || !equal_without_case( found.m_name, name ) )
				continue;

			// never the runner's.
			if( recovers( ) && ( holds( 1 - m_slot, index ) || runner_had( index ) ) )
				continue;

			const float distance = apart( found.m_position, place );

			if( nearest < 0 || distance < away ) {
				nearest = index;
				away    = distance;
			}
		}

		return nearest;
	}

	// -- once it is let go --

	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept {
		std::size_t index{ };

		while( index < drops.size( ) && drops[ index ].m_check < tick )
			++index;

		return index;
	}

	// what the run's player let go of goes where the run's went, each tick
	// from its drop to its rest.
	void Replay::place_drops( std::int32_t tick ) {
		std::vector< partner_drop_t >& drops = m_demo.m_drops;

		if( !m_sources.m_entity || !m_sources.m_move || drops.empty( ) )
			return;

		// back in time (a savestate, a restart) the drops from there come again,
		// their objects looked for anew.
		if( tick < m_played.m_drop_tick )
			open_drops( tick );

		m_played.m_drop_tick = tick;

		// the ones at rest are done.
		while( m_played.m_next_drop < drops.size( ) && ( drops[ m_played.m_next_drop ].m_checked || drops[ m_played.m_next_drop ].m_left ) )
			++m_played.m_next_drop;

		for( std::size_t index = m_played.m_next_drop; index < drops.size( ) && drops[ index ].m_from <= tick; ++index )
			place( drops[ index ], tick );
	}

	// the drops whose rest isn't checked by a tick are still to come.
	void Replay::open_drops( std::int32_t tick ) {
		std::vector< partner_drop_t >& drops = m_demo.m_drops;
		m_played.m_next_drop                 = first_drop( drops, tick );

		for( std::size_t index = m_played.m_next_drop; index < drops.size( ); ++index ) {
			drops[ index ].m_ours    = -2;
			drops[ index ].m_checked = false;
		}
	}

	// one dropped object at one tick: on the run's path, with its angles and the path's velocity; still at its
	// end. a while after that, where it rests is compared with the run's.
	void Replay::place( partner_drop_t& drop, std::int32_t tick ) {
		if( drop.m_checked || drop.m_left )
			return;

		// what it hands over stays in its hands until the runner takes it, and in theirs from then on.
		if( !m_exact && holds( 1 - m_slot, our_object( drop.m_entity ) ) )
			drop.m_checked = true;

		if( drop.m_checked || hands_over( drop ) )
			return;

		// where did the run have it?
		path_t path{ };

		if( !path_at( drop.m_path, std::min( tick, drop.m_to ), path ) )
			return;

		if( drop.m_ours == -2 )
			find_drop( drop, path.m_position );

		// the runner took it since, and put it down elsewhere.
		if( recovers( ) && runner_had( drop.m_ours ) ) {
			drop.m_checked = true;
			return;
		}

		server_entity_t ours{ };
		const bool      there = drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) &&
		                   carriable( ours.m_class );

		if( recovers( ) && drop.m_ours >= 0 && !there ) {
			drop.m_ours = -1;

			for( const partner_held_t& held : m_demo.m_held ) {
				if( drop_of( m_demo, held ) == &drop )
					lose( held, tick );
			}
		}

		// time to compare its rest.
		if( tick >= drop.m_check ) {
			drop.m_checked = true;

			if( there )
				console_detail(
				    "[p2sr] %s: at run tick %d the dropped %s rests at %.1f %.1f %.1f, %.1f units from the run's at "
				    "%.1f %.1f %.1f\n",
				    m_name, tick, ours.m_class, static_cast< double >( ours.m_position.m_x ),
				    static_cast< double >( ours.m_position.m_y ), static_cast< double >( ours.m_position.m_z ),
				    static_cast< double >( apart( ours.m_position, path.m_position ) ),
				    static_cast< double >( path.m_position.m_x ), static_cast< double >( path.m_position.m_y ),
				    static_cast< double >( path.m_position.m_z ) );

			return;
		}

		if( !there || tick > drop.m_to )
			return;

		if( m_sources.m_move( m_sources.m_context, drop.m_ours, &path.m_position, &path.m_angles, &path.m_velocity ) )
			return;

		drop.m_ours = -1;
		drop_failed( );
	}

	// ours of a dropped object, looked for at its first tick.
	void Replay::find_drop( partner_drop_t& drop, const vector_t& place ) {
		server_entity_t ours{ };
		drop.m_ours = recovers( ) ? known_object( drop.m_entity ) : -1;

		if( !in_no_hands( drop.m_ours ) )
			drop.m_ours = match_entity( drop.m_entity, place, m_sources.m_entity, m_sources.m_context );

		if( drop.m_ours < 0 || !m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) ) {
			console_detail( "[p2sr] %s: nothing of ours near what the run dropped at run tick %d (its entity %d), "
			                "so it stays where it is\n",
			                m_name, drop.m_from, drop.m_entity );
			return;
		}

		++m_placed;
		console_detail( "[p2sr] %s: the dropped %s (the run's entity %d, ours %d, %.1f units off) goes on the "
		                "run's path from run tick %d to %d\n",
		                m_name, ours.m_class, drop.m_entity, drop.m_ours,
		                static_cast< double >( apart( ours.m_position, place ) ), drop.m_from, drop.m_to );
	}

	// the game doesn't move it, said once.
	void Replay::drop_failed( ) {
		if( !m_move_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ),
			               "%s: what it drops can't be moved in this game, so it lands where the inputs put it",
			               m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}

		m_move_failed = true;
	}
}
