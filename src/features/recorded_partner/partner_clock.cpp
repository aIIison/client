#include "replay.h"

#include "console.h"
#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>

// the partner's clock (#1497, partner_clock.h): the track's meeting points,
// worked out once a demo, and Replay's track: its links played against our
// game's state, catch up and savestates.
namespace p2sr::recorded_partner {
	namespace {
		std::int32_t delay_ticks( float seconds ) noexcept {
			return seconds > 0.0f ? static_cast< std::int32_t >( std::ceil( seconds * ticks_per_second - 0.01f ) ) : 0;
		}

		// the meeting's box for a robot: its own, else one for either.
		bool box_for( const meetings::meeting_t& meeting, meetings::robot_t robot, meetings::box_t& box ) noexcept {
			const meetings::box_t* any = nullptr;
			for( const meetings::box_t& one : meeting.m_boxes ) {
				if( one.m_robot == robot ) {
					box = one;
					return true;
				}
				if( one.m_robot == meetings::robot_t::any && !any )
					any = &one;
			}
			if( any )
				box = *any;
			return any != nullptr;
		}
	}

	meetings::robot_t meetings_robot( robot_t robot ) noexcept {
		return robot == robot_t::blue ? meetings::robot_t::blue : robot == robot_t::orange ? meetings::robot_t::orange
		                                                                                   : meetings::robot_t::any;
	}

	bool in_box( const meetings::box_t& box, const vector_t& feet ) noexcept {
		return feet.m_x + hull_half >= box.m_mins.m_x && feet.m_x - hull_half <= box.m_maxs.m_x && feet.m_y + hull_half >= box.m_mins.m_y &&
		       feet.m_y - hull_half <= box.m_maxs.m_y && feet.m_z + hull_height >= box.m_mins.m_z && feet.m_z <= box.m_maxs.m_z;
	}

	vector_t inside( const meetings::box_t& box, const vector_t& from ) noexcept {
		const auto clamp = []( float value, float low, float high ) {
			return low > high ? ( low + high ) * 0.5f : std::clamp( value, low, high );
		};
		return { clamp( from.m_x, box.m_mins.m_x, box.m_maxs.m_x ), clamp( from.m_y, box.m_mins.m_y, box.m_maxs.m_y ), clamp( from.m_z, box.m_mins.m_z, box.m_maxs.m_z ) };
	}

	void track_meetings( const meetings::meetings_t& meetings, robot_t partner, const std::vector< demos::demo_moment_t >& moments,
	                     const std::vector< demos::track_moment_t >& other, std::int32_t run_start, std::int32_t last_command, std::vector< track_meeting_t >& out ) {
		out.clear( );
		const robot_t runner = partner == robot_t::blue ? robot_t::orange : robot_t::blue;
		for( const meetings::meeting_t& meeting : meetings.m_meetings ) {
			track_meeting_t one{ };
			if( meeting.m_kind == meetings::kind_t::start || meeting.m_kind == meetings::kind_t::both_press || meeting.m_target.empty( ) ||
			    !box_for( meeting, meetings_robot( partner ), one.m_box ) || !box_for( meeting, meetings_robot( runner ), one.m_runner_box ) )
				continue;
			copy_text( one.m_name, sizeof( one.m_name ), meeting.m_name.c_str( ) );
			copy_text( one.m_target, sizeof( one.m_target ), meeting.m_target.c_str( ) );
			copy_text( one.m_input, sizeof( one.m_input ), meeting.m_input.c_str( ) );
			one.m_kind   = meeting.m_kind;
			one.m_arrive = one.m_meet = one.m_runner_meet = one.m_runner_arrive = -1;

			// the first tick in the box with the runner in theirs; else the
			// first in the box.
			std::size_t first = moments.size( ), both = moments.size( ), came = other.size( );
			for( std::size_t index = 0; index < moments.size( ); ++index ) {
				const demos::demo_moment_t& moment = moments[ index ];
				if( moment.m_tick <= run_start || !in_box( one.m_box, moment.m_position ) )
					continue;
				if( first == moments.size( ) )
					first = index;
				const demos::track_moment_t* theirs = moment_at( other, moment.m_tick );
				if( theirs && in_box( one.m_runner_box, theirs->m_position ) ) {
					both = index;
					came = static_cast< std::size_t >( theirs - other.data( ) );
					break;
				}
			}
			if( both < moments.size( ) ) {
				std::size_t from = both;
				while( from > 0 && in_box( one.m_box, moments[ from - 1 ].m_position ) && moments[ from - 1 ].m_tick > run_start )
					--from;
				one.m_arrive = moments[ from ].m_tick;
				one.m_meet   = moments[ both ].m_tick + delay_ticks( meeting.m_delay );
				while( came > 0 && in_box( one.m_runner_box, other[ came - 1 ].m_position ) && other[ came - 1 ].m_tick > run_start )
					--came;
				one.m_runner_arrive = other[ came ].m_tick;
				one.m_runner_meet   = one.m_runner_arrive + delay_ticks( meeting.m_delay );
			} else if( first < moments.size( ) ) {
				one.m_arrive = one.m_meet = moments[ first ].m_tick;
			} else if( meeting.m_kind == meetings::kind_t::exit && !moments.empty( ) ) {
				// a challenge mode track ends at the flags: it stands in the box
				// from its last command, nearest to its last place.
				path_t last{ };
				if( !path_at( moments, last_command, last ) )
					continue;
				one.m_arrive = one.m_meet = last_command;
				one.m_placed              = true;
				one.m_place               = inside( one.m_box, last.m_position );
			} else {
				continue;
			}
			out.push_back( one );
		}
		std::sort( out.begin( ), out.end( ), []( const track_meeting_t& left, const track_meeting_t& right ) {
			return left.m_arrive < right.m_arrive;
		} );
	}

	void build_track( replay_demo_t& demo, const meetings::meetings_t& meetings, const demos::robot_track_t* runner ) {
		static const std::vector< demos::track_moment_t > no_moments;
		const std::int32_t                                last = demo.m_commands.empty( ) ? demo.m_run_start : demo.m_commands.back( ).m_tick;
		track_meetings( meetings, demo.m_robot, demo.m_moments, runner ? runner->m_moments : no_moments, demo.m_run_start, last, demo.m_meetings );
	}

	// ---- Replay's clock (#1497) ----------------------------------------------------

	namespace {
		constexpr std::size_t no_link{ static_cast< std::size_t >( -1 ) };
		// past any block tick.
		constexpr double no_stop{ 1e9 };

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

		// a wait on one portal of the runner's (before a sprayer press,
		// partner_links' pressed_source): kept once seen, and watched from the
		// start, since the runner passes its place long before the block.
		bool single( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::portal && link.m_side == link_side_t::wait && !link.m_gates[ 1 ].m_name[ 0 ];
		}

		// an event (joins, a press group's logic heard, a gel link's source
		// having run) is kept once seen; a state is read again each tick.
		bool kept( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::join || link.m_kind == link_kind_t::gel || single( link ) ||
			       ( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !link.m_gates[ 0 ].m_name[ 0 ] );
		}

		// a wait for what the body asks for itself, when it gets there: a pair to
		// go through, a bridge or funnel under it, a door or moving part on its way.
		bool bodys( const link_t& link ) noexcept {
			return link.m_side == link_side_t::wait &&
			       ( ( link.m_kind == link_kind_t::portal && !single( link ) ) || link.m_kind == link_kind_t::carrier ||
			         ( link.m_kind == link_kind_t::gate && ( link.m_gates[ 0 ].m_kind == demos::gate_kind_t::door || link.m_gates[ 0 ].m_kind == demos::gate_kind_t::mover ) ) );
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
			return kind == tie_kind_t::keep ? body_reason_t::keep : kind == tie_kind_t::sync ? body_reason_t::sync
			                                                                                 : body_reason_t::ready;
		}

		bool mover( const demos::gate_t& gate ) noexcept {
			return gate.m_kind == demos::gate_kind_t::mover || gate.m_prop == demos::gate_prop_t::movement;
		}
	}

	// what a link is about, for the log: its gate's name, its press
	// group's logic, its meeting point's name, or nothing.
	const char* Replay::link_name( const link_t& link ) const noexcept {
		if( link.m_source.m_name[ 0 ] )
			return link.m_source.m_name;
		if( link.m_gates[ 0 ].m_name[ 0 ] )
			return link.m_gates[ 0 ].m_name;
		if( link.m_target[ 0 ] )
			return link.m_target;
		if( link.m_meeting >= 0 && static_cast< std::size_t >( link.m_meeting ) < m_demo.m_meetings.size( ) )
			return m_demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ].m_name;
		return "";
	}

	std::int32_t Replay::run_tick( std::int32_t server_tick ) const noexcept {
		return static_cast< std::int32_t >( std::floor( track_at( server_tick ) ) );
	}

	double Replay::track_at( std::int32_t server_tick ) const noexcept {
		const double start = static_cast< double >( m_demo.m_run_start );
		if( m_track_tick < 0 )
			return start + static_cast< double >( server_tick - m_start_tick );
		if( server_tick >= m_track_tick )
			return start + std::min( m_into + m_rate * static_cast< double >( server_tick - m_track_tick ), std::max( m_stop, m_into ) );
		const std::size_t slot = static_cast< std::size_t >( server_tick ) % track_history;
		if( m_ring_ticks[ slot ] == server_tick )
			return start + m_ring[ slot ];
		return start + m_into - static_cast< double >( m_track_tick - server_tick );
	}

	void Replay::hold( std::int32_t tick, std::int32_t ticks ) {
		m_holds.push_back( { tick, ticks, {} } );
	}

	bool Replay::met( std::size_t meeting ) const noexcept {
		for( std::size_t index = 0; index < m_demo.m_links.size( ) && index < m_states.size( ); ++index ) {
			const link_t& link = m_demo.m_links[ index ];
			if( link.m_kind == link_kind_t::join && link.m_meeting == static_cast< std::int32_t >( meeting ) )
				return m_states[ index ].m_since >= 0;
		}
		return false;
	}

	// set_trips_wait: a portal wait it doesn't stand for at its block (exact
	// playback, or committed) stops it in the air at the trip instead.
	bool Replay::trip_stop( const link_t& link ) const noexcept {
		return m_trips_wait && link.m_kind == link_kind_t::portal && link.m_side == link_side_t::wait && ( m_exact || link.m_block < 0 );
	}

	bool Replay::next_stop( double& into, std::size_t& link, std::size_t& held ) const noexcept {
		const double track = static_cast< double >( m_demo.m_run_start ) + m_into;
		double       stop  = no_stop;
		link = held = no_link;
		for( std::size_t index = 0; ( !m_exact || m_trips_wait ) && index < m_demo.m_links.size( ); ++index ) {
			const link_t&      one   = m_demo.m_links[ index ];
			const bool         trip  = trip_stop( one );
			const std::int32_t block = trip ? one.m_used : m_exact ? -1
			                                                       : one.m_block;
			if( block < 0 || m_states[ index ].m_free || m_live[ index ].m_unreadable || static_cast< double >( block ) < track - 1e-6 || block >= stop )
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
		const bool         has_one = first >= 0 && m_sources.m_entity( m_sources.m_context, first, one ) && one.m_placed;
		const bool         has_two = second >= 0 && m_sources.m_entity( m_sources.m_context, second, two ) && two.m_placed;
		// a link of one portal (no exit): that one placed is enough.
		if( !exit.m_name[ 0 ] )
			return ( has_one && serves( entry, one.m_position ) ) || ( has_two && serves( entry, two.m_position ) );
		return has_one && has_two &&
		       ( ( serves( entry, one.m_position ) && serves( exit, two.m_position ) ) || ( serves( entry, two.m_position ) && serves( exit, one.m_position ) ) );
	}

	std::int32_t Replay::handle_of( std::int32_t entity, const char* field ) const {
		std::int64_t value{ -1 };
		return entity >= 0 && m_sources.m_field && m_sources.m_field( m_sources.m_context, entity, field, value ) ? static_cast< std::int32_t >( value ) : -1;
	}

	bool Replay::from_pair( std::int32_t entity, std::int32_t slot ) {
		const std::int32_t source = handle_of( entity, "m_hSourcePortal" );
		return source >= 0 && ( source == live_portal( slot, 1, m_last_tick ) || source == live_portal( slot, 2, m_last_tick ) );
	}

	// the places the recording had the pair, not our live portals: a shot
	// that lands a tick after the runner went through still counts, and a
	// trip through the pair before it doesn't.
	bool Replay::went_through( const touch_t& touch, std::int32_t ran ) const noexcept {
		const vector_t& from = m_runner_before;
		const vector_t& to   = m_watched.m_position;
		if( !m_runner_before_known || apart( from, to ) <= jump_reach * static_cast< float >( ran ) )
			return false;
		const auto by = [ & ]( const vector_t& place, const demos::gate_t& gate ) {
			return apart( place, gate.m_position ) <= gate_reach;
		};
		const demos::gate_t& one = touch.m_gates[ 0 ];
		const demos::gate_t& two = touch.m_gates[ 1 ];
		return ( by( from, one ) && by( to, two ) ) || ( by( from, two ) && by( to, one ) );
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
		const auto meets_one = [ & ]( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs ) {
			sweep_t met{ };
			return m_sources.m_sweep( m_sources.m_context, from, to, mins, maxs, bridges, count, -1, met ) && ( met.m_hit || met.m_start_solid );
		};
		const vector_t& at   = m_watched.m_position;
		const float     half = hull_half + touch_live, top = ( m_watched.m_ducked ? ducked_height : player_height ) + touch_live;
		// a portal trip isn't a way through what is between the two.
		const bool walked = m_runner_before_known && apart( m_runner_before, at ) <= jump_reach * static_cast< float >( ran );
		// down as far as the body looks for its floor: our portals land some units off the run's, so do the bridges.
		return meets_one( walked ? m_runner_before : at, at, { -half, -half, -floor_under }, { half, half, top } ) ||
		       ( was && meets_one( at, { at.m_x, at.m_y, at.m_z - max_drop }, { -hull_half, -hull_half, 0.0f }, { hull_half, hull_half, 1.0f } ) );
	}

	bool Replay::in_funnel( std::int32_t slot ) {
		const std::int32_t trigger = handle_of( 2 - m_slot, touch_field( thing_kind_t::funnel ) );
		if( trigger < 0 )
			return false;
		// the trigger doesn't know its portal, its stretch does.
		if( trigger != m_funnel_ridden || ( m_funnel_stretch >= 0 && handle_of( m_funnel_stretch, "m_hTractorBeamTrigger" ) != trigger ) ) {
			m_funnel_ridden  = trigger;
			m_funnel_stretch = -1;
			server_entity_t found{ };
			for( std::int32_t index = 1; m_funnel_stretch < 0 && m_sources.m_entity && index < max_entity_index; ++index ) {
				if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class && std::strcmp( found.m_class, "projected_tractor_beam_entity" ) == 0 &&
				    handle_of( index, "m_hTractorBeamTrigger" ) == trigger )
					m_funnel_stretch = index;
			}
		}
		return from_pair( m_funnel_stretch, slot );
	}

	bool Replay::against_partner( bool was ) const {
		const vector_t&              at     = m_watched.m_position;
		const vector_t&              own    = m_player_at;
		const demos::runner_state_t* state  = demos::runner_at( m_demo.m_runner_states, static_cast< std::int32_t >( std::floor( track( ) ) ) );
		const float                  height = ( state && state->m_ducked ? ducked_height : player_height );
		const float                  across = std::max( std::fabs( at.m_x - own.m_x ), std::fabs( at.m_y - own.m_y ) );
		const float                  above  = at.m_z - ( own.m_z + height );
		if( across <= 2.0f * hull_half + touch_live && above <= touch_live && own.m_z - ( at.m_z + ( m_watched.m_ducked ? ducked_height : player_height ) ) <= touch_live )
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
			return went_through( touch, ran );
		case thing_kind_t::bridge:
			return m_watched.m_grounded ? from_pair( handle_of( 2 - m_slot, touch_field( touch.m_kind ) ), slot ) : against_bridge( slot, was, ran );
		case thing_kind_t::funnel:
			return in_funnel( slot );
		case thing_kind_t::gate:
			return meets( touch.m_volume, m_watched.m_position );
		case thing_kind_t::body:
			return m_watched.m_grounded ? handle_of( 2 - m_slot, touch_field( touch.m_kind ) ) == m_slot + 1 : against_partner( was );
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
			follow_tie( m_demo, tie, m_watched, tick >= from && touches( tie.m_touch, state.m_touching, std::max( server_tick - m_track_tick, 1 ) ), state );
			if( !touched && ( state.m_touched || state.m_over ) )
				console_detail( "[p2sr] %s: at track tick %d (server tick %d) the runner %s its %s, theirs at run tick %d\n", m_name, tick, server_tick,
				                state.m_touched ? "touches" : "did without", thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first );
		}
	}

	bool Replay::hands_over( std::int32_t entity ) const noexcept {
		for( std::size_t index = 0; !m_exact && index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			const tie_state_t& state = m_tie_states[ index ];
			if( tie.m_kind == tie_kind_t::keep && tie.m_touch.m_kind == thing_kind_t::object && tie.m_touch.m_entity == entity && !state.m_touched && !state.m_over &&
			    track( ) >= static_cast< double >( tie.m_touch.m_made ) && track( ) <= static_cast< double >( tie.m_block ) )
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
			return portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) || ( link.m_reach >= 0.0f && near( link.m_place, link.m_reach ) );
		case link_kind_t::gate: {
			if( link.m_side == link_side_t::ready )
				return near( link.m_place, link.m_reach );
			const demos::gate_t& gate = link.m_gates[ 0 ];
			if( mover( gate ) ) {
				watch( live.m_entity, gate.m_name, m_last_tick );
				return live.m_entity.m_moving;
			}
			std::int64_t value{ };
			if( !m_sources.m_field || !m_sources.m_field( m_sources.m_context, live.m_entity.m_index, field_name( gate.m_prop ), value ) )
				return false;
			for( std::int32_t at_value = 0; at_value < gate.m_value_count && at_value < 4; ++at_value ) {
				if( gate.m_values[ at_value ] == value )
					return true;
			}
			return false;
		}
		case link_kind_t::join:
			return m_states[ index ].m_since >= 0;
		case link_kind_t::press:
			if( link.m_reach >= 0.0f )
				return near( link.m_place, link.m_reach );
			if( link.m_gates[ 0 ].m_name[ 0 ] ) {
				watch( live.m_entity, link.m_gates[ 0 ].m_name, m_last_tick );
				return live.m_entity.m_moving;
			}
			return m_states[ index ].m_since >= 0;
		case link_kind_t::object:
			return link.m_reach >= 0.0f ? near( link.m_place, link.m_reach ) : coming( link.m_place, match_reach );
		case link_kind_t::contact: {
			if( !runner )
				return false;
			if( link.m_reach >= 0.0f )
				return near( link.m_place, link.m_reach );
			return std::fabs( at.m_x - link.m_place.m_x ) <= hull_half && std::fabs( at.m_y - link.m_place.m_y ) <= hull_half &&
			       std::fabs( at.m_z - link.m_place.m_z ) <= hull_half;
		}
		case link_kind_t::carrier:
			return portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] );
		case link_kind_t::gel: {
			// its source ran: the sprayer on with the runner's pair where the
			// recording's was (none of the runner's: the sprayer alone). gel
			// blobs land elsewhere each run, so not the gel at the place; that
			// only as a fast pass, when it is there already.
			std::int64_t active{ };
			if( link.m_source.m_name[ 0 ] && m_sources.m_field && m_sources.m_field( m_sources.m_context, live.m_entity.m_index, "m_bActive", active ) && active != 0 &&
			    ( !link.m_gates[ 0 ].m_name[ 0 ] || portals_serve( 1 - m_slot, link.m_gates[ 0 ], link.m_gates[ 1 ] ) ) )
				return true;
			std::int32_t power{ };
			return m_sources.m_paint && m_sources.m_paint( m_sources.m_context, link.m_place, power ) && power == link.m_power;
		}
		}
		return false;
	}

	bool Replay::readable( const tie_t& tie ) {
		const char* const field = touch_field( tie.m_touch.m_kind );
		server_entity_t   runner{ };
		std::int64_t      value{ };
		return tie.m_kind != tie_kind_t::keep || !field ||
		       ( m_sources.m_field && ( !m_sources.m_entity || !m_sources.m_entity( m_sources.m_context, 2 - m_slot, runner ) || m_sources.m_field( m_sources.m_context, 2 - m_slot, field, value ) ) );
	}

	void Replay::look_up( bool keep_rest ) {
		m_portals[ 0 ][ 0 ] = m_portals[ 0 ][ 1 ] = m_portals[ 1 ][ 0 ] = m_portals[ 1 ][ 1 ] = -2;
		m_funnel_ridden = m_funnel_stretch = -1;
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t& tie = m_demo.m_ties[ index ];
			if( m_tie_states[ index ].m_over || readable( tie ) )
				continue;
			m_tie_states[ index ].m_over = true;
			console_detail( "[p2sr] %s: the runner's touch of its %s at run tick %d can't be read in this game, so it keeps nothing for them: no %s\n", m_name,
			                thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first, touch_field( tie.m_touch.m_kind ) );
		}
		m_lasers.assign( m_demo.m_strikes.size( ), { } );
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t&        link = m_demo.m_links[ index ];
			link_live_t&         live = m_live[ index ];
			const demos::gate_t& gate = read_gate( link );
			live.m_unreadable         = false;
			const char*  why          = nullptr;
			std::int32_t power{ };
			if( link.m_kind == link_kind_t::gel && ( !m_sources.m_paint || !m_sources.m_paint( m_sources.m_context, link.m_place, power ) ) ) {
				why = "the game's gel can't be read";
			} else if( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !gate.m_name[ 0 ] && !link.m_target[ 0 ] ) {
				why = "its press group's logic has no name to hear";
			} else if( reads_entity( link ) && m_sources.m_entity ) {
				find_ours( live.m_entity, gate.m_entity, gate.m_name, keep_rest );
				std::int64_t value{ };
				if( live.m_entity.m_index < 0 )
					why = "nothing of ours has its name";
				else if( !mover( gate ) && ( !m_sources.m_field || !field_name( gate.m_prop ) ||
				                             !m_sources.m_field( m_sources.m_context, live.m_entity.m_index, field_name( gate.m_prop ), value ) ) )
					why = "the game hasn't its field";
			} else if( reads_entity( link ) ) {
				why = "the game's entities can't be read";
			}
			if( !why )
				continue;
			live.m_unreadable = true;
			console_detail( "[p2sr] %s: its %s %s link at track tick %d (%s) can't be read in this game, so it isn't waited for: %s\n", m_name, link_kind_name( link.m_kind ),
			                link_side_name( link.m_side ), link.m_block, link_name( link ), why );
		}
	}

	void Replay::find_ours( watched_t& ours, std::int32_t recorded, const char* name, bool keep_rest ) {
		const watched_t was = ours;
		ours                = { };
		server_entity_t found{ };
		if( recorded > 0 && m_sources.m_entity && m_sources.m_entity( m_sources.m_context, recorded, found ) && found.m_name && equal_without_case( found.m_name, name ) ) {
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
			const demos::gate_t* projector = gate_of( m_demo.m_gates, demos::gate_kind_t::projector, use.m_projector, use.m_tick );
			if( projector )
				find_ours( m_gate_live[ static_cast< std::size_t >( projector - m_demo.m_gates.data( ) ) ], projector->m_entity, projector->m_name, keep_rest );
		}
		// a door whose model moves collides through entities of its own, one for
		// each bone and without a name: each with its owner.
		std::vector< std::pair< std::int32_t, std::int32_t > > parts;
		server_entity_t                                        found{ };
		for( std::int32_t entity = 1; m_sources.m_entity && m_sources.m_field && entity < max_entity_index; ++entity ) {
			std::int64_t owner{ };
			if( m_sources.m_entity( m_sources.m_context, entity, found ) && found.m_class && std::strcmp( found.m_class, "phys_bone_follower" ) == 0 &&
			    m_sources.m_field( m_sources.m_context, entity, "m_hOwnerEntity", owner ) )
				parts.push_back( { entity, static_cast< std::int32_t >( owner ) } );
		}
		std::vector< std::size_t > first( m_demo.m_gates.size( ), 0 );
		for( const body_item_t& item : m_demo.m_items ) {
			if( item.m_kind != body_item_kind_t::gate )
				continue;
			const auto                  state  = static_cast< std::size_t >( item.m_state );
			const auto                  index  = static_cast< std::size_t >( item.m_gates[ 0 ] );
			const demos::gate_change_t& change = m_demo.m_gate_changes[ state ];
			const demos::gate_t&        gate   = m_demo.m_gates[ index ];
			find_ours( m_change_live[ state ], change.m_entity, change.m_name, keep_rest );
			// after a loaded savestate, what it is already in is old enough.
			if( keep_rest && gate_open( change, 0 ) )
				m_change_live[ state ].m_moved = std::numeric_limits< std::int32_t >::min( ) / 2;
			if( m_gate_entities[ index ].m_count > 0 )
				continue;
			first[ index ] = m_gate_indices.size( );
			for( std::int32_t entity = 1; m_sources.m_entity && entity < max_entity_index; ++entity ) {
				if( m_sources.m_entity( m_sources.m_context, entity, found ) && found.m_name && names_part( gate, found.m_name ) )
					m_gate_indices.push_back( entity );
			}
			const std::size_t named = m_gate_indices.size( );
			for( const auto& [ part, owner ] : parts ) {
				if( std::find( m_gate_indices.data( ) + first[ index ], m_gate_indices.data( ) + named, owner ) != m_gate_indices.data( ) + named )
					m_gate_indices.push_back( part );
			}
			m_gate_entities[ index ].m_count = m_gate_indices.size( ) - first[ index ];
			console_detail( "[p2sr] %s: %zu entities of ours are its %s %s\n", m_name, m_gate_entities[ index ].m_count, demos::gate_kind_name( gate.m_kind ), gate.m_name );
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
		const std::vector< demos::gate_t >& gates     = m_demo.m_gates;
		const demos::gate_t*                projector = gate_of( gates, demos::gate_kind_t::projector, use.m_projector, use.m_tick );
		if( projector ) {
			const std::int32_t ours = m_gate_live[ static_cast< std::size_t >( projector - gates.data( ) ) ].m_index;
			std::int64_t       on{ };
			if( ours >= 0 && m_sources.m_field && m_sources.m_field( m_sources.m_context, ours, field_name( projector->m_prop ), on ) && on == 0 )
				return false;
		}
		const demos::gate_t* exit  = use.m_source < 0 ? nullptr : gate_of( gates, demos::gate_kind_t::portal, use.m_source, use.m_tick );
		const demos::gate_t* entry = exit ? paired( gates, *exit, use.m_tick ) : nullptr;
		return !entry || portals_serve( 0, *entry, *exit ) || portals_serve( 1, *entry, *exit );
	}

	bool Replay::robots_collide( ) const {
		return m_watched.m_known && ( !m_sources.m_players_collide || m_sources.m_players_collide( m_sources.m_context ) );
	}

	// a bridge that goes is gone from the sweep at once; a new one is looked
	// for once a second and when a portal is placed.
	body_entities_t Replay::bridges( ) {
		if( m_bridges_looked < 0 || m_last_tick - m_bridges_looked >= 60 ) {
			m_bridges_looked = m_last_tick;
			m_bridges.clear( );
			server_entity_t found{ };
			for( std::int32_t index = 1; m_sources.m_entity && index < max_entity_index && m_bridges.size( ) < max_bridges; ++index ) {
				if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_class && std::strcmp( found.m_class, "projected_wall_entity" ) == 0 )
					m_bridges.push_back( index );
			}
		}
		return { m_bridges.data( ), m_bridges.size( ) };
	}

	body_world_t Replay::body_world( ) {
		body_world_t world{ };
		world.m_context = this;
		world.m_sweep   = []( void* context, const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs, const std::int32_t* only, std::size_t count,
                            std::int32_t skip, sweep_t& out ) {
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
				const std::int32_t first = replay.live_portal( slot, 1, replay.m_last_tick ), second = replay.live_portal( slot, 2, replay.m_last_tick );
				if( first >= 0 && second >= 0 && replay.m_sources.m_entity( replay.m_sources.m_context, first, one ) && one.m_placed &&
				    replay.m_sources.m_entity( replay.m_sources.m_context, second, two ) && two.m_placed &&
				    ( apart( one.m_position, place ) <= reach || apart( two.m_position, place ) <= reach ) )
					return true;
			}
			return false;
		};
		world.m_runner          = m_watched;
		world.m_runner_entity   = 2 - m_slot;
		world.m_players_collide = robots_collide( );
		world.m_bridges         = bridges( );
		world.m_gate_entities   = m_gate_entities.data( );
		return world;
	}

	void Replay::set_stand( body_reason_t reason, std::int32_t server_tick ) {
		if( reason == m_stand )
			return;
		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );
		if( reason != body_reason_t::none )
			console_detail( "[p2sr] %s: its body stands at track tick %d (server tick %d): %s\n", m_name, tick, server_tick, body_reason_name( reason ) );
		else
			console_detail( "[p2sr] %s: its body goes on from track tick %d after %d ticks (%s)\n", m_name, tick, m_stood, body_reason_name( m_stand ) );
		if( m_stand == body_reason_t::none )
			m_stood = 0;
		m_stand = reason;
		if( stand_tie( ) >= 0 ) {
			const tie_t& tie = m_demo.m_ties[ static_cast< std::size_t >( stand_tie( ) ) ];
			console_detail( "[p2sr] %s: a %s tie on its %s holds it, for the runner's touch at run tick %d\n", m_name, tie_kind_name( tie.m_kind ),
			                thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_first );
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
		console_detail( "[p2sr] %s: its body is released at track tick %d (server tick %d): %s\n", m_name, static_cast< std::int32_t >( std::floor( track( ) ) ), server_tick,
		                body_reason_name( reason ) );
		m_fell         = reason;
		m_fall         = { };
		m_placed_known = false;
		hold_view( );
		end_fade( );
		set_stand( body_reason_t::fell, server_tick );
	}

	void Replay::advance( std::int32_t server_tick, const player_state_t& player ) {
		if( m_track_tick < 0 ) {
			m_track_tick = m_start_tick;
			m_into       = 0.0;
		}
		const std::int32_t ran   = std::max( server_tick - m_track_tick, 0 );
		const double       start = static_cast< double >( m_demo.m_run_start );
		double             track = start + m_into;

		// set_trips_wait: in the air before the trip until the pair serves.
		for( std::size_t index = 0; m_trips_wait && index < m_demo.m_links.size( ); ++index ) {
			const link_t& link = m_demo.m_links[ index ];
			if( trip_stop( link ) && !m_states[ index ].m_free &&
			    std::fabs( static_cast< double >( link.m_used ) - track ) <= ramp_ticks && passes( index ) )
				m_states[ index ].m_free = true;
		}

		if( !m_exact ) {
			watch_ties( server_tick );
			// 1, 2: watch the links near the track; free those whose check is
			// old enough.
			for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
				const link_t& link  = m_demo.m_links[ index ];
				link_state_t& state = m_states[ index ];
				if( state.m_free || m_live[ index ].m_unreadable )
					continue;
				if( bodys( link ) && !trip_stop( link ) ) {
					state.m_free = true;
					continue;
				}
				const bool near   = link.m_block >= 0 && std::fabs( static_cast< double >( link.m_block ) - track ) <= ramp_ticks;
				const bool stands = link.m_side == link_side_t::ready && track >= static_cast< double >( link.m_made );
				// a gate or carrier wait's lag is the gate's or bridge's age:
				// watched from the recording's p, or a door that opened, or a
				// bridge that stood, well before the partner came near holds
				// it in the open (Turret Walls' @exit_door and its bridge out of
				// blue's portals, in the turrets' fire).
				const bool made = link.m_side == link_side_t::wait && ( link.m_kind == link_kind_t::gate || link.m_kind == link_kind_t::carrier ) &&
				                  link.m_lag > 0 && track >= static_cast< double >( link.m_made );
				// a gel link's sprayer runs on the runner's clock, maybe long
				// before the partner comes near: watched from the start.
				const bool sprays = link.m_kind == link_kind_t::gel || single( link );
				if( near || stands || made || sprays ) {
					if( kept( link ) ) {
						if( state.m_since < 0 && passes( index ) )
							state.m_since = server_tick;
					} else {
						state.m_since = passes( index ) ? ( state.m_since < 0 ? server_tick : state.m_since ) : -1;
					}
				}
				if( link.m_block >= 0 && state.m_since >= 0 && server_tick - state.m_since >= link.m_lag ) {
					state.m_free = true;
					if( state.m_blocked > 0 )
						console_detail( "[p2sr] %s: goes on from track tick %d after %d ticks standing for its %s %s link\n", m_name, link.m_block, state.m_blocked,
						                link_kind_name( link.m_kind ), link_side_name( link.m_side ) );
				}
			}

			// 3: the recording's loitering before the next link, once it is
			// free, skipped only to take back lateness: never past the
			// recording's time (into on time before this tick plays).
			std::int32_t next = -1;
			for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
				const std::int32_t block = m_demo.m_links[ index ].m_block;
				if( block >= 0 && !m_live[ index ].m_unreadable && static_cast< double >( block ) > track && ( next < 0 || block < next ) )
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
			double     on_time      = std::min( static_cast< double >( next ) - start, static_cast< double >( m_track_tick - m_start_tick ) );
			// never past a tie: what it does after one may end what the runner uses.
			for( const tie_t& tie : m_demo.m_ties ) {
				if( static_cast< double >( last_held( tie ) ) >= track )
					on_time = std::min( on_time, std::max( static_cast< double >( tie.m_block ), track ) - start );
			}
			if( next >= 0 && free && !holds_before && track >= static_cast< double >( loiter ) && on_time > m_into ) {
				console_detail( "[p2sr] %s: skips its recording's loitering from track tick %.1f to %.1f\n", m_name, track, start + on_time );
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
			if( !m_exact && item.m_kind == body_item_kind_t::gate && track < static_cast< double >( item.m_tick ) &&
			    track + ran >= static_cast< double >( m_demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick ) )
				gate_open( m_demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ], 0 );
		}
		// off its track (Rule 4): what it stood on went, also while a link holds
		// it there, or never came. a lift may come a few ticks later than the
		// run's: the map's button that starts it thinks every 6 (Propulsion
		// Retrieval). released by the runner alone it goes on in the air once
		// they are out of its way: that cost it some speed, not the jump.
		const std::int32_t at        = static_cast< std::int32_t >( std::floor( track ) );
		const body_world_t world     = m_exact ? body_world_t{ } : body_world( );
		const bool         on_track  = !m_exact && m_fell == body_reason_t::none;
		const bool         floor     = !on_track || floor_there( m_demo, at, world );
		const bool         on_ground = on_track && at >= 0 && static_cast< std::size_t >( at ) < m_demo.m_on_ground.size( ) && m_demo.m_on_ground[ static_cast< std::size_t >( at ) ];
		m_floorless                  = floor || !stood ? 0 : m_floorless + ran;
		m_floored                    = on_ground && ( floor || m_floored );
		if( m_floorless > ( m_floored ? 0 : outcome_late ) )
			let_go( body_reason_t::floor, server_tick );
		else if( m_fell == body_reason_t::runner && !player.m_grounded && m_back_at < 0 && takes_up( m_demo, at, player.m_position, world ) ) {
			m_fell = body_reason_t::none;
			set_stand( body_reason_t::none, server_tick );
		}
		if( m_fell != body_reason_t::none )
			m_rate = 0.0;
		// Exact stands in a placed exit box from the track's end.
		const bool placed_end = m_exact && std::any_of( m_demo.m_meetings.begin( ), m_demo.m_meetings.end( ), []( const track_meeting_t& meeting ) {
			                        return meeting.m_placed;
		                        } );
		// a strike on what the run held comes on our laser's think as on the run's.
		if( !m_exact && m_rate > phase_rate && off_phase( track ) ) {
			m_rate = phase_rate;
			console_detail( "[p2sr] %s: slows at track tick %.1f to strike on its laser's think\n", m_name, track );
		}
		m_stop = stops ? stop : no_stop;
		if( placed_end )
			m_stop = std::min( m_stop, static_cast< double >( m_last_command ) - start );

		// 5: play. a body takes one step after the other, each only if our game
		// lets it now (Rule 2); in the air it is released where it can't. while it
		// stood, it was given no commands: it starts with the next one.
		// off its track isn't a wait for the runner.
		const bool standing = m_rate <= 0.0 && ran > 0 && m_fell == body_reason_t::none;
		if( m_exact || m_fell != body_reason_t::none ) {
			m_into = std::min( m_into + m_rate * static_cast< double >( ran ), std::max( m_stop, m_into ) );
			set_stand( m_in_way ? body_reason_t::runner : m_fell != body_reason_t::none ? body_reason_t::fell
			                                                                            : body_reason_t::none,
			           server_tick );
			if( m_stand != body_reason_t::none )
				m_stood += ran;
		} else {
			const auto stands = [ & ]( double into ) {
				// its command is given: the step was free then, and its own shot
				// may have moved its portals since.
				if( into == m_asked )
					return body_reason_t::none;
				const auto here = static_cast< std::int32_t >( std::floor( start + into ) );
				m_stand_tie     = standing_tie( m_demo, m_watched, here, m_tie_states );
				if( m_stand_tie >= 0 )
					return tie_reason( m_demo.m_ties[ static_cast< std::size_t >( m_stand_tie ) ].m_kind );
				const body_step_t step = next_step( m_demo, here, world );
				if( step.m_choice != body_choice_t::release )
					return step.m_reason;
				let_go( step.m_reason, server_tick );
				return body_reason_t::fell;
			};
			std::int32_t  played{ };
			body_reason_t reason = m_rate > 0.0 ? m_stand : body_reason_t::none;
			for( ; m_rate > 0.0 && played < ran && reason == body_reason_t::none; ++played ) {
				const double next = std::min( m_into + m_rate, std::max( m_stop, m_into ) );
				if( std::floor( start + next ) > std::floor( start + m_into ) )
					reason = stands( m_into );
				if( reason != body_reason_t::none )
					break;
				m_into = next;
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
				set_stand( m_in_way && ( reason != body_reason_t::none || m_rate <= 0.0 ) ? body_reason_t::runner : reason, server_tick );
			}
			if( m_stand != body_reason_t::none ) {
				m_rate = 0.0;
				m_stop = m_into;
			}
		}
		if( standing ) {
			m_waited += ran;
			if( link != no_link ) {
				if( m_states[ link ].m_blocked == 0 ) {
					const link_t& blocked = m_demo.m_links[ link ];
					console_detail( "[p2sr] %s: stands at track tick %d (server tick %d) for its %s %s link (%s)\n", m_name, blocked.m_block >= 0 ? blocked.m_block : blocked.m_used, server_tick,
					                link_kind_name( blocked.m_kind ), link_side_name( blocked.m_side ), link_name( blocked ) );
				}
				m_states[ link ].m_blocked += ran;
			} else if( held != no_link ) {
				test_hold_t& hold = m_holds[ held ];
				hold.m_state.m_blocked += ran;
				hold.m_state.m_free = hold.m_state.m_blocked >= hold.m_ticks;
			}
		}
		m_blocked_link = standing && link != no_link ? static_cast< std::int32_t >( link ) : -1;

		// a committed link never slows it: at its use it is free, or missed.
		const double now = start + m_into;
		for( std::size_t index = 0; !m_exact && index < m_demo.m_links.size( ); ++index ) {
			const link_t& committed = m_demo.m_links[ index ];
			link_state_t& state     = m_states[ index ];
			if( committed.m_block >= 0 || state.m_free || m_live[ index ].m_unreadable || now < static_cast< double >( committed.m_used ) || trip_stop( committed ) )
				continue;
			const bool there = kept( committed ) ? state.m_since >= 0 || passes( index ) : passes( index );
			state.m_free     = true;
			state.m_missed   = !there;
			if( !there )
				console_detail( "[p2sr] %s: its committed %s %s link at track tick %d wasn't there in our game: missed\n", m_name, link_kind_name( committed.m_kind ),
				                link_side_name( committed.m_side ), committed.m_used );
		}

		m_track_tick                                                              = server_tick;
		m_ring[ static_cast< std::size_t >( server_tick ) % track_history ]       = m_into;
		m_ring_ticks[ static_cast< std::size_t >( server_tick ) % track_history ] = server_tick;
		m_runner_before                                                           = m_watched.m_position;
		m_runner_before_known                                                     = m_watched.m_known;
	}

	bool Replay::off_phase( double track ) {
		for( std::size_t index = 0; m_sources.m_field && index < m_demo.m_strikes.size( ) && index < m_lasers.size( ); ++index ) {
			const demos::laser_strike_t& strike = m_demo.m_strikes[ index ];
			if( track < static_cast< double >( strike.m_tick - phase_lead ) || track >= static_cast< double >( strike.m_tick - 1 ) || !strike.m_name[ 0 ] )
				continue;
			// only once ours is in its hands: slowing before misses a catch in flight.
			if( std::none_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& span ) {
				    server_entity_t ours{ };
				    return span.m_from <= strike.m_tick && strike.m_tick <= span.m_to && span.m_ours >= 0 &&
				           m_sources.m_entity( m_sources.m_context, span.m_ours, ours ) && in_hands( ours );
			    } ) )
				continue;
			watch( m_lasers[ index ], strike.m_name, m_last_tick );
			// the server tick of its next think, after the last tick played.
			std::int64_t next{ };
			if( m_lasers[ index ].m_index < 0 || !m_sources.m_field( m_sources.m_context, m_lasers[ index ].m_index, "m_nNextThinkTick", next ) || next <= m_track_tick )
				continue;
			// the track's tick played just before that think, playing on.
			const std::int64_t before = static_cast< std::int64_t >( std::floor( track ) ) + next - 1 - m_track_tick;
			return ( ( before - ( strike.m_tick - 1 ) ) % laser_think_ticks + laser_think_ticks ) % laser_think_ticks != 0;
		}
		return false;
	}

	std::int32_t Replay::arriving( std::int32_t server_tick, std::int32_t& ticks ) const noexcept {
		ticks = 0;
		if( m_exact || !m_watched.m_known || m_start_tick < 0 )
			return -1;
		const double now = track( );
		for( std::size_t index = 0; index < m_demo.m_meetings.size( ); ++index ) {
			const track_meeting_t& meeting = m_demo.m_meetings[ index ];
			if( met( index ) )
				continue;
			if( static_cast< double >( meeting.m_arrive ) <= now || !in_box( meeting.m_runner_box, m_watched.m_position ) )
				return -1;
			ticks = static_cast< std::int32_t >( std::ceil( static_cast< double >( meeting.m_arrive ) - now ) );
			if( stand_tie( ) >= 0 ) {
				ticks = -1;
				return static_cast< std::int32_t >( index );
			}
			// its body standing, or a link before it that isn't free, holds the
			// partner there until it catches up (catch_up): it arrives then, or
			// never without the fade (-1).
			double held = m_stand != body_reason_t::none ? now : -1.0;
			for( std::size_t at = 0; at < m_demo.m_links.size( ) && held < 0.0; ++at ) {
				const link_t& link = m_demo.m_links[ at ];
				if( link.m_block >= 0 && link.m_block < meeting.m_arrive && static_cast< double >( link.m_block ) >= now - 1e-6 && !m_states[ at ].m_free && !m_live[ at ].m_unreadable )
					held = link.m_block;
			}
			if( held < 0.0 )
				return static_cast< std::int32_t >( index );
			if( !m_sources.m_fade || m_fade_said )
				ticks = -1;
			else if( m_catch_at >= 0 )
				ticks = m_catch_at - server_tick;
			else if( m_catch_from >= 0 )
				ticks = m_catch_from + catch_up_ticks + catch_up_fade_ticks - server_tick;
			else
				ticks = static_cast< std::int32_t >( std::ceil( held - now ) ) + catch_up_ticks + catch_up_fade_ticks;
			return static_cast< std::int32_t >( index );
		}
		return -1;
	}

	bool Replay::can_put( std::int32_t& at, const vector_t& to, std::int32_t server_tick ) {
		if( at >= 0 && server_tick < at )
			return false;
		m_in_way = robots_collide( ) && apart( clear_of( to, false, m_watched ), to ) > 0.0f;
		if( m_in_way )
			end_fade( );
		else if( at >= 0 )
			return true;
		else if( m_sources.m_fade && m_sources.m_fade( m_sources.m_context, m_slot, false ) )
			at = server_tick + catch_up_fade_ticks;
		return false;
	}

	void Replay::end_fade( ) {
		if( ( m_catch_at >= 0 || m_back_at >= 0 ) && m_sources.m_fade )
			m_sources.m_fade( m_sources.m_context, m_slot, true );
		m_catch_at = m_back_at = -1;
	}

	// its fall is over once it is at rest, once what it got into would have
	// killed a player (goo, a crusher), or once it goes through a portal for the
	// second time: falling round and round never ends by itself. at rest is
	// slower than standing_speed, on the ground or not (the end of a funnel
	// holds it in the air). the top of an arc is that slow for a tick.
	// shortcut: faith plates that throw it to each other for good don't end it,
	// count a plate's throws too when a chamber has two.
	bool Replay::fall( const player_state_t& player, const vector_t& from, std::int32_t ran, std::int32_t server_tick ) {
		const float moved = apart( player.m_position, from );
		const bool  still = apart( player.m_velocity, { } ) < standing_speed || moved * ticks_per_second < standing_speed * static_cast< float >( ran );
		m_fall.m_rest     = still ? m_fall.m_rest + ran : 0;

		// off its track the game counts the damage it doesn't take (follow).
		std::int64_t hurt{ }, health{ };
		const bool   read = m_sources.m_field && m_sources.m_field( m_sources.m_context, m_slot + 1, "m_DmgTake", hurt ) &&
		                  m_sources.m_field( m_sources.m_context, m_slot + 1, "m_iHealth", health );
		if( read && ( m_fall.m_hurt < 0 || hurt < m_fall.m_hurt ) )
			m_fall.m_hurt = hurt;

		std::int32_t portal{ -1 };
		float        near{ };
		for( std::int32_t index = 0; m_sources.m_entity && moved > jump_reach * static_cast< float >( ran ) && index < 4; ++index ) {
			server_entity_t    entity{ };
			const std::int32_t live = live_portal( index / 2, index % 2 + 1, server_tick );
			if( live < 0 || !m_sources.m_entity( m_sources.m_context, live, entity ) || ( portal >= 0 && apart( entity.m_position, from ) >= near ) )
				continue;
			portal = index;
			near   = apart( entity.m_position, from );
		}
		const bool again = portal >= 0 && m_fall.m_through[ portal ];
		if( portal >= 0 )
			m_fall.m_through[ portal ] = true;

		m_fall.m_over = m_fall.m_over || m_fall.m_rest >= rejoin_rest || ( read && hurt - m_fall.m_hurt >= health ) || again;
		return !m_fall.m_over || go_back( rejoin_tick( m_demo, static_cast< std::int32_t >( std::floor( track( ) ) ), body_world( ) ), server_tick );
	}

	bool Replay::go_back( std::int32_t tick, std::int32_t server_tick ) {
		path_t path{ };
		path_at( m_demo.m_moments, tick, path );
		// without the fade it is put there all the same: it would never come back.
		if( !can_put( m_back_at, path.m_position, server_tick ) && ( m_back_at >= 0 || m_in_way ) )
			return true;
		const bool done = step_back( tick, server_tick );
		end_fade( );
		return done;
	}

	bool Replay::step_back( std::int32_t tick, std::int32_t server_tick ) {
		path_t         path{ };
		const vector_t still{ };
		if( !path_at( m_demo.m_moments, tick, path ) || !m_sources.m_teleport( m_sources.m_context, m_slot, &path.m_position, &path.m_angles, &still ) )
			return false;
		console_detail( "[p2sr] %s: goes back from track tick %d to %d (server tick %d)\n", m_name, static_cast< std::int32_t >( std::floor( track( ) ) ), tick, server_tick );
		m_player_at    = path.m_position;
		m_placed_known = false;
		rewind_outcomes( tick, server_tick );
		// what it waits for in our game is asked for again. what the runner did
		// is done: it has no reason to do it twice.
		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t& link = m_demo.m_links[ index ];
			if( ( link.m_block >= 0 ? link.m_block : link.m_used ) >= tick && link.m_side == link_side_t::wait && !kept( link ) )
				m_states[ index ] = { };
		}
		for( press_pair_t& pair : m_pairs ) {
			if( pair.m_use <= tick )
				continue;
			pair.m_pressed_from = pair.m_pressed_at = -1;
			pair.m_presses                          = 0;
		}
		// the server's ticks go on: only the track goes back, and its commands
		// from there are given again.
		m_into = m_stop = static_cast< double >( tick - m_demo.m_run_start );
		m_rate          = 0.0;
		std::fill( std::begin( m_ring ), std::end( m_ring ), m_into );
		m_given_tick = m_given_server = m_command_tick = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_idling                                   = false;
		m_fell                                     = body_reason_t::none;
		m_in_way                                   = false;
		set_stand( body_reason_t::none, server_tick );
		return true;
	}

	// standing at a link, with the runner in the next meeting point for
	// catch_up_ticks: the partner fades out, is put at its arrival there with
	// what that brings (its portals, what it carries, the links before it
	// freed), and fades in. never without the fade, never in Exact.
	bool Replay::catch_up( std::int32_t server_tick, std::int32_t tick ) {
		const auto next_meeting = [ & ]( ) -> const track_meeting_t* {
			for( const track_meeting_t& meeting : m_demo.m_meetings ) {
				if( meeting.m_arrive > tick )
					return &meeting;
			}
			return nullptr;
		};
		if( m_catch_at >= 0 ) {
			if( server_tick < m_catch_at )
				return false;
			m_catch_at = -1;
			path_t                 path{ };
			const track_meeting_t* meeting = next_meeting( );
			if( meeting && path_at( m_demo.m_moments, meeting->m_arrive, path ) ) {
				const vector_t to = meeting->m_placed ? meeting->m_place : path.m_position;
				const vector_t still{ };
				if( m_sources.m_teleport( m_sources.m_context, m_slot, &to, &path.m_angles, &still ) ) {
					for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
						const link_t& link = m_demo.m_links[ index ];
						if( ( link.m_block >= 0 ? link.m_block : link.m_used ) < meeting->m_arrive )
							m_states[ index ].m_free = true;
					}
					for( test_hold_t& hold : m_holds )
						hold.m_state.m_free = hold.m_state.m_free || hold.m_tick < meeting->m_arrive;
					m_into      = static_cast< double >( meeting->m_arrive - m_demo.m_run_start );
					m_rate      = 1.0;
					m_player_at = to;
					set_stand( body_reason_t::none, server_tick );
					console_detail( "[p2sr] %s: caught up from track tick %d to meeting point %s at track tick %d\n", m_name, tick, meeting->m_name, meeting->m_arrive );
				}
			}
			m_catch_from = -1;
			m_sources.m_fade( m_sources.m_context, m_slot, true );
			return true;
		}

		const track_meeting_t* next = m_exact || stand_tie( ) >= 0 || ( m_blocked_link < 0 && m_stand == body_reason_t::none ) || !m_watched.m_known ? nullptr : next_meeting( );
		if( !next || !in_box( next->m_runner_box, m_watched.m_position ) ) {
			m_catch_from = -1;
			return false;
		}
		if( m_catch_from < 0 )
			m_catch_from = server_tick;
		if( server_tick - m_catch_from < catch_up_ticks )
			return false;
		if( !m_sources.m_fade || !m_sources.m_fade( m_sources.m_context, m_slot, false ) ) {
			if( !m_fade_said )
				console_detail( "[p2sr] %s: can't fade the partner, so it doesn't catch up\n", m_name );
			m_fade_said = true;
			return false;
		}
		m_catch_at = server_tick + catch_up_fade_ticks;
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
		save.m_links      = m_states;
		save.m_holds.clear( );
		for( const test_hold_t& hold : m_holds )
			save.m_holds.push_back( hold.m_state );
		save.m_ties = m_tie_states;
	}

	void Replay::load_clock( const clock_save_t& save ) {
		if( !save.m_kept || m_start_tick < 0 || save.m_links.size( ) != m_states.size( ) || save.m_holds.size( ) != m_holds.size( ) ||
		    save.m_ties.size( ) != m_tie_states.size( ) )
			return;
		end_fade( );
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
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		m_catch_from = m_last_tick = -1;
		m_given_tick = m_given_server = m_command_tick = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_blocked_link                             = -1;
		m_asked                                    = -1.0;
		m_stand                                    = body_reason_t::none;
		m_fall                                     = { };
		m_floored                                  = false;
		m_in_way                                   = false;
		m_runner_before_known                      = false;
		m_looked_up                                = false;
		m_keep_rest                                = true;
		if( m_fell != body_reason_t::none )
			hold_view( );
		console_detail( "[p2sr] %s: the savestate's clock: track tick %.1f at server tick %d\n", m_name, track( ), m_track_tick );
	}
}
