#include "replay.h"

#include "console.h"
#include "display_format.h"
#include "partner_aside.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>

// the partner's clock (docs/recorded_partner.md, "The partner's
// clock"): Replay's track plays on its recorded time and stops only at a link
// (partner_links.h) or for its body; and savestates.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::size_t no_link{ static_cast< std::size_t >( -1 ) };
		// past any block tick.
		constexpr double no_stop{ 1e9 };

		// the partner's path goes through a portal on the step to a tick.
		bool trips_on( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			return std::any_of( demo.m_items.begin( ), demo.m_items.end( ), [ & ]( const body_item_t& item ) {
				return item.m_kind == body_item_kind_t::trip && item.m_tick == tick;
			} );
		}

		// more light bridges than a chamber has.
		constexpr std::size_t max_bridges{ 64 };
		// the runner in the air touches a thing this near it, in units.
		constexpr float touch_live{ 2.0f };
		// a thing straight below them is looked for this far down: any room's height.
		constexpr float max_drop{ 4096.0f };

		// the data map field a gate's opening prop is (demos::gate_t::m_prop);
		// null for a mover, which is watched, and a portal.
		const char* field_name( demos::gate_prop_t prop ) noexcept {
			switch( prop ) {
			case demos::gate_prop_t::sequence:
				return "m_nSequence";
			case demos::gate_prop_t::playback_rate:
				return "m_flPlaybackRate";
			case demos::gate_prop_t::disabled:
				return "m_bDisabled";
			case demos::gate_prop_t::enabled:
				return "m_bEnabled";
			case demos::gate_prop_t::active:
				return "m_bActive";
			case demos::gate_prop_t::movement:
			case demos::gate_prop_t::activated:
				break;
			}
			return nullptr;
		}

		// a gate wait reads the gate's own entity; a press of twin levers its
		// mover (the runner's lever); a gel link its source's sprayer.
		bool reads_entity( const link_t& link ) noexcept {
			return ( link.m_kind == link_kind_t::gate && link.m_side == link_side_t::wait ) ||
			       ( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && link.m_gates[ 0 ].m_name[ 0 ] ) ||
			       ( link.m_kind == link_kind_t::gel && link.m_source.m_name[ 0 ] );
		}

		// the gate whose entity a link reads (reads_entity).
		const demos::gate_t& read_gate( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::gel ? link.m_source : link.m_gates[ 0 ];
		}

		// an event (a press group's logic heard, a gel link's source
		// having run), and the runner's portal before a sprayer press (they pass
		// its place long before the block), is kept once seen; a state is read
		// again each tick.
		bool kept( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal ||
			       ( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !link.m_gates[ 0 ].m_name[ 0 ] );
		}

		// the runner's field that says they touch a thing of a kind; null for
		// one told by their place alone.
		const char* touch_field( thing_kind_t kind ) noexcept {
			switch( kind ) {
			case thing_kind_t::bridge:
			case thing_kind_t::body:
				return "m_hGroundEntity";
			case thing_kind_t::funnel:
				return "m_PortalLocal.m_hTractorBeam";
			case thing_kind_t::object:
				return "m_hAttachedObject";
			case thing_kind_t::portals:
			case thing_kind_t::gate:
				break;
			}
			return nullptr;
		}

		body_reason_t tie_reason( tie_kind_t kind ) noexcept {
			return kind == tie_kind_t::keep   ? body_reason_t::keep
			       : kind == tie_kind_t::sync ? body_reason_t::sync
			                                  : body_reason_t::ready;
		}
	}

	// what a link is about, for the log: its gate's name, its press
	// group's logic, or nothing.
	const char* Replay::link_name( const link_t& link ) const noexcept {
		if( link.m_source.m_name[ 0 ] )
			return link.m_source.m_name;
		if( link.m_gates[ 0 ].m_name[ 0 ] )
			return link.m_gates[ 0 ].m_name;
		return link.m_target;
	}

	std::int32_t Replay::run_tick( std::int32_t server_tick ) const noexcept {
		return static_cast< std::int32_t >( std::floor( track_at( server_tick ) ) );
	}

	double Replay::track_at( std::int32_t server_tick ) const noexcept {
		const double start = static_cast< double >( m_demo.m_run_start );
		if( m_track_tick < 0 )
			return start + static_cast< double >( server_tick - m_start_tick );
		if( server_tick >= m_track_tick )
			return start + std::min( m_into + m_rate * static_cast< double >( server_tick - m_track_tick ),
			                         std::max( m_stop, m_into ) );
		const std::size_t slot = static_cast< std::size_t >( server_tick ) % track_history;
		if( m_ring_ticks[ slot ] == server_tick )
			return start + m_ring[ slot ];
		return start + m_into - static_cast< double >( m_track_tick - server_tick );
	}

	void Replay::hold( std::int32_t tick, std::int32_t ticks ) {
		m_holds.push_back( { tick, ticks, {} } );
	}

	bool Replay::next_stop( double& into, std::size_t& link, std::size_t& held ) const noexcept {
		const double track = static_cast< double >( m_demo.m_run_start ) + m_into;
		double       stop  = no_stop;
		link = held = no_link;
		for( std::size_t index = 0; !m_exact && index < m_demo.m_links.size( ); ++index ) {
			const std::int32_t block = m_demo.m_links[ index ].m_block;
			if( m_states[ index ].m_free || m_live[ index ].m_unreadable ||
			    static_cast< double >( block ) < track - 1e-6 || block >= stop )
				continue;
			stop = block;
			link = index;
		}
		for( std::size_t index = 0; index < m_holds.size( ); ++index ) {
			const test_hold_t& hold = m_holds[ index ];
			if( hold.m_state.m_free || static_cast< double >( hold.m_tick ) < track - 1e-6 || hold.m_tick >= stop )
				continue;
			stop = hold.m_tick;
			link = no_link;
			held = index;
		}
		into = stop - static_cast< double >( m_demo.m_run_start );
		return stop < no_stop;
	}

	std::int32_t Replay::live_portal( std::int32_t slot, std::int32_t portal, std::int32_t server_tick ) {
		std::int32_t& index = m_portals[ slot ][ portal - 1 ];
		// none yet (no portal gun): looked for again once a second.
		std::int32_t& looked = m_portals_looked[ slot ][ portal - 1 ];
		if( index == -2 || ( index < 0 && server_tick - looked >= 60 ) ) {
			index  = linked_portal( m_sources.m_entity, m_sources.m_context, slot, portal );
			looked = server_tick;
		}
		return index;
	}

	bool Replay::portals_serve( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit ) {
		server_entity_t    one{ }, two{ };
		const std::int32_t first = live_portal( slot, 1, m_last_tick ), second = live_portal( slot, 2, m_last_tick );
		const bool has_one = first >= 0 && m_sources.m_entity( m_sources.m_context, first, one ) && one.m_placed;
		const bool has_two = second >= 0 && m_sources.m_entity( m_sources.m_context, second, two ) && two.m_placed;
		// a link of one portal (no exit): that one placed is enough.
		if( !exit.m_name[ 0 ] )
			return ( has_one && serves( entry, one.m_position ) ) || ( has_two && serves( entry, two.m_position ) );
		return has_one && has_two &&
		       ( ( serves( entry, one.m_position ) && serves( exit, two.m_position ) ) ||
		         ( serves( entry, two.m_position ) && serves( exit, one.m_position ) ) );
	}

	bool Replay::portals_shift( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
	                            vector_t& out ) {
		server_entity_t    one{ }, two{ };
		const std::int32_t first = live_portal( slot, 1, m_last_tick ), second = live_portal( slot, 2, m_last_tick );
		if( first < 0 || second < 0 || !m_sources.m_entity( m_sources.m_context, first, one ) || !one.m_placed ||
		    !m_sources.m_entity( m_sources.m_context, second, two ) || !two.m_placed )
			return false;
		vector_t   ahead[ 2 ]{ }, back[ 2 ]{ };
		const bool forth = portal_shift( entry, one.m_position, ahead[ 0 ] ) &&
		                   portal_shift( exit, two.m_position, ahead[ 1 ] );
		const bool around = portal_shift( entry, two.m_position, back[ 0 ] ) &&
		                    portal_shift( exit, one.m_position, back[ 1 ] );
		const auto most = []( const vector_t( &shifts )[ 2 ] ) {
			return std::max( apart( shifts[ 0 ], { } ), apart( shifts[ 1 ], { } ) );
		};
		if( !forth && !around )
			return false;
		const auto& best = forth && ( !around || most( ahead ) <= most( back ) ) ? ahead : back;
		in               = best[ 0 ];
		out              = best[ 1 ];
		return true;
	}

	std::int32_t Replay::handle_of( std::int32_t entity, const char* field ) const {
		std::int64_t value{ -1 };
		return entity >= 0 && m_sources.m_field && m_sources.m_field( m_sources.m_context, entity, field, value )
		           ? static_cast< std::int32_t >( value )
		           : -1;
	}

	bool Replay::from_pair( std::int32_t entity, std::int32_t slot ) {
		const std::int32_t source = handle_of( entity, "m_hSourcePortal" );
		return source >= 0 &&
		       ( source == live_portal( slot, 1, m_last_tick ) || source == live_portal( slot, 2, m_last_tick ) );
	}

	// the places the recording had the pair, not our live portals: a shot
	// that lands a tick after the runner went through still counts, and a
	// trip through the pair before it doesn't. a pair of ours that stands beside
	// the recording's counts where it is.
	bool Replay::went_through( const touch_t& touch, std::int32_t slot, std::int32_t ran ) {
		const vector_t& from = m_runner_before;
		const vector_t& to   = m_watched.m_position;
		if( !m_runner_before_known || apart( from, to ) <= jump_reach * static_cast< float >( ran ) )
			return false;
		const auto by = []( const vector_t& place, const demos::gate_t& gate, const vector_t& shift ) {
			return apart( place, offset_by( gate.m_position, shift ) ) <= gate_reach;
		};
		const demos::gate_t& one  = touch.m_gates[ 0 ];
		const demos::gate_t& two  = touch.m_gates[ 1 ];
		const auto           went = [ & ]( const vector_t& at_one, const vector_t& at_two ) {
            return ( by( from, one, at_one ) && by( to, two, at_two ) ) ||
                   ( by( from, two, at_two ) && by( to, one, at_one ) );
		};
		vector_t in{ }, out{ };
		return went( in, out ) || ( portals_shift( slot, one, two, in, out ) && went( in, out ) );
	}

	bool Replay::against_bridge( std::int32_t slot, bool was, std::int32_t ran ) {
		std::int32_t bridges[ max_bridges ];
		std::size_t  count{ };
		for( const std::int32_t bridge : m_bridges ) {
			if( from_pair( bridge, slot ) )
				bridges[ count++ ] = bridge;
		}
		if( count == 0 || !m_sources.m_sweep )
			return false;
		const auto meets_one = [ & ]( const vector_t& from, const vector_t& to, const vector_t& mins,
		                              const vector_t& maxs ) {
			sweep_t met{ };
			return m_sources.m_sweep( m_sources.m_context, from, to, mins, maxs, bridges, count, -1, met ) &&
			       ( met.m_hit || met.m_start_solid );
		};
		const vector_t& at   = m_watched.m_position;
		const float     half = hull_half + touch_live,
		            top      = ( m_watched.m_ducked ? ducked_height : player_height ) + touch_live;
		// a portal trip isn't a way through what is between the two.
		const bool walked = m_runner_before_known &&
		                    apart( m_runner_before, at ) <= jump_reach * static_cast< float >( ran );
		// down as far as the body looks for its floor: our portals land some units off the run's, so do the bridges.
		return meets_one( walked ? m_runner_before : at, at, { -half, -half, -floor_under }, { half, half, top } ) ||
		       ( was && meets_one( at, { at.m_x, at.m_y, at.m_z - max_drop }, { -hull_half, -hull_half, 0.0f },
		                           { hull_half, hull_half, 1.0f } ) );
	}

	bool Replay::in_funnel( std::int32_t slot ) {
		const std::int32_t trigger = handle_of( 2 - m_slot, touch_field( thing_kind_t::funnel ) );
		if( trigger < 0 )
			return false;
		// the trigger doesn't know its portal, its stretch does.
		if( trigger != m_funnel_ridden ||
		    ( m_funnel_stretch >= 0 && handle_of( m_funnel_stretch, "m_hTractorBeamTrigger" ) != trigger ) ) {
			m_funnel_ridden  = trigger;
			m_funnel_stretch = -1;
			server_entity_t found{ };
			for( std::int32_t index = 1; m_funnel_stretch < 0 && m_sources.m_entity && index < max_entity_index;
			     ++index ) {
				if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class &&
				    std::strcmp( found.m_class, "projected_tractor_beam_entity" ) == 0 &&
				    handle_of( index, "m_hTractorBeamTrigger" ) == trigger )
					m_funnel_stretch = index;
			}
		}
		return from_pair( m_funnel_stretch, slot );
	}

	bool Replay::against_partner( bool was ) const {
		const vector_t&              at     = m_watched.m_position;
		const vector_t&              own    = m_player_at;
		const demos::runner_state_t* state  = demos::runner_at( m_demo.m_runner_states,
		                                                        static_cast< std::int32_t >( std::floor( track( ) ) ) );
		const float                  height = ( state && state->m_ducked ? ducked_height : player_height );
		const float                  across = std::max( std::fabs( at.m_x - own.m_x ), std::fabs( at.m_y - own.m_y ) );
		const float                  above  = at.m_z - ( own.m_z + height );
		if( across <= 2.0f * hull_half + touch_live && above <= touch_live &&
		    own.m_z - ( at.m_z + ( m_watched.m_ducked ? ducked_height : player_height ) ) <= touch_live )
			return true;
		return was && across <= 2.0f * hull_half && above > 0.0f;
	}

	std::int32_t Replay::our_object( std::int32_t entity ) const noexcept {
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == entity && held.m_ours >= 0 )
				return held.m_ours;
		}
		for( const partner_drop_t& drop : m_demo.m_drops ) {
			if( drop.m_entity == entity && drop.m_ours >= 0 )
				return drop.m_ours;
		}
		return entity;
	}

	bool Replay::touches( const touch_t& touch, bool was, std::int32_t ran ) {
		if( !m_watched.m_known )
			return false;
		// the partner's pair, or their own that it takes down.
		const std::int32_t slot = of_runner( m_demo, touch ) ? 1 - m_slot : m_slot;
		// on the ground they are on what the game says; in the air, against what they met.
		switch( touch.m_kind ) {
		case thing_kind_t::portals:
			return went_through( touch, slot, ran );
		case thing_kind_t::bridge:
			return m_watched.m_grounded ? from_pair( handle_of( 2 - m_slot, touch_field( touch.m_kind ) ), slot )
			                            : against_bridge( slot, was, ran );
		case thing_kind_t::funnel:
			return in_funnel( slot );
		case thing_kind_t::gate:
			return meets( touch.m_volume, m_watched.m_position );
		case thing_kind_t::body:
			return m_watched.m_grounded ? handle_of( 2 - m_slot, touch_field( touch.m_kind ) ) == m_slot + 1
			                            : against_partner( was );
		case thing_kind_t::object:
			return holds( 1 - m_slot, our_object( touch.m_entity ) );
		}
		return false;
	}

	void Replay::watch_ties( std::int32_t server_tick ) {
		// the tick it is asked for a step from: a tie is followed before it is asked.
		const std::int32_t tick = run_tick( server_tick );
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			tie_state_t&       state = m_tie_states[ index ];
			const std::int32_t from  = there_from( m_demo, tie.m_touch );
			if( state.m_over || tick < std::min( tie.m_block, from ) || tick > last_held( tie ) )
				continue;
			const bool touched = state.m_touched;
			// its pair was up and the runner's own shot took it down: nothing is left to keep.
			if( tie.m_kind == tie_kind_t::keep && tick >= from && tie.m_touch.m_gates[ 1 ].m_name[ 0 ] &&
			    !of_runner( m_demo, tie.m_touch ) ) {
				const bool there = portals_serve( m_slot, tie.m_touch.m_gates[ 0 ], tie.m_touch.m_gates[ 1 ] );
				state.m_over     = state.m_there && !there;
				state.m_there    = there;
			}
			follow_tie( m_demo, tie, m_watched,
			            tick >= from &&
			                touches( tie.m_touch, state.m_touching, std::max( server_tick - m_track_tick, 1 ) ),
			            state );
			if( !touched && ( state.m_touched || state.m_over ) )
				console_detail(
				    "[p2sr] %s: at track tick %d (server tick %d) the runner %s its %s, theirs at run tick %d\n",
				    m_name, tick, server_tick, state.m_touched ? "touches" : "did without",
				    thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first );
		}
	}

	bool Replay::hands_over( std::int32_t entity ) const noexcept {
		for( std::size_t index = 0; !m_exact && index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			const tie_state_t& state = m_tie_states[ index ];
			if( tie.m_kind == tie_kind_t::keep && tie.m_touch.m_kind == thing_kind_t::object &&
			    tie.m_touch.m_entity == entity && !state.m_touched && !state.m_over &&
			    track( ) >= static_cast< double >( tie.m_touch.m_made ) &&
			    track( ) <= static_cast< double >( tie.m_block ) )
				return true;
		}
		return false;
	}

	bool Replay::passes( std::size_t index ) {
		const link_t&   link   = m_demo.m_links[ index ];
		link_live_t&    live   = m_live[ index ];
		const bool      runner = m_watched.m_known;
		const vector_t& at     = m_watched.m_position;
		const auto      near   = [ & ]( const vector_t& place, float reach ) {
            return runner && apart( at, place ) <= reach + hull_half;
		};
		switch( link.m_kind ) {
		case link_kind_t::portal:
			return portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) ||
			       ( link.m_reach >= 0.0f && near( link.m_place, link.m_reach ) );
		case link_kind_t::gate: {
			if( link.m_side == link_side_t::ready )
				return near( link.m_place, link.m_reach );
			const demos::gate_t& gate = link.m_gates[ 0 ];
			std::int64_t         value{ };
			if( !m_sources.m_field ||
			    !m_sources.m_field( m_sources.m_context, live.m_entity.m_index, field_name( gate.m_prop ), value ) )
				return false;
			for( std::int32_t at_value = 0; at_value < gate.m_value_count && at_value < 4; ++at_value ) {
				if( gate.m_values[ at_value ] == value )
					return true;
			}
			return false;
		}
		case link_kind_t::press:
			if( link.m_reach >= 0.0f )
				return near( link.m_place, link.m_reach );
			if( link.m_gates[ 0 ].m_name[ 0 ] ) {
				watch( live.m_entity, link.m_gates[ 0 ].m_name, m_last_tick );
				return live.m_entity.m_moving;
			}
			return m_states[ index ].m_since >= 0;
		case link_kind_t::object:
			return link.m_reach >= 0.0f ? near( link.m_place, link.m_reach )
			                            : coming( link.m_place, std::max( link.m_near, match_reach ) );
		case link_kind_t::gel: {
			// its source ran: the sprayer on with the runner's pair where the
			// recording's was (none of the runner's: the sprayer alone). gel
			// blobs land elsewhere each run, so not the gel at the place; that
			// only as a fast pass, when it is there already.
			std::int64_t active{ };
			if( link.m_source.m_name[ 0 ] && m_sources.m_field &&
			    m_sources.m_field( m_sources.m_context, live.m_entity.m_index, "m_bActive", active ) && active != 0 &&
			    ( !link.m_gates[ 0 ].m_name[ 0 ] ||
			      portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) ) )
				return true;
			std::int32_t power{ };
			return m_sources.m_paint && m_sources.m_paint( m_sources.m_context, link.m_place, power ) &&
			       power == link.m_power;
		}
		}
		return false;
	}

	bool Replay::readable( const tie_t& tie ) {
		const char* const field = touch_field( tie.m_touch.m_kind );
		server_entity_t   runner{ };
		std::int64_t      value{ };
		return tie.m_kind != tie_kind_t::keep || !field ||
		       ( m_sources.m_field &&
		         ( !m_sources.m_entity || !m_sources.m_entity( m_sources.m_context, 2 - m_slot, runner ) ||
		           m_sources.m_field( m_sources.m_context, 2 - m_slot, field, value ) ) );
	}

	void Replay::look_up( bool keep_rest ) {
		m_portals[ 0 ][ 0 ] = m_portals[ 0 ][ 1 ] = m_portals[ 1 ][ 0 ] = m_portals[ 1 ][ 1 ] = -2;
		m_funnel_ridden = m_funnel_stretch = -1;
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t& tie = m_demo.m_ties[ index ];
			if( m_tie_states[ index ].m_over || readable( tie ) )
				continue;
			m_tie_states[ index ].m_over = true;
			console_detail( "[p2sr] %s: the runner's touch of its %s at run tick %d can't be read in this game, so it "
			                "keeps nothing for them: no %s\n",
			                m_name, thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first,
			                touch_field( tie.m_touch.m_kind ) );
		}
		m_lasers.assign( m_demo.m_strikes.size( ), { } );
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t&        link = m_demo.m_links[ index ];
			link_live_t&         live = m_live[ index ];
			const demos::gate_t& gate = read_gate( link );
			live.m_unreadable         = false;
			const char*  why          = nullptr;
			std::int32_t power{ };
			if( link.m_kind == link_kind_t::gel &&
			    ( !m_sources.m_paint || !m_sources.m_paint( m_sources.m_context, link.m_place, power ) ) ) {
				why = "the game's gel can't be read";
			} else if( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !gate.m_name[ 0 ] &&
			           !link.m_target[ 0 ] ) {
				why = "its press group's logic has no name to hear";
			} else if( reads_entity( link ) && m_sources.m_entity ) {
				find_ours( live.m_entity, gate.m_entity, gate.m_name, keep_rest );
				std::int64_t value{ };
				if( live.m_entity.m_index < 0 )
					why = "nothing of ours has its name";
				else if( link.m_kind != link_kind_t::press &&
				         ( !m_sources.m_field || !field_name( gate.m_prop ) ||
				           !m_sources.m_field( m_sources.m_context, live.m_entity.m_index, field_name( gate.m_prop ),
				                               value ) ) )
					why = "the game hasn't its field";
			} else if( reads_entity( link ) ) {
				why = "the game's entities can't be read";
			}
			if( !why )
				continue;
			live.m_unreadable = true;
			console_detail( "[p2sr] %s: its %s %s link at track tick %d (%s) can't be read in this game, so it isn't "
			                "waited for: %s\n",
			                m_name, link_kind_name( link.m_kind ), link_side_name( link.m_side ), link.m_block,
			                link_name( link ), why );
		}
	}

	void Replay::find_ours( watched_t& ours, std::int32_t recorded, const char* name, bool keep_rest ) {
		const watched_t was = ours;
		ours                = { };
		server_entity_t found{ };
		if( recorded > 0 && m_sources.m_entity && m_sources.m_entity( m_sources.m_context, recorded, found ) &&
		    found.m_name && equal_without_case( found.m_name, name ) ) {
			ours.m_index      = recorded;
			ours.m_rest       = found.m_position;
			ours.m_rest_angle = found.m_angles;
		} else {
			watch( ours, name, m_last_tick );
		}
		if( keep_rest && was.m_index >= 0 ) {
			ours.m_rest       = was.m_rest;
			ours.m_rest_angle = was.m_rest_angle;
		}
	}

	void Replay::look_up_body( bool keep_rest ) {
		m_bridges_looked = -1;
		m_bridges.reserve( max_bridges );
		m_gate_indices.clear( );
		m_gate_entities.assign( m_demo.m_gates.size( ), { nullptr, 0 } );
		for( const demos::carrier_use_t& use : m_demo.m_carriers ) {
			const demos::gate_t* projector = gate_of( m_demo.m_gates, demos::gate_kind_t::projector, use.m_projector,
			                                          use.m_tick );
			if( projector )
				find_ours( m_gate_live[ static_cast< std::size_t >( projector - m_demo.m_gates.data( ) ) ],
				           projector->m_entity, projector->m_name, keep_rest );
		}
		// a door whose model moves collides through entities of its own, one for
		// each bone and without a name: each with its owner.
		std::vector< std::pair< std::int32_t, std::int32_t > > parts;
		server_entity_t                                        found{ };
		for( std::int32_t entity = 1; m_sources.m_entity && m_sources.m_field && entity < max_entity_index; ++entity ) {
			std::int64_t owner{ };
			if( m_sources.m_entity( m_sources.m_context, entity, found ) && found.m_class &&
			    std::strcmp( found.m_class, "phys_bone_follower" ) == 0 &&
			    m_sources.m_field( m_sources.m_context, entity, "m_hOwnerEntity", owner ) )
				parts.push_back( { entity, static_cast< std::int32_t >( owner ) } );
		}
		std::vector< std::size_t > first( m_demo.m_gates.size( ), 0 );
		for( const body_item_t& item : m_demo.m_items ) {
			if( item.m_state < 0 )
				continue;
			const auto                  state  = static_cast< std::size_t >( item.m_state );
			const demos::gate_change_t& change = m_demo.m_gate_changes[ state ];
			find_ours( m_change_live[ state ], change.m_entity, change.m_name, keep_rest );
			// after a loaded savestate, what it is already in is old enough.
			if( keep_rest && gate_open( change, 0 ) )
				m_change_live[ state ].m_moved = std::numeric_limits< std::int32_t >::min( ) / 2;
			if( item.m_kind != body_item_kind_t::gate )
				continue;
			const auto           index = static_cast< std::size_t >( item.m_gates[ 0 ] );
			const demos::gate_t& gate  = m_demo.m_gates[ index ];
			if( m_gate_entities[ index ].m_count > 0 )
				continue;
			first[ index ] = m_gate_indices.size( );
			for( std::int32_t entity = 1; m_sources.m_entity && entity < max_entity_index; ++entity ) {
				if( m_sources.m_entity( m_sources.m_context, entity, found ) && found.m_name &&
				    names_part( gate, found.m_name ) )
					m_gate_indices.push_back( entity );
			}
			const std::size_t named = m_gate_indices.size( );
			for( const auto& [ part, owner ] : parts ) {
				if( std::find( m_gate_indices.data( ) + first[ index ], m_gate_indices.data( ) + named, owner ) !=
				    m_gate_indices.data( ) + named )
					m_gate_indices.push_back( part );
			}
			m_gate_entities[ index ].m_count = m_gate_indices.size( ) - first[ index ];
			console_detail( "[p2sr] %s: %zu entities of ours are its %s %s\n", m_name, m_gate_entities[ index ].m_count,
			                demos::gate_kind_name( gate.m_kind ), gate.m_name );
		}
		for( std::size_t index = 0; index < first.size( ); ++index )
			m_gate_entities[ index ].m_indices = m_gate_indices.data( ) + first[ index ];
	}

	bool Replay::gate_open( const demos::gate_change_t& state, std::int32_t age ) {
		watched_t& ours = m_change_live[ static_cast< std::size_t >( &state - m_demo.m_gate_changes.data( ) ) ];
		if( state.m_kind == demos::gate_kind_t::mover ) {
			watch( ours, state.m_name, m_last_tick );
		} else {
			std::int64_t value{ };
			if( ours.m_index < 0 || !field_name( state.m_prop ) || !m_sources.m_field ||
			    !m_sources.m_field( m_sources.m_context, ours.m_index, field_name( state.m_prop ), value ) )
				return true;
			if( value == state.m_value && !ours.m_moving )
				ours.m_moved = m_last_tick;
			ours.m_moving = value == state.m_value;
		}
		// a packet's tick, and the press that began it in our game, are off by a few ticks.
		return ours.m_index < 0 || ( ours.m_moving && m_last_tick - ours.m_moved + max_step >= age );
	}

	bool Replay::carrier_serves( const demos::carrier_use_t& use ) {
		const std::vector< demos::gate_t >& gates = m_demo.m_gates;
		const demos::gate_t* projector = gate_of( gates, demos::gate_kind_t::projector, use.m_projector, use.m_tick );
		if( projector ) {
			const std::int32_t ours = m_gate_live[ static_cast< std::size_t >( projector - gates.data( ) ) ].m_index;
			std::int64_t       on{ };
			if( ours >= 0 && m_sources.m_field &&
			    m_sources.m_field( m_sources.m_context, ours, field_name( projector->m_prop ), on ) && on == 0 )
				return false;
		}
		const demos::gate_t* exit =
		    use.m_source < 0 ? nullptr : gate_of( gates, demos::gate_kind_t::portal, use.m_source, use.m_tick );
		const demos::gate_t* entry = exit ? paired( gates, *exit, use.m_tick ) : nullptr;
		return !entry || portals_serve( 0, *entry, *exit ) || portals_serve( 1, *entry, *exit );
	}

	bool Replay::robots_collide( ) const {
		return m_watched.m_known &&
		       ( !m_sources.m_players_collide || m_sources.m_players_collide( m_sources.m_context ) );
	}

	// a bridge that goes is gone from the sweep at once; a new one is looked
	// for once a second and when a portal is placed.
	body_entities_t Replay::bridges( ) {
		if( m_bridges_looked < 0 || m_last_tick - m_bridges_looked >= 60 ) {
			m_bridges_looked = m_last_tick;
			m_bridges.clear( );
			server_entity_t found{ };
			for( std::int32_t index = 1;
			     m_sources.m_entity && index < max_entity_index && m_bridges.size( ) < max_bridges; ++index ) {
				if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class &&
				    std::strcmp( found.m_class, "projected_wall_entity" ) == 0 )
					m_bridges.push_back( index );
			}
		}
		return { m_bridges.data( ), m_bridges.size( ) };
	}

	body_world_t Replay::body_world( ) {
		body_world_t world{ };
		world.m_context = this;
		world.m_sweep   = []( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
                            const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
                            sweep_t& out ) {
            const replay_sources_t& sources = static_cast< Replay* >( context )->m_sources;
            return sources.m_sweep( sources.m_context, from, to, mins, maxs, only, count, skip, out );
		};
		world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
			Replay& replay = *static_cast< Replay* >( context );
			return replay.portals_serve( 0, entry, exit ) || replay.portals_serve( 1, entry, exit );
		};
		world.m_carrier_serves = []( void* context, const demos::carrier_use_t& use ) {
			return static_cast< Replay* >( context )->carrier_serves( use );
		};
		world.m_gate_open = []( void* context, const demos::gate_change_t& state, std::int32_t age ) {
			return static_cast< Replay* >( context )->gate_open( state, age );
		};
		world.m_portal_near = []( void* context, const vector_t& place, float reach ) {
			Replay& replay = *static_cast< Replay* >( context );
			for( std::int32_t slot = 0; slot < 2; ++slot ) {
				server_entity_t    one{ }, two{ };
				const std::int32_t first  = replay.live_portal( slot, 1, replay.m_last_tick ),
				                   second = replay.live_portal( slot, 2, replay.m_last_tick );
				if( first >= 0 && second >= 0 && replay.m_sources.m_entity( replay.m_sources.m_context, first, one ) &&
				    one.m_placed && replay.m_sources.m_entity( replay.m_sources.m_context, second, two ) &&
				    two.m_placed &&
				    ( apart( one.m_position, place ) <= reach || apart( two.m_position, place ) <= reach ) )
					return true;
			}
			return false;
		};
		world.m_pair_shift = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
		                         vector_t& out ) {
			Replay& replay = *static_cast< Replay* >( context );
			in = out = { };
			if( replay.portals_serve( 0, entry, exit ) || replay.portals_serve( 1, entry, exit ) )
				return true;
			vector_t   ins[ 2 ]{ }, outs[ 2 ]{ };
			const bool first  = replay.portals_shift( 0, entry, exit, ins[ 0 ], outs[ 0 ] );
			const bool second = replay.portals_shift( 1, entry, exit, ins[ 1 ], outs[ 1 ] );
			const auto most   = [ & ]( std::size_t slot ) {
                return std::max( apart( ins[ slot ], { } ), apart( outs[ slot ], { } ) );
			};
			if( !first && !second )
				return false;
			const std::size_t slot = first && ( !second || most( 0 ) <= most( 1 ) ) ? 0 : 1;
			in                     = ins[ slot ];
			out                    = outs[ slot ];
			return true;
		};
		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );
		world.m_aside_tick      = tick;
		world.m_aside[ 0 ]      = m_aside.m_off;
		world.m_aside[ 1 ]      = m_aside.m_next;
		world.m_way_free        = m_aside.m_free || m_aside.m_through;
		for( const partner_held_t& held : m_demo.m_held ) {
			if( held.m_from <= tick && tick <= held.m_to && held.m_ours >= 0 )
				world.m_held_entity = held.m_ours;
		}
		const std::int32_t behind = m_newest_server < 0 ? 0 : m_last_tick - m_newest_server;
		world.m_trusts            = m_fell == body_reason_t::none;
		world.m_behind            = behind >= 0 && behind <= max_step ? behind : 0;
		world.m_runner            = m_watched;
		world.m_runner_entity     = 2 - m_slot;
		world.m_players_collide   = robots_collide( );
		world.m_bridges           = bridges( );
		world.m_gate_entities     = m_gate_entities.data( );
		return world;
	}

	void Replay::set_aside( const vector_t& off, bool moves ) {
		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );
		if( tick < 0 )
			return;
		m_asides[ static_cast< std::size_t >( tick ) % track_history ] = {
		    tick, off, moves ? offset_by( off, m_aside.m_off, -1.0f ) : vector_t{} };
		m_aside.m_off = off;
	}

	Replay::aside_at_t Replay::aside_at( std::int32_t tick ) const noexcept {
		const aside_at_t& kept = m_asides[ static_cast< std::size_t >( std::max( tick, 0 ) ) % track_history ];
		return kept.m_tick == tick ? kept : aside_at_t{ tick, { }, {} };
	}

	void Replay::clear_aside( ) {
		m_aside = { };
		std::fill( std::begin( m_asides ), std::end( m_asides ), aside_at_t{ -1, { }, {} } );
	}

	void Replay::set_stand( body_reason_t reason, std::int32_t server_tick ) {
		if( reason == m_stand )
			return;
		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );
		if( reason != body_reason_t::none )
			console_detail( "[p2sr] %s: its body stands at track tick %d (server tick %d): %s\n", m_name, tick,
			                server_tick, body_reason_name( reason ) );
		else
			console_detail( "[p2sr] %s: its body goes on from track tick %d after %d ticks (%s)\n", m_name, tick,
			                m_stood, body_reason_name( m_stand ) );
		if( m_stand == body_reason_t::none )
			m_stood = 0;
		m_stand = reason;
		if( stand_tie( ) >= 0 ) {
			const tie_t& tie = m_demo.m_ties[ static_cast< std::size_t >( stand_tie( ) ) ];
			console_detail( "[p2sr] %s: a %s tie on its %s holds it, for the runner's touch at run tick %d\n", m_name,
			                tie_kind_name( tie.m_kind ), thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first );
		}
	}

	void Replay::hold_view( ) {
		vector_t view{ };
		if( view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), track( ), view ) )
			m_idle_now = m_idle_run = idle_view( view );
		m_idling      = true;
		m_idle_easing = 0;
	}

	void Replay::let_go( body_reason_t reason, std::int32_t server_tick ) {
		if( m_fell != body_reason_t::none )
			return;
		console_detail( "[p2sr] %s: its body is released at track tick %d (server tick %d): %s\n", m_name,
		                static_cast< std::int32_t >( std::floor( track( ) ) ), server_tick,
		                body_reason_name( reason ) );
		m_fell         = reason;
		m_placed_known = false;
		hold_view( );
		set_stand( reason, server_tick );
	}

	void Replay::advance( std::int32_t server_tick, const player_state_t& player ) {
		if( m_track_tick < 0 ) {
			m_track_tick = m_start_tick;
			m_into       = 0.0;
		}
		const std::int32_t ran   = std::max( server_tick - m_track_tick, 0 );
		const double       start = static_cast< double >( m_demo.m_run_start );
		double             track = start + m_into;

		if( !m_exact ) {
			watch_ties( server_tick );
			// 1, 2: watch the links near the track; free those whose check is
			// old enough.
			for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
				const link_t& link  = m_demo.m_links[ index ];
				link_state_t& state = m_states[ index ];
				if( state.m_free || m_live[ index ].m_unreadable )
					continue;
				const bool near   = std::fabs( static_cast< double >( link.m_block ) - track ) <= ramp_ticks;
				const bool stands = link.m_side == link_side_t::ready && track >= static_cast< double >( link.m_made );
				// a gate wait's lag is the gate's age: watched from the
				// recording's p, or one switched well before the partner came
				// near holds it in the open.
				const bool made = link.m_side == link_side_t::wait && link.m_kind == link_kind_t::gate &&
				                  link.m_lag > 0 && track >= static_cast< double >( link.m_made );
				// a gel link's sprayer runs on the runner's clock, maybe long
				// before the partner comes near, as does the portal before its
				// press: watched from the start.
				const bool sprays = link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal;
				if( near || stands || made || sprays ) {
					if( kept( link ) ) {
						if( state.m_since < 0 && passes( index ) )
							state.m_since = server_tick;
					} else {
						state.m_since = passes( index ) ? ( state.m_since < 0 ? server_tick : state.m_since ) : -1;
					}
				}
				if( state.m_since >= 0 && server_tick - state.m_since >= link.m_lag ) {
					state.m_free = true;
					if( state.m_blocked > 0 )
						console_detail(
						    "[p2sr] %s: goes on from track tick %d after %d ticks standing for its %s %s link\n",
						    m_name, link.m_block, state.m_blocked, link_kind_name( link.m_kind ),
						    link_side_name( link.m_side ) );
				}
			}

			// 3: the recording's loitering before the next link, once it is
			// free, skipped only to take back lateness: never past the
			// recording's time (into on time before this tick plays).
			std::int32_t next = -1;
			for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
				const std::int32_t block = m_demo.m_links[ index ].m_block;
				if( !m_live[ index ].m_unreadable && static_cast< double >( block ) > track &&
				    ( next < 0 || block < next ) )
					next = block;
			}
			bool         free   = next >= 0 && m_fell == body_reason_t::none;
			std::int32_t loiter = std::numeric_limits< std::int32_t >::min( );
			for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
				if( m_demo.m_links[ index ].m_block != next || m_live[ index ].m_unreadable )
					continue;
				free   = free && m_states[ index ].m_free;
				loiter = std::max( loiter, m_demo.m_links[ index ].m_loiter );
			}
			const bool holds_before = std::any_of( m_holds.begin( ), m_holds.end( ), [ & ]( const test_hold_t& hold ) {
				return !hold.m_state.m_free && hold.m_tick >= track && hold.m_tick <= next;
			} );
			double     on_time      = std::min( static_cast< double >( next ) - start,
			                                    static_cast< double >( m_track_tick - m_start_tick ) );
			// never past a tie: what it does after one may end what the runner uses.
			for( const tie_t& tie : m_demo.m_ties ) {
				if( static_cast< double >( last_held( tie ) ) >= track )
					on_time = std::min( on_time, std::max( static_cast< double >( tie.m_block ), track ) - start );
			}
			// beside its path it has its way to walk first.
			if( next >= 0 && free && !holds_before && apart( m_aside.m_off, { } ) == 0.0f &&
			    track >= static_cast< double >( loiter ) && on_time > m_into ) {
				console_detail( "[p2sr] %s: skips its recording's loitering from track tick %.1f to %.1f\n", m_name,
				                track, start + on_time );
				m_into = on_time;
				track  = start + on_time;
			}
		}

		// 4: the rate, from the first link it may not pass.
		const bool   stood = m_rate <= 0.0;
		double       stop{ };
		std::size_t  link{ }, held{ };
		const bool   stops = next_stop( stop, link, held );
		const double away  = stops ? stop - m_into : no_stop;
		// full speed up to its block tick, and standing there (AT9).
		m_rate = stops && away <= 0.0 ? 0.0 : 1.0;
		// since when a door is as the run's was: watched from the run's own change on.
		for( const body_item_t& item : m_demo.m_items ) {
			if( !m_exact && item.m_state >= 0 && track < static_cast< double >( item.m_tick ) &&
			    track + ran >= static_cast< double >(
			                       m_demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick ) )
				gate_open( m_demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ], 0 );
		}
		// off its track: what it stood on went, also while a link holds
		// it there, or never came. a lift may come a few ticks later than the
		// run's: the map's button that starts it thinks every 6 (Propulsion
		// Retrieval). released in the air it takes the same jump up again where
		// that leaves it once its way is free (a bump against the runner), or where
		// it lands as in the run (a bridge that came a tick late): that cost it some
		// ticks, not the jump. never further on than it would be by now.
		const std::int32_t at       = static_cast< std::int32_t >( std::floor( track ) );
		body_world_t       world    = m_exact ? body_world_t{ } : body_world( );
		const bool         on_track = !m_exact && m_fell == body_reason_t::none;
		const bool         floor    = !on_track || floor_there( m_demo, at, world );
		const bool on_ground = on_track && at >= 0 && static_cast< std::size_t >( at ) < m_demo.m_on_ground.size( ) &&
		                       m_demo.m_on_ground[ static_cast< std::size_t >( at ) ];
		m_floorless = floor || !stood ? 0 : m_floorless + ran;
		m_floored   = on_ground && ( floor || m_floored );
		if( m_floorless > ( m_floored ? 0 : outcome_late ) )
			let_go( rests_at( m_demo, at ) ? body_reason_t::funnel : body_reason_t::floor, server_tick );
		if( m_fell != body_reason_t::none ) {
			const double most = std::min( track + m_stood, start + ( stops ? stop : no_stop ) );
			// on a landing whose floor came too late: from its last tick in the air on.
			const auto lands = [ & ]( std::int32_t tick ) {
				return static_cast< std::size_t >( tick ) < m_demo.m_on_ground.size( ) &&
				       m_demo.m_on_ground[ static_cast< std::size_t >( tick ) ] && !rests_at( m_demo, tick );
			};
			std::int32_t from{ at };
			while( m_fell == body_reason_t::floor && from > std::max( at - max_step, 0 ) && lands( from ) &&
			       floor_there( m_demo, at, world ) )
				--from;
			const std::int32_t up = takes_up( m_demo, from >= 0 && lands( from ) ? at : from,
			                                  static_cast< std::int32_t >( std::floor( most ) ), player.m_position,
			                                  player.m_grounded, world );
			if( up >= 0 ) {
				console_detail( "[p2sr] %s: its body takes its jump up again at track tick %d (server tick %d)\n",
				                m_name, up, server_tick );
				m_into         = static_cast< double >( up ) - start;
				track          = start + m_into;
				m_command_tick = -1;
				m_asked        = -1.0;
				m_fell         = body_reason_t::none;
				// back a tick or two, but no savestate: what it did stays done.
				m_outcome_tick = std::min( m_outcome_tick, up );
				m_signal_tick  = std::min( m_signal_tick, up );
				m_drop_tick    = std::min( m_drop_tick, up );
				clear_aside( );
				set_stand( body_reason_t::none, server_tick );
			}
		}
		if( m_fell != body_reason_t::none )
			m_rate = 0.0;
		// a strike on what the run held comes on our laser's think as on the run's.
		if( !m_exact && m_rate > phase_rate && off_phase( track ) ) {
			m_rate = phase_rate;
			console_detail( "[p2sr] %s: slows at track tick %.1f to strike on its laser's think\n", m_name, track );
		}
		m_stop = stops ? stop : no_stop;

		// 5: play. a body takes one step after the other, each only if our game
		// lets it now (next_step); in the air it is released where it can't. while it
		// stood, it was given no commands: it starts with the next one.
		// off its track isn't a wait for the runner.
		const bool standing = m_rate <= 0.0 && ran > 0 && m_fell == body_reason_t::none;
		if( m_exact || m_fell != body_reason_t::none ) {
			m_into = std::min( m_into + m_rate * static_cast< double >( ran ), std::max( m_stop, m_into ) );
			set_stand( m_fell, server_tick );
			if( m_stand != body_reason_t::none )
				m_stood += ran;
		} else {
			const double        from       = m_into;
			const aside_state_t from_aside = m_aside;
			const auto          stands     = [ & ]( double into ) {
                // its command is given: the step was free then, and its own shot
                // may have moved its portals since.
                if( into == m_asked )
                    return body_reason_t::none;
                const auto here = static_cast< std::int32_t >( std::floor( start + into ) );
                m_stand_tie     = standing_tie( m_demo, m_watched, here, world.m_behind, m_tie_states );
                if( m_stand_tie >= 0 )
                    return tie_reason( m_demo.m_ties[ static_cast< std::size_t >( m_stand_tie ) ].m_kind );
                // through the player's portals where they are, then the step itself.
                const std::int32_t asked = m_aside.m_asked;
                const auto         began = std::chrono::steady_clock::now( );
                body_step_t        step  = go_aside( m_demo, here, server_tick, m_aside, world );
                if( m_aside.m_item && m_aside.m_asked != asked && m_aside.m_asked == server_tick &&
                    console_details( ) ) {
                    const way_stop_t& stop = m_aside.m_stop;
                    char              why[ 96 ]{ };

                    const double x = static_cast< double >( stop.m_at.m_x ), y = static_cast< double >( stop.m_at.m_y ),
                                 z = static_cast< double >( stop.m_at.m_z );
                    if( !m_aside.m_free )
                        std::snprintf( why, sizeof( why ), "not free: %s at %d, %.0f %.0f %.0f, by %d", stop.m_why,
						                            stop.m_tick, x, y, z, stop.m_entity );
                    console_detail(
                        "[p2sr] %s: at track tick %d (server tick %d) its way through the portals %.0f and %.0f units "
					                 "beside its trip at %d is %s (%.2f ms)\n",
                        m_name, here, server_tick, static_cast< double >( apart( m_aside.m_in, { } ) ),
                        static_cast< double >( apart( m_aside.m_out, { } ) ), m_aside.m_item->m_tick,
                        m_aside.m_free ? "free" : why,
                        std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now( ) - began )
                            .count( ) );
                }
                if( step.m_choice == body_choice_t::go )
                    step = next_step( m_demo, here, world );
                if( step.m_choice != body_choice_t::release )
                    return step.m_reason;
                // our body isn't in the air yet: it doesn't take off.
                if( player.m_grounded ) {
                    m_into  = from;
                    m_aside = from_aside;
                } else
                    let_go( step.m_reason, server_tick );
                return step.m_reason;
			};
			std::int32_t  played{ };
			body_reason_t reason = m_rate > 0.0 ? m_stand : body_reason_t::none;
			for( ; m_rate > 0.0 && played < ran && reason == body_reason_t::none; ++played ) {
				const double next  = std::min( m_into + m_rate, std::max( m_stop, m_into ) );
				const bool   steps = std::floor( start + next ) > std::floor( start + m_into );
				if( steps )
					reason = stands( m_into );
				if( reason != body_reason_t::none )
					break;
				m_into = next;
				if( steps )
					set_aside( m_aside.m_next,
					           !trips_on( m_demo, static_cast< std::int32_t >( std::floor( start + next ) ) ) );
			}
			if( m_rate > 0.0 )
				set_stand( reason, server_tick );
			if( reason != body_reason_t::none ) {
				m_stood += ran - played;
				m_waited += ran - played;
			}
			// the commands of the next ticks are only given when it takes the next
			// step. at a link the wait is the link's; the body says why too.
			if( m_fell == body_reason_t::none && ( m_into < m_stop || m_rate <= 0.0 ) ) {
				reason  = stands( m_into );
				m_asked = reason == body_reason_t::none && m_rate > 0.0 ? m_into : -1.0;
				set_stand( reason, server_tick );
			}
			if( m_stand != body_reason_t::none ) {
				m_rate = 0.0;
				m_stop = m_into;
			}
			// walking, it goes on beside its path with the clock still.
			if( m_rate <= 0.0 && m_fell == body_reason_t::none )
				set_aside( m_stand == body_reason_t::aside ? m_aside.m_next : m_aside.m_off,
				           m_stand == body_reason_t::aside );
		}
		if( standing ) {
			m_waited += ran;
			if( link != no_link ) {
				if( m_states[ link ].m_blocked == 0 ) {
					const link_t& blocked = m_demo.m_links[ link ];
					console_detail( "[p2sr] %s: stands at track tick %d (server tick %d) for its %s %s link (%s)\n",
					                m_name, blocked.m_block, server_tick, link_kind_name( blocked.m_kind ),
					                link_side_name( blocked.m_side ), link_name( blocked ) );
				}
				m_states[ link ].m_blocked += ran;
			} else if( held != no_link ) {
				test_hold_t& hold = m_holds[ held ];
				hold.m_state.m_blocked += ran;
				hold.m_state.m_free = hold.m_state.m_blocked >= hold.m_ticks;
			}
		}
		m_blocked_link = standing && link != no_link ? static_cast< std::int32_t >( link ) : -1;

		m_track_tick                                                              = server_tick;
		m_ring[ static_cast< std::size_t >( server_tick ) % track_history ]       = m_into;
		m_ring_ticks[ static_cast< std::size_t >( server_tick ) % track_history ] = server_tick;
		m_runner_before                                                           = m_watched.m_position;
		m_runner_before_known                                                     = m_watched.m_known;
	}

	bool Replay::off_phase( double track ) {
		for( std::size_t index = 0; m_sources.m_field && index < m_demo.m_strikes.size( ) && index < m_lasers.size( );
		     ++index ) {
			const demos::laser_strike_t& strike = m_demo.m_strikes[ index ];
			if( track < static_cast< double >( strike.m_tick - phase_lead ) ||
			    track >= static_cast< double >( strike.m_tick - 1 ) || !strike.m_name[ 0 ] )
				continue;
			// only once ours is in its hands: slowing before misses a catch in flight.
			if( std::none_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& span ) {
				    return span.m_from <= strike.m_tick && strike.m_tick <= span.m_to && holds( m_slot, span.m_ours );
			    } ) )
				continue;
			watch( m_lasers[ index ], strike.m_name, m_last_tick );
			// the server tick of its next think, after the last tick played.
			std::int64_t next{ };
			if( m_lasers[ index ].m_index < 0 ||
			    !m_sources.m_field( m_sources.m_context, m_lasers[ index ].m_index, "m_nNextThinkTick", next ) ||
			    next <= m_track_tick )
				continue;
			// the track's tick played just before that think, playing on.
			const std::int64_t before = static_cast< std::int64_t >( std::floor( track ) ) + next - 1 - m_track_tick;
			return ( ( before - ( strike.m_tick - 1 ) ) % laser_think_ticks + laser_think_ticks ) % laser_think_ticks !=
			       0;
		}
		return false;
	}

	void Replay::save_clock( clock_save_t& save ) const {
		save.m_kept       = m_start_tick >= 0;
		save.m_start_tick = m_start_tick;
		save.m_track_tick = m_track_tick;
		save.m_into       = m_into;
		save.m_rate       = m_rate;
		save.m_waited     = m_waited;
		save.m_ended      = m_ended;
		save.m_fell       = m_fell;
		save.m_off        = m_aside.m_off;
		save.m_links      = m_states;
		save.m_holds.clear( );
		for( const test_hold_t& hold : m_holds )
			save.m_holds.push_back( hold.m_state );
		save.m_ties = m_tie_states;
	}

	void Replay::load_clock( const clock_save_t& save ) {
		if( !save.m_kept || m_start_tick < 0 || save.m_links.size( ) != m_states.size( ) ||
		    save.m_holds.size( ) != m_holds.size( ) || save.m_ties.size( ) != m_tie_states.size( ) )
			return;
		m_start_tick = save.m_start_tick;
		m_track_tick = save.m_track_tick;
		m_into       = save.m_into;
		m_rate       = save.m_rate;
		m_waited     = save.m_waited;
		m_ended      = save.m_ended;
		m_fell       = save.m_fell;
		m_states     = save.m_links;
		for( std::size_t index = 0; index < m_holds.size( ); ++index )
			m_holds[ index ].m_state = save.m_holds[ index ];
		m_tie_states = save.m_ties;
		// the cubes are where the savestate has them.
		for( partner_fall_t& fall : m_demo.m_falls )
			fall.m_ours = -1;
		m_seen_count  = 0;
		m_seen_looked = -1;
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		clear_aside( );
		set_aside( save.m_off, false );
		m_last_tick = m_given_tick = m_given_server = m_newest_server = m_command_tick = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_blocked_link                             = -1;
		m_asked                                    = -1.0;
		m_stand                                    = body_reason_t::none;
		m_stood                                    = 0;
		m_floored                                  = false;
		m_runner_before_known                      = false;
		m_looked_up                                = false;
		m_keep_rest                                = true;
		if( m_fell != body_reason_t::none )
			hold_view( );
		console_detail( "[p2sr] %s: the savestate's clock: track tick %.1f at server tick %d\n", m_name, track( ),
		                m_track_tick );
	}
}
