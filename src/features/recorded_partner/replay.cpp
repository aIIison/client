#include "replay.h"

#include "console.h"
#include "demos/demos.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

// plays a run's demo as a player of our game: placed each tick where the run
// was, with its commands, signals and dropped objects.
namespace p2sr::recorded_partner {
	const char* player_script( std::int32_t slot ) noexcept {
		return slot == 0 ? R"(Entities.FindByClassname(null,"player"))"
		                 : R"(Entities.FindByClassname(Entities.FindByClassname(null,"player"),"player"))";
	}

	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept {
		const auto found = std::lower_bound(
		    signals.begin( ), signals.end( ), tick,
		    []( const partner_signal_t& signal, std::int32_t wanted ) { return signal.m_tick < wanted; } );
		return static_cast< std::size_t >( found - signals.begin( ) );
	}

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

		if( entity( context, recorded, found ) && carriable( found.m_class ) &&
		    apart( found.m_position, position ) <= std::max( reach, own_reach ) )
			return recorded;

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

	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept {
		std::size_t index{ };

		while( index < drops.size( ) && drops[ index ].m_check < tick )
			++index;

		return index;
	}

	Replay::~Replay( ) {
		clear( );
	}

	void Replay::set_sources( const replay_sources_t& sources, const char* name ) {
		clear( );
		m_sources     = sources;
		m_name        = name;
		m_move_failed = m_failed = m_no_trace = false;
	}

	void Replay::set_slot( std::int32_t slot ) {
		if( slot != m_slot )
			release( );

		m_slot = slot;
	}

	bool Replay::start( std::int32_t level_tick ) {
		m_start_tick = level_tick;
		m_last_tick  = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_command_tick = m_given_tick = m_given_server = m_newest_server = -1;
		m_view_tick                                                      = -1;
		m_signal_tick                                                    = -1;
		m_next_signal                                                    = 0;
		m_drop_tick                                                      = -1;
		m_next_drop                                                      = 0;
		m_exact                                                          = m_exact_next;

		sweep_t probe{ };

		if( !m_exact && ( !m_sources.m_sweep || !m_sources.m_sweep( m_sources.m_context, { }, { }, { },
		                                                            { 1.0f, 1.0f, 1.0f }, nullptr, 0, -1, probe ) ) ) {
			m_exact = true;

			if( !m_no_trace && m_sources.m_problem )
				m_sources.m_problem( m_sources.m_context,
				                     "recorded partner: no hull trace on this OS, timing is Exact" );

			m_no_trace = true;
		}

		reset_clock( );
		reset_objects( );
		m_ended = false;

		if( !m_sources.m_place )
			return false;

		if( !m_source_set )
			m_source_set = m_slot >= 0 && m_sources.m_set_source &&
			               m_sources.m_set_source( m_sources.m_context, m_slot, &command_for, this );

		return m_source_set;
	}

	void Replay::reset_clock( ) {
		m_into                = 0.0;
		m_track_tick          = -1;
		m_rate                = 1.0;
		m_stop                = 0.0;
		m_waited              = 0;
		m_blocked_link        = -1;
		m_stand               = body_reason_t::none;
		m_fell                = body_reason_t::none;
		m_asked               = -1.0;
		m_looked_up           = false;
		m_keep_rest           = false;
		m_runner_before_known = false;
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		clear_aside( );
		std::fill( m_states.begin( ), m_states.end( ), link_state_t{ } );
		std::fill( m_tie_states.begin( ), m_tie_states.end( ), tie_state_t{ } );

		for( test_hold_t& hold : m_holds )
			hold.m_state = { };

		m_idling       = false;
		m_idle_easing  = 0;
		m_placed_known = false;
		m_off_total    = 0.0;
		m_off_ticks = m_off_trips = 0;
		m_off_most                = 0.0f;
	}

	void Replay::reset_objects( ) {
		for( partner_drop_t& drop : m_demo.m_drops ) {
			drop.m_ours    = -2;
			drop.m_checked = false;
		}

		for( partner_fall_t& fall : m_demo.m_falls )
			fall.m_ours = -1;

		m_seen_count  = 0;
		m_seen_looked = -1;

		for( press_pair_t& pair : m_pairs ) {
			pair.m_own_mover    = { };
			pair.m_other_mover  = { };
			pair.m_pressed_from = -1;
			pair.m_pressed_at   = -1;
			pair.m_presses      = 0;
		}

		report_outcomes( );
		reset_outcomes( 0 );
		m_next_outcome = 0;
		m_outcome_tick = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = m_own_portals[ 1 ] = { };
		m_heard_tick                            = -1;
		m_outcomes_landed = m_outcomes_delivered = m_outcomes_missed = 0;
		m_outcomes_reported                                          = false;
	}

	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick,
	                 vector_t& place ) noexcept {
		const std::vector< demos::demo_moment_t >& flight = held.m_coming;

		if( flight.empty( ) || held.m_from <= demo.m_run_start || held.m_path.empty( ) ||
		    apart( flight.front( ).m_position, held.m_path.front( ).m_position ) < catch_travel )
			return false;

		tick = standing_tick( demo, std::max( flight.front( ).m_tick, held.m_from - demos::catch_window ),
		                      held.m_from - catch_lead );

		path_t object{ }, player{ };

		if( tick <= demo.m_run_start || !path_at( flight, tick, object ) || !path_at( demo.m_moments, tick, player ) ||
		    apart( player.m_position, object.m_position ) < catch_apart )
			return false;

		place = object.m_position;

		return true;
	}

	// standing, it looks where the run looked there, or at the other player
	// when they come near, turning slowly; once it goes on, its view eases
	// back to the run's.
	void Replay::idle( bool standing, std::int32_t tick, const player_state_t& player ) {
		if( !standing ) {
			if( m_idling )
				m_idle_easing = view_apart( m_idle_now, m_idle_run ) > idle_turn ? idle_ease : 0;
			else if( m_idle_easing > 0 )
				--m_idle_easing;

			m_idling = false;
			return;
		}

		if( !m_idling ) {
			if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), tick, m_idle_run ) )
				return;

			m_idle_now    = m_idle_run;
			m_idling      = true;
			m_idle_easing = 0;
		}

		const bool watching = m_watched.m_known && apart( m_watched.m_position, player.m_position ) <= idle_watch_reach;
		m_idle_now          = turned_toward(
            m_idle_now, watching ? facing( player.m_position, m_watched.m_position ) : m_idle_run, idle_turn );
	}

	vector_t Replay::idle_view( const vector_t& run ) const noexcept {
		if( m_idling )
			return m_idle_now;

		if( m_idle_easing <= 0 )
			return run;

		return view_between( run, m_idle_now,
		                     static_cast< float >( m_idle_easing ) / static_cast< float >( idle_ease ) );
	}

	void Replay::timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept {
		if( !m_source_set || m_start_tick < 0 || ticks < 0 || m_demo.m_timer_start < 0 )
			return;

		// the run's start moves to where our timer has it, and the track with it.
		const std::int32_t moved = server_tick - ticks - m_start_tick;

		if( moved != 0 )
			m_given_tick = m_given_server = -1;

		m_start_tick += moved;

		if( m_track_tick >= 0 )
			m_into -= moved;
	}

	// the timeline starts over from there, as at the level's start: the
	// clocks and cursors of the run's commands, signals, drops and outcomes
	// kept counting from the old start, and after the move back skipped what
	// they had passed or held syncs off.
	void Replay::timer_started( std::int32_t tick ) {
		if( !m_source_set || m_start_tick < 0 )
			return;

		console_detail( "[p2sr] %s: our timer started at server tick %d, the run's at %d\n", m_name, tick,
		                m_demo.m_run_start );

		if( tick != m_start_tick )
			start( tick );
	}

	void Replay::report_off( ) {
		if( m_off_ticks > 0 )
			console_detail( "[p2sr] %s: off its run after each server tick: %.2f units on average over %u ticks, %.1f "
			                "at most at run tick %d; %u portal trips\n",
			                m_name, m_off_total / static_cast< double >( m_off_ticks ), m_off_ticks,
			                static_cast< double >( m_off_most ), m_off_at, m_off_trips );

		m_off_ticks = m_off_trips = 0;
	}

	void Replay::release( ) {
		report_off( );

		if( m_start_tick >= 0 && m_stand != body_reason_t::none )
			console_detail( "[p2sr] %s: its body still stands at track tick %d after %d ticks (%s)\n", m_name,
			                static_cast< std::int32_t >( std::floor( track( ) ) ), m_stood,
			                body_reason_name( m_stand ) );

		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, m_slot, nullptr, nullptr );

		m_source_set = false;
		m_start_tick = -1;

		if( m_damage != 0 )
			m_sources.m_set_damage( m_sources.m_context, m_slot, m_damage );

		m_damage = 0;
	}

	void Replay::clear( ) {
		join_loader( );
		release( );
		forget( );
		m_slot = -1;
	}

	// the demo in play and what following it counted go.
	void Replay::forget( ) {
		report_outcomes( );
		m_demo         = { };
		m_last_command = 0;
		m_last_tick = m_signal_tick = m_drop_tick = m_command_tick = m_given_tick = m_given_server = m_newest_server =
		    m_view_tick                                                                            = -1;
		m_shot_from = m_shot_fire = m_shot_decided = -1;
		m_next_signal = m_next_drop = m_next_outcome = 0;
		m_outcome_tick                               = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = m_own_portals[ 1 ] = { };
		m_heard_tick                            = -1;
		m_outcomes_landed = m_outcomes_delivered = m_outcomes_missed = 0;
		m_outcomes_reported                                          = false;
		m_ended                                                      = false;
		m_placed = m_jumps = 0;
		m_jumped           = false;
		m_holds.clear( );
		m_states.clear( );
		m_live.clear( );
		m_tie_states.clear( );
		m_change_live.clear( );
		m_gate_live.clear( );
		m_gate_indices.clear( );
		m_gate_entities.clear( );
		m_bridges.clear( );
		m_into         = 0.0;
		m_track_tick   = -1;
		m_rate         = 1.0;
		m_waited       = 0;
		m_blocked_link = -1;
		m_stand        = body_reason_t::none;
		m_fell         = body_reason_t::none;
		m_asked        = -1.0;
		clear_aside( );
	}

	void Replay::stop_damage( ) {
		std::int64_t damage{ };

		if( m_sources.m_set_damage && m_sources.m_field &&
		    m_sources.m_field( m_sources.m_context, m_slot + 1, "m_takedamage", damage ) && damage != 0 &&
		    m_sources.m_set_damage( m_sources.m_context, m_slot, 0 ) )
			m_damage = static_cast< std::uint8_t >( damage );
	}

	follow_t Replay::follow( std::int32_t server_tick, const player_state_t& player ) {
		if( !ready( ) || m_start_tick < 0 || server_tick == m_last_tick )
			return follow_t::none;

		if( m_start_tick == starts_later && server_tick < m_demo.m_run_start )
			m_start_tick = m_demo.m_run_start;

		const std::int32_t ran = m_last_tick >= 0 ? std::max( server_tick - m_last_tick, 1 ) : 1;
		m_last_tick            = server_tick;

		if( server_tick < m_start_tick ) {
			// what a map lets fall before the run already lies as in the run then.
			if( m_start_tick != starts_later )
				fall( server_tick, ran );

			return follow_t::none;
		}

		if( !player.m_known )
			return follow_t::none;

		stop_damage( );

		if( m_ended )
			return follow_t::none;

		m_player_at = player.m_position;

		if( !m_looked_up && !m_exact ) {
			look_up( m_keep_rest );
			look_up_body( m_keep_rest );
			m_looked_up = true;
		}

		fall( server_tick, ran );
		advance( server_tick, player );

		const std::int32_t tick = static_cast< std::int32_t >( std::floor( track( ) ) );

		if( tick > m_last_command ) {
			m_ended = true;
			report_off( );
			report_outcomes( );
			return follow_t::ended;
		}

		// off its track the game moves it, and nothing of its run plays.
		if( m_fell != body_reason_t::none )
			return follow_t::none;

		signal( tick );
		place_drops( tick );
		fly( tick );
		press_together( tick, server_tick );
		outcomes( tick, server_tick );

		// the server can run fewer of the player's commands in a frame than
		// it runs ticks, and more in the next: where the player is, the run
		// was after the player's newest command, not at the server's tick.
		// standing, it is at the track's place there; slowing, between its
		// ticks, as fast as the track plays.
		const std::int32_t at       = player_tick( server_tick );
		const bool         standing = m_into >= m_stop - 1e-9;
		path_t             path{ }, before{ };

		if( !( at == tick && track( ) > tick ? path_at( m_demo.m_moments, track( ), path )
		                                     : path_at( m_demo.m_moments, at, path ) ) )
			return follow_t::none;

		idle( standing, tick, player );

		if( standing ) {
			path.m_velocity = { };
		} else {
			const auto rate = static_cast< float >( m_rate );
			path.m_velocity = { path.m_velocity.m_x * rate, path.m_velocity.m_y * rate, path.m_velocity.m_z * rate };

			if( path_at( m_demo.m_moments, at - 1, before ) )
				give_rise( path, before );
		}

		const aside_at_t aside = aside_at( at );
		path.m_position        = offset_by( path.m_position, aside.m_off );
		path.m_velocity        = offset_by( path.m_velocity, aside.m_move, ticks_per_second );

		if( !place( player, path, ran, at ) )
			return fail( );

		// after it, so what it holds comes through a portal on the same tick.
		hold_objects( tick, path );

		return follow_t::none;
	}

	// as p2-practice plays a partner: each tick it is put where its run
	// had it, in Exact clear of the other player (else its body stops at
	// them). a step further than jump_reach a
	// tick is a teleport; every other is drawn smoothly. the game's own
	// movement stays on: from there it runs the run's command,
	// which takes it to the run's next place, crouches it, and touches the
	// triggers on its way, as the run's player did.
	bool Replay::place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at ) {
		// how far that tick took it from its run (one on its run's place
		// before): a portal the run went through, where ours didn't, is
		// counted apart.
		if( m_placed_known ) {
			const float off = apart( player.m_position, path.m_position );

			if( off > jump_reach ) {
				++m_off_trips;
			} else {
				m_off_total += off;
				++m_off_ticks;

				if( off > m_off_most ) {
					m_off_most = off;
					m_off_at   = at;
				}
			}
		}

		const demos::runner_state_t* runner = demos::runner_at( m_demo.m_runner_states, at );
		const bool                   ducked = runner && runner->m_ducked;
		vector_t                     to     = path.m_position;

		if( m_gives_way && m_exact )
			to = clear_of( to, ducked, m_watched );
		else if( m_gives_way && robots_collide( ) )
			to = beside( to, ducked, m_watched );

		m_placed_known = apart( to, path.m_position ) == 0.0f;

		const float away = apart( player.m_position, to );

		if( away <= jump_reach * static_cast< float >( ran ) )
			return m_sources.m_place( m_sources.m_context, m_slot, to, path.m_velocity );

		if( !m_sources.m_teleport( m_sources.m_context, m_slot, &to, nullptr, &path.m_velocity ) )
			return false;

		++m_jumps;
		m_jumped = true;
		console_detail( "[p2sr] %s: placed %.0f units away by a teleport at run tick %d, %u so far\n", m_name,
		                static_cast< double >( away ), at, m_jumps );

		return true;
	}

	follow_t Replay::fail( ) {
		if( !m_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ), "%s: the game refused to place it on its run, so it stopped", m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}

		m_failed = true;
		m_ended  = true;
		release( );

		return follow_t::failed;
	}

	std::int32_t Replay::player_tick( std::int32_t server_tick ) const noexcept {
		const std::int32_t server = run_tick( server_tick );
		return m_command_tick >= m_demo.m_run_start && m_command_tick <= server && server - m_command_tick <= max_step
		           ? m_command_tick
		           : server;
	}

	// the client draws its player between the last two positions it got, a
	// server step behind the newest: the view goes with it, so the run's
	// turns are as smooth on the screen as its moves. where the run crossed
	// a portal since, the client already shows the player past it (the
	// crossing isn't drawn in between), and the view is the newest.
	double Replay::view( std::int32_t server_tick, float frame_time ) {
		if( !ready( ) || m_start_tick < 0 || m_ended )
			return -1.0;

		if( server_tick != m_view_tick ) {
			m_view_step  = m_view_tick >= 0 ? std::clamp( server_tick - m_view_tick, 1, max_step ) : 1;
			m_view_tick  = server_tick;
			m_view_since = 0.0f;
		}

		// this frame is drawn about a frame's time after the last.
		m_view_since += frame_time;

		const std::int32_t now   = player_tick( server_tick );
		double             drawn = drawn_tick( now, m_view_step, m_view_since );
		path_t             path{ };

		for( auto step = static_cast< std::int32_t >( std::floor( drawn ) ); step < now; ++step ) {
			if( path_at( m_demo.m_moments, step, path ) && path.m_portal ) {
				drawn = static_cast< double >( now );
				break;
			}
		}

		vector_t view{ };

		if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), drawn, view ) )
			return -1.0;

		if( m_sources.m_set_view )
			m_sources.m_set_view( m_sources.m_context, m_slot, idle_view( view ) );

		return drawn;
	}

	void Replay::portal( const portal_placed_event_t& event ) {
		m_bridges_looked = -1;

		if( !ready( ) || m_start_tick < 0 || event.m_player != m_slot )
			return;

		const std::int32_t tick = run_tick( event.m_tick );
		// with its portal buttons exchanged, its portal 1 is the run's 2.
		const std::int32_t portal =
		    m_swap_portals && ( event.m_portal == 0 || event.m_portal == 1 ) ? 1 - event.m_portal : event.m_portal;

		console_detail( "[p2sr] %s: portal %d at %.1f %.1f %.1f, run tick %d\n", m_name, event.m_portal,
		                static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
		                static_cast< double >( event.m_position.m_z ), tick );

		if( portal == 0 || portal == 1 )
			m_own_portals[ portal ] = { event.m_position, true };

		// the run's portal it is: the same one, near its place, near its time.
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed &&
			    portal_lands( outcome, portal, event.m_position, tick ) ) {
				land( outcome, event.m_tick, "" );
				return;
			}
		}

		for( std::size_t index = m_next_outcome; index < list.size( ) && list[ index ].m_tick - outcome_early <= tick;
		     ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( outcome.m_landed < 0 && outcome.m_delivered < 0 && !outcome.m_missed && !outcome.m_misplaced &&
			    misplaced( outcome, portal, event.m_position, tick ) ) {
				outcome.m_misplaced = true;
				console_detail(
				    "[p2sr] %s: its shot put %s %.0f units from the run's place; it is placed for it at run tick %d\n",
				    m_name, outcome.m_name, static_cast< double >( apart( event.m_position, outcome.m_position ) ),
				    outcome.m_tick );
				return;
			}
		}
	}

	// the run's pings, countdowns and taunts up to its tick, each once; back
	// in time (a savestate, a restart) they come again, and after a jump
	// ahead the skipped ones don't.
	void Replay::signal( std::int32_t tick ) {
		const std::vector< partner_signal_t >& signals = m_demo.m_signals;

		if( tick < m_signal_tick )
			m_next_signal = first_signal( signals, tick );

		m_signal_tick = tick;

		while( m_next_signal < signals.size( ) && signals[ m_next_signal ].m_tick <= tick ) {
			const partner_signal_t& played = signals[ m_next_signal++ ];

			if( tick - played.m_tick > signal_late_ticks )
				continue;

			m_sources.m_run( m_sources.m_context, played.m_command.c_str( ) );
			console_detail( "[p2sr] %s: signal at run tick %d: %.40s\n", m_name, played.m_tick,
			                played.m_command.c_str( ) );
		}
	}

	// what the run's player let go of goes where the run's went, each tick
	// from its drop to its rest. back in time (a savestate, a restart) the
	// drops from there come again, their objects looked for anew.
	void Replay::place_drops( std::int32_t tick ) {
		std::vector< partner_drop_t >& drops = m_demo.m_drops;

		if( !m_sources.m_entity || !m_sources.m_move || drops.empty( ) )
			return;

		if( tick < m_drop_tick ) {
			m_next_drop = first_drop( drops, tick );

			for( std::size_t index = m_next_drop; index < drops.size( ); ++index ) {
				drops[ index ].m_ours    = -2;
				drops[ index ].m_checked = false;
			}
		}

		m_drop_tick = tick;

		while( m_next_drop < drops.size( ) && drops[ m_next_drop ].m_checked )
			++m_next_drop;

		for( std::size_t index = m_next_drop; index < drops.size( ) && drops[ index ].m_from <= tick; ++index )
			place( drops[ index ], tick );
	}

	// one dropped object at one tick: found in our game at its first tick,
	// then moved onto the run's path, with the run's angles and the path's
	// velocity; still at its end. a while after that, where it rests is
	// compared with the run's.
	void Replay::place( partner_drop_t& drop, std::int32_t tick ) {
		if( drop.m_checked )
			return;

		// what it hands over stays in its hands until the runner takes it, and in theirs from then on.
		if( !m_exact && holds( 1 - m_slot, our_object( drop.m_entity ) ) )
			drop.m_checked = true;

		if( drop.m_checked || hands_over( drop.m_entity ) )
			return;

		path_t path{ };

		if( !path_at( drop.m_path, std::min( tick, drop.m_to ), path ) )
			return;

		if( drop.m_ours == -2 ) {
			drop.m_ours = match_entity( drop.m_entity, path.m_position, m_sources.m_entity, m_sources.m_context );

			server_entity_t ours{ };

			if( drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) ) {
				++m_placed;
				console_detail( "[p2sr] %s: the dropped %s (the run's entity %d, ours %d, %.1f units off) goes on the "
				                "run's path from run tick %d to %d\n",
				                m_name, ours.m_class, drop.m_entity, drop.m_ours,
				                static_cast< double >( apart( ours.m_position, path.m_position ) ), drop.m_from,
				                drop.m_to );
			} else
				console_detail( "[p2sr] %s: nothing of ours near what the run dropped at run tick %d (its entity %d), "
				                "so it stays where it is\n",
				                m_name, drop.m_from, drop.m_entity );
		}

		server_entity_t ours{ };
		const bool      there = drop.m_ours >= 0 && m_sources.m_entity( m_sources.m_context, drop.m_ours, ours ) &&
		                   carriable( ours.m_class );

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

		if( !m_move_failed && m_sources.m_problem ) {
			char why[ 160 ];
			std::snprintf( why, sizeof( why ),
			               "%s: what it drops can't be moved in this game, so it lands where the inputs put it",
			               m_name );
			m_sources.m_problem( m_sources.m_context, why );
		}

		m_move_failed = true;
	}

	bool going_into( const player_state_t& other, const vector_t& portal ) noexcept {
		if( !other.m_known )
			return false;

		// a portal takes a player in once their middle is through it: a floor
		// portal's has their feet 36 units below it by then.
		vector_t middle = other.m_position;
		middle.m_z += 0.5f * player_height;

		const vector_t to       = { portal.m_x - middle.m_x, portal.m_y - middle.m_y, portal.m_z - middle.m_z };
		const float    distance = std::sqrt( to.m_x * to.m_x + to.m_y * to.m_y + to.m_z * to.m_z );

		if( distance < 1.0f || distance > shot_wait_reach )
			return false;

		const float closing =
		    ( other.m_velocity.m_x * to.m_x + other.m_velocity.m_y * to.m_y + other.m_velocity.m_z * to.m_z ) /
		    distance;

		return closing > 0.0f &&
		       closing * static_cast< float >( shot_wait_most ) / ticks_per_second >= distance - portal_mouth;
	}

	// one of our objects that can be carried is near where the run's was
	// at a catch's wait.
	bool Replay::coming( const vector_t& place, float reach ) const {
		server_entity_t found{ };

		if( !m_sources.m_entity )
			return false;

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( m_sources.m_entity( m_sources.m_context, index, found ) && carriable( found.m_class ) &&
			    apart( found.m_position, place ) <= reach )
				return true;
		}

		return false;
	}

	// how long a shot of the run's tick waits, both of the pair placed in our
	// game: the last run's tick it may be fired on, -1 not at all. one with
	// the other player going into the portal it moves would take it from
	// under them (Doors' blue falling into orange's floor portal 2 at 562):
	// until they are through, shot_wait_most at most, and no longer than the
	// player's own next step through that portal allows. one going into the
	// portal that stays comes out of the new one, and the run had the shot
	// land first or after: it isn't fired to land before the run's portal
	// (Infinifling's blue comes out of orange's new portal 1 at 761, a tick
	// early if it lands at 760; on Lasers at 776 orange goes in after blue's
	// portal 2 lands at 777, so nothing waits).
	std::int32_t Replay::shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept {
		const own_portal_t& one = m_own_portals[ 0 ];
		const own_portal_t& two = m_own_portals[ 1 ];

		if( m_exact || !one.m_known || !two.m_known || ( buttons & ( button_attack | button_attack2 ) ) == 0 )
			return -1;

		const std::int32_t moved = ( buttons & button_attack ) != 0 ? 0 : 1;

		if( going_into( m_watched, m_own_portals[ moved ].m_position ) ) {
			std::int32_t until = tick + shot_wait_most;

			for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
				if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == moved + 1 &&
				    outcome.m_needed >= 0 && outcome.m_tick >= tick && outcome.m_tick <= tick + outcome_late )
					until = std::min( until, outcome.m_needed - step_lead - 1 );
			}

			return until > tick ? until : -1;
		}

		if( !going_into( m_watched, m_own_portals[ 1 - moved ].m_position ) )
			return -1;

		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == moved + 1 && outcome.m_tick >= tick &&
			    outcome.m_tick <= tick + outcome_late )
				return outcome.m_tick - 1 > tick ? outcome.m_tick - 1 : -1;
		}

		return -1;
	}

	void Replay::shot_made( std::uint32_t buttons, std::int32_t tick ) noexcept {
		std::vector< partner_outcome_t >& list = m_demo.m_outcomes;

		for( std::size_t index = m_next_outcome;
		     index < list.size( ) && list[ index ].m_tick - outcome_early <= tick + 1; ++index ) {
			partner_outcome_t& outcome = list[ index ];

			if( outcome.m_kind == outcome_kind_t::portal &&
			    ( buttons & ( outcome.m_portal == 1 ? button_attack : button_attack2 ) ) != 0 )
				outcome.m_shot = tick;
		}
	}

	// a new shot with the other player going into its pair waits (off the
	// command's buttons) as shot_until has it, then is made with its own view.
	void Replay::wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
	                        player_command_t& command ) {
		constexpr std::uint32_t shot = button_attack | button_attack2;

		if( m_shot_fire >= 0 && tick > m_shot_fire )
			m_shot_from = m_shot_fire = -1;

		if( tick > m_shot_decided ) {
			m_shot_decided = tick;

			if( m_shot_from < 0 ) {
				const std::uint32_t pressed = recorded.m_buttons & shot & ~( before ? before->m_buttons : 0u );
				const std::int32_t  until   = shot_until( pressed, tick );

				if( until > tick ) {
					m_shot_from      = tick;
					m_shot           = command;
					m_shot.m_buttons = pressed;
					console_detail( "[p2sr] %s: the other player is going into its portals at run tick %d, so its shot "
					                "waits (to %d at most)\n",
					                m_name, tick, until );
				} else
					shot_made( pressed, tick );
			} else if( const std::int32_t until = shot_until( m_shot.m_buttons, m_shot_from );
			           m_shot_fire < 0 && ( until < 0 || tick >= until ) ) {
				m_shot_fire = tick;
				shot_made( m_shot.m_buttons, tick );
				console_detail( "[p2sr] %s: its shot of run tick %d is made at %d\n", m_name, m_shot_from, tick );
			}
		}

		if( m_shot_from < 0 )
			return;

		if( tick == m_shot_fire ) {
			command.m_buttons |= m_shot.m_buttons;
			command.m_angles = m_shot.m_angles;
		} else if( tick >= m_shot_from )
			command.m_buttons &= ~shot;
	}

	// the command the player made for the run's tick the engine asks
	// about; nothing before the run or after it. a batch's older commands
	// come again.
	bool Replay::command_for( void* context, std::int32_t tick, player_command_t& command ) {
		auto&                                       replay   = *static_cast< Replay* >( context );
		const std::vector< demos::demo_usercmd_t >& commands = replay.m_demo.m_commands;

		if( commands.empty( ) || replay.m_start_tick < 0 )
			return false;

		replay.m_newest_server = std::max( replay.m_newest_server, tick );

		// off its track it makes itself small (no new overlap in the air, no
		// bounce on repulsion gel) and looks where it looked.
		if( replay.m_fell != body_reason_t::none ) {
			command           = { };
			command.m_angles  = replay.m_idle_now;
			command.m_buttons = button_duck;
			return true;
		}

		const std::int32_t run_tick = replay.run_tick( tick );

		if( run_tick < replay.m_demo.m_run_start || run_tick > replay.m_last_command )
			return false;

		// a server tick that passes no whole track tick (standing or slowing
		// into a link) is still, with the run's crouch there and its idle
		// view: each track tick's command runs once.
		// so is one whose track tick was given already, for a server tick after
		// which its body still couldn't take the step.
		if( run_tick == static_cast< std::int32_t >( std::floor( replay.track_at( tick - 1 ) ) ) ||
		    ( run_tick <= replay.m_given_tick && tick > replay.m_given_server ) ) {
			const demos::demo_usercmd_t* there = demos::usercmd_at( commands, run_tick );

			if( !there )
				return false;

			command               = { };
			command.m_angles      = replay.idle_view( there->m_command.m_angles );
			command.m_buttons     = there->m_command.m_buttons & button_duck;
			replay.m_command_tick = std::max( replay.m_command_tick, run_tick );
			return true;
		}

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( commands, run_tick );

		if( !recorded )
			return false;

		replay.m_command_tick = std::max( replay.m_command_tick, run_tick );

		if( run_tick > replay.m_given_tick ) {
			replay.m_given_tick   = run_tick;
			replay.m_given_server = tick;
		}

		const demos::usercmd_t* before = recorded == commands.data( ) ? nullptr : &( recorded - 1 )->m_command;
		command_from( recorded->m_command, command );
		replay.use_ours( recorded->m_command, run_tick, command );
		replay.wait_shot( recorded->m_command, before, run_tick, command );
		replay.spare_portals( run_tick, command );

		// a shot or use aims as in the run and ends the easing back (a portal
		// fired right after a wait landed elsewhere).
		if( ( command.m_buttons & ( button_attack | button_attack2 | button_use ) ) != 0 )
			replay.m_idle_easing = 0;
		else
			command.m_angles = replay.idle_view( command.m_angles );

		if( replay.m_swap_portals ) {
			const std::uint32_t shots = command.m_buttons & ( button_attack | button_attack2 );
			command.m_buttons         = ( command.m_buttons & ~( button_attack | button_attack2 ) ) |
			                    ( ( shots & button_attack ) ? button_attack2 : 0u ) |
			                    ( ( shots & button_attack2 ) ? button_attack : 0u );
		}

		return true;
	}
}
