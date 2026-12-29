#include "replay.h"

#include "callback.h"
#include "console.h"
#include "live_read.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// what our game's portals, doors, objects and players are doing now, as the
// partner's links, ties and body ask of it.
namespace p2sr::recorded_partner {
	namespace {
		// the runner in the air touches a thing this near it, in units.
		constexpr float touch_live{ 2.0f };
		// a thing straight below them is looked for this far down: any room's height.
		constexpr float max_drop{ 4096.0f };
		// what isn't there is looked for again this often, in server ticks: a second.
		constexpr std::int32_t look_again{ 60 };

		// -- the links and ties --

		bool near_place( const player_state_t& runner, const vector_t& place, float reach ) noexcept {
			return runner.m_known && apart( runner.m_position, place ) <= reach + hull_half;
		}

		float height_of( bool ducked ) noexcept {
			return ducked ? ducked_height : player_height;
		}

		// how far a pair stands beside the recorded one.
		struct pair_shift_t {
			vector_t m_in;
			vector_t m_out;
		};

		float most( const pair_shift_t& shift ) noexcept {
			return std::max( apart( shift.m_in, { } ), apart( shift.m_out, { } ) );
		}

		bool by_gate( const vector_t& place, const demos::gate_t& gate, const vector_t& shift ) noexcept {
			return apart( place, offset_by( gate.m_position, shift ) ) <= gate_reach;
		}

		// a step in at one of a touch's pair and out at the other, the pair standing that far beside.
		bool went_between( const touch_t& touch, const vector_t& from, const vector_t& to,
		                   const pair_shift_t& shift ) noexcept {
			const demos::gate_t& one = touch.m_gates[ 0 ];
			const demos::gate_t& two = touch.m_gates[ 1 ];

			const bool forth = by_gate( from, one, shift.m_in ) && by_gate( to, two, shift.m_out );
			const bool back  = by_gate( from, two, shift.m_out ) && by_gate( to, one, shift.m_in );

			return forth || back;
		}

		// a box moved from one place to another.
		struct moved_box_t {
			vector_t m_from;
			vector_t m_to;
			vector_t m_mins;
			vector_t m_maxs;
		};

		bool meets_one( const replay_sources_t& sources, const moved_box_t& box, const body_entities_t& entities ) {
			sweep_t met{ };

			if( !sources.m_sweep( sources.m_context, box.m_from, box.m_to, box.m_mins, box.m_maxs, entities.m_indices,
			                      entities.m_count, -1, met ) )
				return false;

			return met.m_hit || met.m_start_solid;
		}
	}

	// -- the live portals --

	std::int32_t Replay::live_portal( std::int32_t slot, std::int32_t portal, std::int32_t server_tick ) {
		std::int32_t& index  = m_game.m_portals[ slot ][ portal - 1 ];
		std::int32_t& looked = m_game.m_portals_looked[ slot ][ portal - 1 ];

		// none yet (no portal gun): looked for again once a second.
		if( index == -2 || ( index < 0 && server_tick - looked >= look_again ) ) {
			index  = linked_portal( m_sources.m_entity, m_sources.m_context, slot, portal );
			looked = server_tick;
		}

		return index;
	}

	live_pair_t Replay::live_pair( std::int32_t slot ) {
		const std::int32_t first  = live_portal( slot, 1, m_last_tick );
		const std::int32_t second = live_portal( slot, 2, m_last_tick );
		server_entity_t    one{ };
		server_entity_t    two{ };
		live_pair_t        pair{ };

		pair.m_has_first  = first >= 0 && read_entity( m_sources, first, one ) && one.m_placed;
		pair.m_has_second = second >= 0 && read_entity( m_sources, second, two ) && two.m_placed;
		pair.m_first      = one.m_position;
		pair.m_second     = two.m_position;

		return pair;
	}

	std::vector< vector_t > Replay::other_portals( std::int32_t portal ) {
		const live_pair_t       theirs = live_pair( 1 - m_slot );
		server_entity_t         own{ };
		std::vector< vector_t > live;

		if( theirs.m_has_first )
			live.push_back( theirs.m_first );

		if( theirs.m_has_second )
			live.push_back( theirs.m_second );

		if( live_own_portal( 3 - portal, own ) && own.m_placed )
			live.push_back( own.m_position );

		return live;
	}

	bool Replay::portals_serve( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit ) {
		const live_pair_t pair = live_pair( slot );

		// a link of one portal (no exit): that one placed is enough.
		if( !exit.m_name[ 0 ] ) {
			const bool first_serves  = pair.m_has_first && serves( entry, pair.m_first );
			const bool second_serves = pair.m_has_second && serves( entry, pair.m_second );

			return first_serves || second_serves;
		}

		if( !pair.m_has_first || !pair.m_has_second )
			return false;

		// either way round.
		const bool as_placed = serves( entry, pair.m_first ) && serves( exit, pair.m_second );
		const bool swapped   = serves( entry, pair.m_second ) && serves( exit, pair.m_first );

		return as_placed || swapped;
	}

	bool Replay::pair_serves( const demos::gate_t& entry, const demos::gate_t& exit ) {
		return portals_serve( 0, entry, exit ) || portals_serve( 1, entry, exit );
	}

	bool Replay::portals_shift( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
	                            vector_t& out ) {
		const live_pair_t pair = live_pair( slot );

		if( !pair.m_has_first || !pair.m_has_second )
			return false;

		// are they on the same surfaces, one way round or the other?
		pair_shift_t ahead{ };
		pair_shift_t back{ };
		const bool   forth = portal_shift( entry, pair.m_first, ahead.m_in ) &&
		                   portal_shift( exit, pair.m_second, ahead.m_out );
		const bool around = portal_shift( entry, pair.m_second, back.m_in ) &&
		                    portal_shift( exit, pair.m_first, back.m_out );

		if( !forth && !around )
			return false;

		// the nearer way.
		const pair_shift_t& best = forth && ( !around || most( ahead ) <= most( back ) ) ? ahead : back;
		in                       = best.m_in;
		out                      = best.m_out;

		return true;
	}

	bool Replay::pair_shift( const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in, vector_t& out ) {
		in  = { };
		out = { };

		if( pair_serves( entry, exit ) )
			return true;

		// how far beside do both players' stand?
		pair_shift_t shifts[ 2 ]{ };
		const bool   first  = portals_shift( 0, entry, exit, shifts[ 0 ].m_in, shifts[ 0 ].m_out );
		const bool   second = portals_shift( 1, entry, exit, shifts[ 1 ].m_in, shifts[ 1 ].m_out );

		if( !first && !second )
			return false;

		// the nearer player's.
		const std::size_t slot = first && ( !second || most( shifts[ 0 ] ) <= most( shifts[ 1 ] ) ) ? 0 : 1;
		in                     = shifts[ slot ].m_in;
		out                    = shifts[ slot ].m_out;

		return true;
	}

	bool Replay::portal_near( const vector_t& place, float reach ) {
		for( std::int32_t slot = 0; slot < 2; ++slot ) {
			const live_pair_t pair = live_pair( slot );

			if( !pair.m_has_first || !pair.m_has_second )
				continue;

			if( apart( pair.m_first, place ) <= reach || apart( pair.m_second, place ) <= reach )
				return true;
		}

		return false;
	}

	bool Replay::from_pair( std::int32_t entity, std::int32_t slot ) {
		const std::int32_t source = handle_of( entity, "m_hSourcePortal" );

		if( source < 0 )
			return false;

		return source == live_portal( slot, 1, m_last_tick ) || source == live_portal( slot, 2, m_last_tick );
	}

	std::int32_t Replay::handle_of( std::int32_t entity, const char* field ) const {
		std::int64_t value{ -1 };

		if( entity < 0 || !read_field( m_sources, entity, field, value ) )
			return -1;

		return static_cast< std::int32_t >( value );
	}

	// -- the ties: what the runner touches --

	bool Replay::runner_still( ) const noexcept {
		return m_runner_before_known &&
		       apart( m_runner_before, m_watched.m_position ) < standing_speed / ticks_per_second;
	}

	void Replay::watch_ties( std::int32_t server_tick ) {
		// the tick it is asked for a step from: a tie is followed before it is asked.
		const std::int32_t tick = run_tick( server_tick );
		const std::int32_t ran  = std::max( server_tick - m_track_tick, 1 );

		// one who plays a recorded run may stand in the air too: it waits there for the floor it is to land on.
		player_state_t runner = m_watched;
		runner.m_grounded |= runner_still( );

		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			tie_state_t&       state = m_tie_states[ index ];
			const std::int32_t from  = there_from( m_demo, tie.m_touch );

			// what it does a second time isn't for one who has that behind them by now.
			if( redoing( tick ) && tie.m_touch.m_first <= m_recovery.m_next.m_used_to )
				state.m_over = true;

			// is it its turn?
			if( state.m_over || tick < std::min( tie.m_block, from ) || tick > last_held( tie ) )
				continue;

			const bool touched = state.m_touched;
			const bool made    = tick >= from;

			// its pair was up and the runner's own shot took it down: nothing is left to keep. off its run it may still
			// make it again.
			const bool keeps_pair = tie.m_kind == tie_kind_t::keep && made && tie.m_touch.m_gates[ 1 ].m_name[ 0 ];
			const bool on_way     = m_way.m_phase != way_phase_t::none;

			if( keeps_pair && !on_way && !of_runner( m_demo, tie.m_touch ) ) {
				const bool there = portals_serve( m_slot, tie.m_touch.m_gates[ 0 ], tie.m_touch.m_gates[ 1 ] );
				state.m_over     = state.m_there && !there;
				state.m_there    = there;
			}

			// where are they on it, and do they touch the thing?
			const bool touching = made && touches( tie.m_touch, state.m_touching, ran );
			follow_tie( m_demo, tie, runner, touching, state );
			state.m_again = recovers( ) && uses_again( m_demo, m_recovery.m_next, tie, state, m_watched );

			if( touched || ( !state.m_touched && !state.m_over ) )
				continue;

			console_detail(
			    "[p2sr] %s: at track tick %d (server tick %d) the runner %s its %s, theirs at run tick %d\n", m_name,
			    tick, server_tick, state.m_touched ? "touches" : "did without", thing_kind_name( tie.m_touch.m_kind ),
			    tie.m_touch.m_first );
		}
	}

	bool Replay::touches( const touch_t& touch, bool was, std::int32_t ran ) {
		if( !m_watched.m_known )
			return false;

		// the partner's pair, or their own that it takes down.
		const std::int32_t slot   = of_runner( m_demo, touch ) ? 1 - m_slot : m_slot;
		const std::int32_t runner = 2 - m_slot;

		// on the ground they are on what the game says; in the air, against what they met.
		switch( touch.m_kind ) {
		case thing_kind_t::portals:
			return went_through( touch, slot, ran );

		case thing_kind_t::bridge:
			if( !m_watched.m_grounded )
				return against_bridge( slot, was, ran );

			return from_pair( handle_of( runner, touch_field( touch.m_kind ) ), slot );

		case thing_kind_t::funnel:
			return in_funnel( slot );

		case thing_kind_t::gate:
			return meets( touch.m_volume, m_watched.m_position );

		case thing_kind_t::body:
			// on its way back it isn't where they would use it.
			if( m_way.m_phase != way_phase_t::none )
				return false;

			if( !m_watched.m_grounded )
				return against_partner( was );

			return handle_of( runner, touch_field( touch.m_kind ) ) == m_slot + 1;

		case thing_kind_t::object:
			// out of a dropper it is one the partner never had.
			if( touch.m_given )
				return handle_of( runner, touch_field( touch.m_kind ) ) >= 0;

			return holds( 1 - m_slot, our_object( touch.m_entity ) );
		}

		return false;
	}

	// the places the recording had the pair, not our live portals: a shot that lands a
	// tick after the runner went through still counts, a trip through the pair before it doesn't.
	bool Replay::went_through( const touch_t& touch, std::int32_t slot, std::int32_t ran ) {
		const vector_t& from = m_runner_before;
		const vector_t& to   = m_watched.m_position;

		// did they jump at all?
		if( !m_runner_before_known || apart( from, to ) <= jump_reach * static_cast< float >( ran ) )
			return false;

		pair_shift_t shift{ };

		if( went_between( touch, from, to, shift ) )
			return true;

		// a pair of ours that stands beside the recording's counts where it is.
		return portals_shift( slot, touch.m_gates[ 0 ], touch.m_gates[ 1 ], shift.m_in, shift.m_out ) &&
		       went_between( touch, from, to, shift );
	}

	bool Replay::against_bridge( std::int32_t slot, bool was, std::int32_t ran ) {
		std::int32_t bridges[ max_bridges ];
		std::size_t  count{ };

		// the bridges out of this pair.
		for( const std::int32_t bridge : m_game.m_bridges ) {
			if( from_pair( bridge, slot ) )
				bridges[ count++ ] = bridge;
		}

		if( count == 0 || !m_sources.m_sweep )
			return false;

		// a portal trip isn't a way through what is between the two.
		const vector_t& at     = m_watched.m_position;
		const bool      walked = m_runner_before_known &&
		                    apart( m_runner_before, at ) <= jump_reach * static_cast< float >( ran );

		// down as far as the body looks for its floor: our portals land some units off the run's, so do the bridges.
		const float half = hull_half + touch_live;
		const float top  = height_of( m_watched.m_ducked ) + touch_live;
		moved_box_t box{ };
		box.m_from = walked ? m_runner_before : at;
		box.m_to   = at;
		box.m_mins = { -half, -half, -floor_under };
		box.m_maxs = { half, half, top };

		if( meets_one( m_sources, box, { bridges, count } ) )
			return true;

		if( !was )
			return false;

		// a hop on it: it is still straight below them.
		moved_box_t below{ };
		below.m_from = at;
		below.m_to   = { at.m_x, at.m_y, at.m_z - max_drop };
		below.m_mins = { -hull_half, -hull_half, 0.0f };
		below.m_maxs = { hull_half, hull_half, 1.0f };

		return meets_one( m_sources, below, { bridges, count } );
	}

	bool Replay::in_funnel( std::int32_t slot ) {
		const std::int32_t trigger = handle_of( 2 - m_slot, touch_field( thing_kind_t::funnel ) );

		if( trigger < 0 )
			return false;

		// the trigger doesn't know its portal, its stretch does: is it the one found last?
		const bool known = trigger == m_game.m_funnel_ridden &&
		                   ( m_game.m_funnel_stretch < 0 ||
		                     handle_of( m_game.m_funnel_stretch, "m_hTractorBeamTrigger" ) == trigger );

		if( known )
			return from_pair( m_game.m_funnel_stretch, slot );

		m_game.m_funnel_ridden  = trigger;
		m_game.m_funnel_stretch = -1;

		// look for it.
		server_entity_t found{ };

		for( std::int32_t index = 1; m_sources.m_entity && index < max_entity_index; ++index ) {
			if( !read_entity( m_sources, index, found ) || !of_class( found, "projected_tractor_beam_entity" ) )
				continue;

			if( handle_of( index, "m_hTractorBeamTrigger" ) == trigger ) {
				m_game.m_funnel_stretch = index;
				break;
			}
		}

		return from_pair( m_game.m_funnel_stretch, slot );
	}

	bool Replay::against_partner( bool was ) const {
		const vector_t& at  = m_watched.m_position;
		const vector_t& own = m_player_at;

		// how tall is the partner now?
		const demos::runner_state_t* state  = demos::runner_at( m_demo.m_runner_states, whole_tick( ) );
		const float                  height = height_of( state && state->m_ducked );

		// how far apart are the two, across and up and down?
		const float across = std::max( std::fabs( at.m_x - own.m_x ), std::fabs( at.m_y - own.m_y ) );
		const float above  = at.m_z - ( own.m_z + height );
		const float below  = own.m_z - ( at.m_z + height_of( m_watched.m_ducked ) );

		if( across <= 2.0f * hull_half + touch_live && above <= touch_live && below <= touch_live )
			return true;

		// a hop on it doesn't end the touch.
		return was && across <= 2.0f * hull_half && above > 0.0f;
	}

	std::int32_t Replay::our_object( std::int32_t entity ) const noexcept {
		const std::int32_t known = known_object( entity );

		return known >= 0 ? known : entity;
	}

	std::int32_t Replay::known_object( std::int32_t entity ) const noexcept {
		// held by the partner,
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == entity && held.m_ours >= 0 )
				return held.m_ours;
		}

		// or let go of.
		for( const partner_drop_t& drop : m_demo.m_drops ) {
			if( drop.m_entity == entity && drop.m_ours >= 0 )
				return drop.m_ours;
		}

		return -1;
	}

	bool Replay::hands_over( const partner_drop_t& drop ) const noexcept {
		if( m_exact )
			return false;

		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			const tie_state_t& state = m_tie_states[ index ];

			// does it keep this object for them?
			if( tie.m_kind != tie_kind_t::keep || tie.m_touch.m_kind != thing_kind_t::object ||
			    tie.m_touch.m_entity != drop.m_entity )
				continue;

			if( state.m_touched || state.m_over )
				continue;

			// one it threw to them goes the run's way: in our game's own it can land anywhere.
			if( tie.m_touch.m_first > drop.m_from + hit_gap )
				continue;

			// from its pickup to where it waits for them.
			const double now = track( );

			if( now >= static_cast< double >( tie.m_touch.m_made ) && now <= static_cast< double >( tie.m_block ) )
				return true;
		}

		return false;
	}

	// -- the links' checks --

	bool Replay::passes( std::size_t index ) {
		const link_t& link = m_demo.m_links[ index ];
		link_live_t&  live = m_game.m_live[ index ];

		switch( link.m_kind ) {
		case link_kind_t::portal:
			if( portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) )
				return true;

			return link.m_reach >= 0.0f && near_place( m_watched, link.m_place, link.m_reach );

		case link_kind_t::gate: {
			const demos::gate_t& gate = link.m_gates[ 0 ];
			std::int64_t         value{ };

			return read_field( m_sources, live.m_entity.m_index, field_name( gate.m_prop ), value ) &&
			       opens_with( gate, value );
		}
		case link_kind_t::press:
			if( link.m_reach >= 0.0f )
				return near_place( m_watched, link.m_place, link.m_reach );

			// twin levers: the runner's own swings.
			if( link.m_gates[ 0 ].m_name[ 0 ] ) {
				watch( live.m_entity, link.m_gates[ 0 ].m_name, m_last_tick );
				return live.m_entity.m_moving;
			}

			// a press group's logic, as it was heard.
			return m_states[ index ].m_since >= 0;

		case link_kind_t::object:
			if( link.m_reach >= 0.0f )
				return near_place( m_watched, link.m_place, link.m_reach );

			// one out of a dropper: is ours made yet?
			if( link.m_target[ 0 ] ) {
				float away{ };

				return nearest_named( link.m_target, link.m_place, away ) >= 0;
			}

			return coming( link.m_place, link.m_near );

		case link_kind_t::gel:
			return gel_there( link, live.m_entity );
		}

		return false;
	}

	bool Replay::gel_there( const link_t& link, const watched_t& sprayer ) {
		// is its source on? gel blobs land elsewhere each run, so not the gel at the place.
		std::int64_t active{ };
		const bool   sprays = link.m_source.m_name[ 0 ] &&
		                    read_field( m_sources, sprayer.m_index, "m_bActive", active ) && active != 0;

		// with the runner's pair where the recording's was, if its stream went through one.
		if( sprays &&
		    ( !link.m_gates[ 0 ].m_name[ 0 ] || portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) ) )
			return true;

		// or the gel is there already.
		std::int32_t power{ };

		return m_sources.m_paint && m_sources.m_paint( m_sources.m_context, link.m_place, power ) &&
		       power == link.m_power;
	}

	// -- our game as the body's rules read it --

	body_world_t Replay::body_world( ) {
		body_world_t world{ };

		// what the rules ask.
		world.m_context        = this;
		world.m_sweep          = member_callback< &Replay::sweep >;
		world.m_pair_serves    = member_callback< &Replay::pair_serves >;
		world.m_carrier_serves = member_callback< &Replay::carrier_serves >;
		world.m_gate_open      = member_callback< &Replay::gate_open >;
		world.m_portal_near    = member_callback< &Replay::portal_near >;
		world.m_pair_shift     = member_callback< &Replay::pair_shift >;

		// where it is beside its path.
		const std::int32_t tick = whole_tick( );
		world.m_aside_tick      = tick;
		world.m_aside[ 0 ]      = m_aside.m_off;
		world.m_aside[ 1 ]      = m_aside.m_next;
		world.m_way_free        = m_aside.m_free || m_aside.m_through;

		// what it holds.
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_from <= tick && tick <= held.m_to && held.m_ours >= 0 )
				world.m_held_entity = held.m_ours;
		}

		// how far behind is its player's newest command?
		const std::int32_t behind = m_played.m_newest_server < 0 ? 0 : m_last_tick - m_played.m_newest_server;
		world.m_trusts            = m_fell == body_reason_t::none;
		world.m_behind            = behind >= 0 && behind <= max_step ? behind : 0;
		world.m_again             = recovers( ) && redoing( tick );

		// the runner, and what may be in its way.
		world.m_runner          = m_watched;
		world.m_runner_entity   = 2 - m_slot;
		world.m_players_collide = robots_collide( );
		world.m_bridges         = bridges( );
		world.m_gate_entities   = m_game.m_gate_entities.data( );

		return world;
	}

	bool Replay::sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                    const std::int32_t* only, std::size_t count, std::int32_t skip, sweep_t& out ) {
		return m_sources.m_sweep( m_sources.m_context, from, to, mins, maxs, only, count, skip, out );
	}

	bool Replay::sweep_past( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
	                         const std::int32_t* past, std::size_t count, sweep_t& out ) {
		return m_sources.m_sweep_past &&
		       m_sources.m_sweep_past( m_sources.m_context, from, to, mins, maxs, past, count, out );
	}

	bool Replay::gate_open( const demos::gate_change_t& state, std::int32_t age ) {
		watched_t& ours = m_game.m_change_live[ static_cast< std::size_t >( &state - m_demo.m_gate_changes.data( ) ) ];

		// a moving part is watched, a door read. one that can't be is no reason to stand.
		if( state.m_kind == demos::gate_kind_t::mover )
			watch( ours, state.m_name, m_last_tick );
		else {
			std::int64_t value{ };

			if( ours.m_index < 0 || !read_field( m_sources, ours.m_index, field_name( state.m_prop ), value ) )
				return true;

			if( value == state.m_value && !ours.m_moving )
				ours.m_moved = m_last_tick;

			ours.m_moving = value == state.m_value;
		}

		// a packet's tick, and the press that began it in our game, are off by a few ticks.
		return ours.m_index < 0 || ( ours.m_moving && m_last_tick - ours.m_moved + max_step >= age );
	}

	bool Replay::carrier_serves( const demos::carrier_use_t& use, std::int32_t tick ) {
		const std::vector< demos::gate_t >& gates = m_demo.m_gates;

		const demos::gate_t* projector = gate_of( gates, demos::gate_kind_t::projector, use.m_projector, use.m_tick );

		// is its projector on?
		if( projector ) {
			const std::int32_t ours = m_game.m_gate_live[ static_cast< std::size_t >( projector - gates.data( ) ) ].m_index;
			std::int64_t       on{ };

			if( ours >= 0 && read_field( m_sources, ours, field_name( projector->m_prop ), on ) && on == 0 )
				return false;
		}

		// does a pair do the job of the one it came out of? straight from the projector needs none.
		if( use.m_source < 0 )
			return true;

		// the run may have moved one of them under the ride, and ours moves a little before or after that.
		bool known = false;

		for( const std::int32_t one : { tick, tick + outcome_early, tick - outcome_late - max_step } ) {
			const std::int32_t   when  = std::max( use.m_tick, one );
			const demos::gate_t* exit  = gate_of( gates, demos::gate_kind_t::portal, use.m_source, when );
			const demos::gate_t* entry = exit ? paired( gates, *exit, when ) : nullptr;

			if( entry && pair_serves( *entry, *exit ) )
				return true;

			known = known || entry;
		}

		return !known;
	}

	bool Replay::robots_collide( ) const {
		return m_watched.m_known &&
		       ( !m_sources.m_players_collide || m_sources.m_players_collide( m_sources.m_context ) );
	}

	// a bridge that goes is gone from the sweep at once; a new one is looked
	// for once a second and when a portal is placed.
	body_entities_t Replay::bridges( ) {
		if( m_game.m_bridges_looked < 0 || m_last_tick - m_game.m_bridges_looked >= look_again ) {
			m_game.m_bridges_looked = m_last_tick;
			m_game.m_bridges.clear( );

			server_entity_t found{ };

			for( std::int32_t index = 1;
			     m_sources.m_entity && index < max_entity_index && m_game.m_bridges.size( ) < max_bridges; ++index ) {
				if( read_entity( m_sources, index, found ) && of_class( found, "projected_wall_entity" ) )
					m_game.m_bridges.push_back( index );
			}
		}

		return { m_game.m_bridges.data( ), m_game.m_bridges.size( ) };
	}
}
