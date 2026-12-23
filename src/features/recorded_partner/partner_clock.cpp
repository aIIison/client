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

		// an event (a press group's logic heard, a gel link's source
		// having run), and the runner's portal before a sprayer press (they pass
		// its place long before the block), is kept once seen; a state is read
		// again each tick.
		bool kept( const link_t& link ) noexcept {
			return link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal ||
			       ( link.m_kind == link_kind_t::press && link.m_reach < 0.0f && !link.m_gates[ 0 ].m_name[ 0 ] );
		}

		// a link's check is read at a track position: near the link, and for some long before.
		bool watched_at( const link_t& link, double track ) noexcept {
			const bool near   = std::fabs( static_cast< double >( link.m_block ) - track ) <= ramp_ticks;
			const bool stands = link.m_side == link_side_t::ready && track >= static_cast< double >( link.m_made );
			// a gate wait's lag is the gate's age: watched from the
			// recording's p, or one switched well before the partner came
			// near holds it in the open.
			const bool made = link.m_side == link_side_t::wait && link.m_kind == link_kind_t::gate && link.m_lag > 0 &&
			                  track >= static_cast< double >( link.m_made );
			// a gel link's sprayer runs on the runner's clock, maybe long
			// before the partner comes near, as does the portal before its
			// press: watched from the start.
			const bool sprays = link.m_kind == link_kind_t::gel || link.m_kind == link_kind_t::portal;

			return near || stands || made || sprays;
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

		const std::int32_t ran = std::max( server_tick - m_track_tick, 0 );

		if( !m_exact ) {
			watch_ties( server_tick );
			watch_links( server_tick );
			skip_loitering( );
		}

		// the rate, from the first link it may not pass: full speed up to its
		// block tick, and standing there (AT9).
		const bool  stood = m_rate <= 0.0;
		double      stop{ };
		std::size_t link{ }, held{ };

		if( !next_stop( stop, link, held ) )
			stop = no_stop;

		m_rate = stop - m_into <= 0.0 ? 0.0 : 1.0;
		watch_doors( ran );

		body_world_t world = m_exact ? body_world_t{ } : body_world( );
		watch_floor( server_tick, ran, stood, world );

		if( m_fell != body_reason_t::none )
			take_up_jump( server_tick, player, stop, world );

		if( m_fell != body_reason_t::none )
			m_rate = 0.0;

		// a strike on what the run held comes on our laser's think as on the run's.
		if( !m_exact && m_rate > phase_rate && off_phase( track( ) ) ) {
			m_rate = phase_rate;
			console_detail( "[p2sr] %s: slows at track tick %.1f to strike on its laser's think\n", m_name, track( ) );
		}

		m_stop = stop;

		// off its track isn't a wait for the runner.
		const bool standing = m_rate <= 0.0 && ran > 0 && m_fell == body_reason_t::none;

		if( m_exact || m_fell != body_reason_t::none ) {
			m_into = std::min( m_into + m_rate * static_cast< double >( ran ), std::max( m_stop, m_into ) );
			set_stand( m_fell, server_tick );

			if( m_stand != body_reason_t::none )
				m_stood += ran;
		} else {
			play_steps( server_tick, ran, player, world );
		}

		if( standing )
			count_wait( server_tick, ran, link, held );

		m_blocked_link = standing && link != no_link ? static_cast< std::int32_t >( link ) : -1;

		m_track_tick                                                              = server_tick;
		m_ring[ static_cast< std::size_t >( server_tick ) % track_history ]       = m_into;
		m_ring_ticks[ static_cast< std::size_t >( server_tick ) % track_history ] = server_tick;
		m_runner_before                                                           = m_watched.m_position;
		m_runner_before_known                                                     = m_watched.m_known;
	}

	void Replay::watch_links( std::int32_t server_tick ) {
		const double now = track( );

		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const link_t& link  = m_demo.m_links[ index ];
			link_state_t& state = m_states[ index ];

			if( state.m_free || m_live[ index ].m_unreadable )
				continue;

			if( watched_at( link, now ) ) {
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
					    "[p2sr] %s: goes on from track tick %d after %d ticks standing for its %s %s link\n", m_name,
					    link.m_block, state.m_blocked, link_kind_name( link.m_kind ), link_side_name( link.m_side ) );
			}
		}
	}

	void Replay::skip_loitering( ) {
		const double start = static_cast< double >( m_demo.m_run_start );
		const double now   = track( );
		std::int32_t next  = -1;

		for( std::size_t index = 0; index < m_demo.m_links.size( ); ++index ) {
			const std::int32_t block = m_demo.m_links[ index ].m_block;

			if( !m_live[ index ].m_unreadable && static_cast< double >( block ) > now && ( next < 0 || block < next ) )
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
			return !hold.m_state.m_free && hold.m_tick >= now && hold.m_tick <= next;
		} );

		double on_time = std::min( static_cast< double >( next ) - start,
		                           static_cast< double >( m_track_tick - m_start_tick ) );

		// never past a tie: what it does after one may end what the runner uses.
		for( const tie_t& tie : m_demo.m_ties ) {
			if( static_cast< double >( last_held( tie ) ) >= now )
				on_time = std::min( on_time, std::max( static_cast< double >( tie.m_block ), now ) - start );
		}

		// beside its path it has its way to walk first.
		if( next >= 0 && free && !holds_before && apart( m_aside.m_off, { } ) == 0.0f &&
		    now >= static_cast< double >( loiter ) && on_time > m_into ) {
			console_detail( "[p2sr] %s: skips its recording's loitering from track tick %.1f to %.1f\n", m_name, now,
			                start + on_time );
			m_into = on_time;
		}
	}

	void Replay::watch_doors( std::int32_t ran ) {
		const double now = track( );

		for( const body_item_t& item : m_demo.m_items ) {
			if( m_exact || item.m_state < 0 || now >= static_cast< double >( item.m_tick ) )
				continue;

			const demos::gate_change_t& change = m_demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];

			if( now + ran >= static_cast< double >( change.m_tick ) )
				gate_open( change, 0 );
		}
	}

	void Replay::watch_floor( std::int32_t server_tick, std::int32_t ran, bool stood, const body_world_t& world ) {
		const std::int32_t at       = static_cast< std::int32_t >( std::floor( track( ) ) );
		const bool         on_track = !m_exact && m_fell == body_reason_t::none;
		const bool         floor    = !on_track || floor_there( m_demo, at, world );
		const bool on_ground = on_track && at >= 0 && static_cast< std::size_t >( at ) < m_demo.m_on_ground.size( ) &&
		                       m_demo.m_on_ground[ static_cast< std::size_t >( at ) ];

		m_floorless = floor || !stood ? 0 : m_floorless + ran;
		m_floored   = on_ground && ( floor || m_floored );

		// a lift may come a few ticks later than the run's: the map's button that
		// starts it thinks every 6 (Propulsion Retrieval).
		if( m_floorless > ( m_floored ? 0 : outcome_late ) )
			let_go( rests_at( m_demo, at ) ? body_reason_t::funnel : body_reason_t::floor, server_tick );
	}

	void Replay::take_up_jump( std::int32_t server_tick, const player_state_t& player, double stop,
	                           const body_world_t& world ) {
		const double       start = static_cast< double >( m_demo.m_run_start );
		const std::int32_t at    = static_cast< std::int32_t >( std::floor( track( ) ) );
		// never further on than it would be by now.
		const double most = std::min( track( ) + m_stood, start + stop );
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

		if( up < 0 )
			return;

		console_detail( "[p2sr] %s: its body takes its jump up again at track tick %d (server tick %d)\n", m_name, up,
		                server_tick );
		m_into         = static_cast< double >( up ) - start;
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

	void Replay::play_steps( std::int32_t server_tick, std::int32_t ran, const player_state_t& player,
	                         body_world_t& world ) {
		const double       start = static_cast< double >( m_demo.m_run_start );
		const step_start_t before{ m_into, m_aside };

		// while it stood, it was given no commands: it starts with the next one.
		std::int32_t  played{ };
		body_reason_t reason = m_rate > 0.0 ? m_stand : body_reason_t::none;

		for( ; m_rate > 0.0 && played < ran && reason == body_reason_t::none; ++played ) {
			const double next  = std::min( m_into + m_rate, std::max( m_stop, m_into ) );
			const bool   steps = std::floor( start + next ) > std::floor( start + m_into );

			if( steps )
				reason = try_step( m_into, before, server_tick, player.m_grounded, world );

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
			reason  = try_step( m_into, before, server_tick, player.m_grounded, world );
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

	body_reason_t Replay::try_step( double into, const step_start_t& start, std::int32_t server_tick, bool grounded,
	                                body_world_t& world ) {
		const body_step_t step = step_from( into, server_tick, world );

		if( step.m_choice != body_choice_t::release )
			return step.m_reason;

		// our body isn't in the air yet: it doesn't take off.
		if( grounded ) {
			m_into  = start.m_into;
			m_aside = start.m_aside;
		} else
			let_go( step.m_reason, server_tick );

		return step.m_reason;
	}

	body_step_t Replay::step_from( double into, std::int32_t server_tick, body_world_t& world ) {
		// its command is given: the step was free then, and its own shot
		// may have moved its portals since.
		if( into == m_asked )
			return { body_choice_t::go, body_reason_t::none };

		const auto here =
		    static_cast< std::int32_t >( std::floor( static_cast< double >( m_demo.m_run_start ) + into ) );
		m_stand_tie = standing_tie( m_demo, m_watched, here, world.m_behind, m_tie_states );

		if( m_stand_tie >= 0 )
			return { body_choice_t::stand,
			         tie_reason( m_demo.m_ties[ static_cast< std::size_t >( m_stand_tie ) ].m_kind ) };

		// through the player's portals where they are, then the step itself.
		const std::int32_t asked = m_aside.m_asked;
		const auto         began = std::chrono::steady_clock::now( );
		const body_step_t  step  = go_aside( m_demo, here, server_tick, m_aside, world );

		if( m_aside.m_item && m_aside.m_asked != asked && m_aside.m_asked == server_tick && console_details( ) )
			report_way(
			    here, server_tick,
			    std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now( ) - began ).count( ) );

		return step.m_choice == body_choice_t::go ? next_step( m_demo, here, world ) : step;
	}

	void Replay::report_way( std::int32_t tick, std::int32_t server_tick, double milliseconds ) const {
		const way_stop_t& stop = m_aside.m_stop;
		char              why[ 96 ]{ };

		if( !m_aside.m_free )
			std::snprintf( why, sizeof( why ), "not free: %s at %d, %.0f %.0f %.0f, by %d", stop.m_why, stop.m_tick,
			               static_cast< double >( stop.m_at.m_x ), static_cast< double >( stop.m_at.m_y ),
			               static_cast< double >( stop.m_at.m_z ), stop.m_entity );

		console_detail( "[p2sr] %s: at track tick %d (server tick %d) its way through the portals %.0f and %.0f units "
		                "beside its trip at %d is %s (%.2f ms)\n",
		                m_name, tick, server_tick, static_cast< double >( apart( m_aside.m_in, { } ) ),
		                static_cast< double >( apart( m_aside.m_out, { } ) ), m_aside.m_item->m_tick,
		                m_aside.m_free ? "free" : why, milliseconds );
	}

	void Replay::count_wait( std::int32_t server_tick, std::int32_t ran, std::size_t link, std::size_t held ) {
		m_waited += ran;

		if( link != no_link ) {
			if( m_states[ link ].m_blocked == 0 ) {
				const link_t& blocked = m_demo.m_links[ link ];
				console_detail( "[p2sr] %s: stands at track tick %d (server tick %d) for its %s %s link (%s)\n", m_name,
				                blocked.m_block, server_tick, link_kind_name( blocked.m_kind ),
				                link_side_name( blocked.m_side ), link_name( blocked ) );
			}

			m_states[ link ].m_blocked += ran;
		} else if( held != no_link ) {
			test_hold_t& hold = m_holds[ held ];
			hold.m_state.m_blocked += ran;
			hold.m_state.m_free = hold.m_state.m_blocked >= hold.m_ticks;
		}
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
