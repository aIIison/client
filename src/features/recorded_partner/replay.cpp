#include "replay.h"

#include "console.h"
#include "demos/demos.h"
#include "server/entities.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

// plays a run's demo as a player of our game: placed each tick where the run
// was, with its commands, view and signals.
namespace p2sr::recorded_partner {
	namespace {
		// did the run's crouch key count at a tick? where the run lagged, it was pressed long before the crouch.
		bool crouch_counts( const std::vector< demos::runner_state_t >& states, std::int32_t at ) noexcept {
			const demos::runner_state_t* now  = demos::runner_at( states, at );
			const demos::runner_state_t* soon = demos::runner_at( states, at + demos::packet_ticks );

			// in a jump the game has to see a held one (docs/re/demo_playback.md).
			if( !now || !soon || now->m_jumped )
				return true;

			return now->m_ducked || now->m_ducking || soon->m_ducked || soon->m_ducking;
		}

		// its portal buttons exchanged.
		std::uint32_t swapped_shots( std::uint32_t buttons ) noexcept {
			const std::uint32_t shots = buttons & ( sdk::IN_ATTACK | sdk::IN_ATTACK2 );

			return ( buttons & ~( sdk::IN_ATTACK | sdk::IN_ATTACK2 ) ) |
			       ( ( shots & sdk::IN_ATTACK ) ? sdk::IN_ATTACK2 : 0u ) |
			       ( ( shots & sdk::IN_ATTACK2 ) ? sdk::IN_ATTACK : 0u );
		}
	}

	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept {
		const auto found = std::lower_bound(
		    signals.begin( ), signals.end( ), tick,
		    []( const partner_signal_t& signal, std::int32_t wanted ) { return signal.m_tick < wanted; } );

		return static_cast< std::size_t >( found - signals.begin( ) );
	}

	// -- set-up and end --

	Replay::~Replay( ) {
		clear( );
	}

	void Replay::set_sources( const replay_sources_t& sources, const char* name ) {
		clear( );
		m_sources     = sources;
		m_name        = name;
		m_move_failed = false;
		m_failed      = false;
		m_no_trace    = false;
		m_no_fade     = false;
	}

	void Replay::set_slot( std::int32_t slot ) {
		if( slot != m_slot )
			release( );

		m_slot = slot;
	}

	void Replay::release( ) {
		report_off( );
		leave_way( );

		if( m_start_tick >= 0 && m_stand != body_reason_t::none )
			console_detail( "[p2sr] %s: its body still stands at track tick %d after %d ticks (%s)\n", m_name,
			                whole_tick( ), m_stood, body_reason_name( m_stand ) );

		// the player's commands are its own again.
		if( m_source_set && m_sources.m_set_source )
			m_sources.m_set_source( m_sources.m_context, m_slot, nullptr, nullptr );

		m_source_set = false;
		m_start_tick = -1;

		// and it can be hurt again.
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

	void Replay::forget( ) {
		leave_way( );
		report_outcomes( );
		m_demo         = { };
		m_last_command = 0;
		m_ended        = false;

		// the ticks it was followed to.
		m_last_tick              = -1;
		m_played.m_newest_server = -1;
		m_view.m_tick            = -1;
		forget_commands( );

		// the run's signals, drops and outcomes.
		m_played.m_signal_tick  = -1;
		m_played.m_next_signal  = 0;
		m_played.m_drop_tick    = -1;
		m_played.m_next_drop    = 0;
		m_played.m_outcome_tick = -1;
		m_played.m_next_outcome = 0;
		m_heard_tick            = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = { };
		m_own_portals[ 1 ] = { };

		// the counts.
		m_counts = { };
		m_placed = 0;
		m_jumps  = 0;
		m_jumped = false;

		// what was found of our game.
		m_holds.clear( );
		m_states.clear( );
		m_game.m_live.clear( );
		m_tie_states.clear( );
		m_game.m_use_live.clear( );
		m_game.m_change_live.clear( );
		m_game.m_gate_live.clear( );
		m_game.m_gate_indices.clear( );
		m_game.m_gate_entities.clear( );
		m_game.m_bridges.clear( );
		m_buttons.clear( );
		m_search = { };

		// the clock and the body.
		m_into         = 0.0;
		m_track_tick   = -1;
		m_rate         = 1.0;
		m_waited       = 0;
		m_blocked_link = -1;
		m_stand        = body_reason_t::none;
		m_fell         = body_reason_t::none;
		m_asked        = -1.0;
		m_recovery     = { };
		clear_aside( );
	}

	void Replay::forget_commands( ) {
		m_played.m_command_tick = -1;
		m_played.m_given_tick   = -1;
		m_played.m_given_server = -1;
		m_played.m_crouch_left  = -1;
		m_shot.m_from           = -1;
		m_shot.m_fire           = -1;
		m_shot.m_decided        = -1;
	}

	// -- a level starts --

	bool Replay::start( std::int32_t level_tick ) {
		m_start_tick = level_tick;
		m_last_tick  = -1;

		// its commands, shots, view, signals and drops are all still to come.
		forget_commands( );
		m_played.m_newest_server = -1;
		m_view.m_tick            = -1;
		m_played.m_signal_tick   = -1;
		m_played.m_next_signal   = 0;
		m_played.m_drop_tick     = -1;
		m_played.m_next_drop     = 0;

		// without a hull trace it has no body, so it plays on its own clock.
		m_exact = m_exact_next;

		if( !m_exact && !traces( ) ) {
			m_exact = true;

			if( !m_no_trace && m_sources.m_problem )
				m_sources.m_problem( m_sources.m_context,
				                     "recorded partner: no hull trace on this OS, timing is Exact" );

			m_no_trace = true;
		}

		m_adapts = !m_exact;
		m_exact  = m_exact || m_in_step;

		reset_clock( );
		reset_objects( );
		m_ended = false;

		return take_controls( );
	}

	// the player's commands come from the demo, whatever gave them before.
	bool Replay::take_controls( ) {
		if( !m_sources.m_place )
			return false;

		m_source_set = m_slot >= 0 && m_sources.m_set_source &&
		               m_sources.m_set_source( m_sources.m_context, m_slot, member_callback< &Replay::command_for >,
		                                       this );

		return m_source_set;
	}

	bool Replay::traces( ) const {
		sweep_t probe{ };

		return m_sources.m_sweep &&
		       m_sources.m_sweep( m_sources.m_context, { }, { }, { }, { 1.0f, 1.0f, 1.0f }, nullptr, 0, -1, probe );
	}

	void Replay::reset_clock( ) {
		leave_way( );
		m_into                = 0.0;
		m_track_tick          = -1;
		m_rate                = 1.0;
		m_stop                = 0.0;
		m_waited              = 0;
		m_blocked_link        = -1;
		m_stand               = body_reason_t::none;
		m_fell                = body_reason_t::none;
		m_asked               = -1.0;
		m_game.m_looked_up    = false;
		m_game.m_keep_rest    = false;
		m_runner_before_known = false;
		m_recovery            = { };
		std::fill( std::begin( m_ring_ticks ), std::end( m_ring_ticks ), -1 );
		clear_aside( );

		// nothing is freed or used yet.
		std::fill( m_states.begin( ), m_states.end( ), link_state_t{ } );
		std::fill( m_tie_states.begin( ), m_tie_states.end( ), tie_state_t{ } );

		// a test's holds, but for those of the last level alone.
		const auto over = std::remove_if( m_holds.begin( ), m_holds.end( ),
		                                  []( const test_hold_t& hold ) { return hold.m_once; } );
		m_holds.erase( over, m_holds.end( ) );

		for( test_hold_t& hold : m_holds )
			hold.m_state = { };

		m_view.m_idling      = false;
		m_view.m_idle_easing = 0;

		// how far off its run it was.
		m_placed_known = false;
		m_off          = { };
	}

	void Replay::reset_objects( ) {
		for( partner_drop_t& drop : m_demo.m_drops ) {
			drop.m_ours    = -2;
			drop.m_checked = false;
			drop.m_left    = false;
		}

		for( partner_held_t& held : m_demo.m_held ) {
			held.m_done = false;
			held.m_had  = -1;
		}

		for( partner_fall_t& fall : m_demo.m_falls )
			fall.m_ours = -1;

		m_game.m_seen_count  = 0;
		m_game.m_seen_looked = -1;

		// the presses made together.
		for( press_pair_t& pair : m_pairs ) {
			not_pressed( pair );
			pair.m_own_mover   = { };
			pair.m_other_mover = { };
		}

		// the outcomes, once the last play's are reported.
		report_outcomes( );
		reset_outcomes( 0 );
		m_played.m_next_outcome = 0;
		m_played.m_outcome_tick = -1;
		m_relayed.clear( );
		m_own_portals[ 0 ] = { };
		m_own_portals[ 1 ] = { };
		m_heard_tick       = -1;
		m_counts           = { };
	}

	// the timeline starts over from there, as at the level's start: clocks and cursors that kept counting from
	// the old start skipped, after the move back, what they had passed, or held syncs off.
	void Replay::timer_started( std::int32_t tick ) {
		if( !m_source_set || m_start_tick < 0 )
			return;

		console_detail( "[p2sr] %s: our timer started at server tick %d, the run's at %d\n", m_name, tick,
		                m_demo.m_run_start );

		if( tick != m_start_tick )
			start( tick );
	}

	void Replay::timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept {
		if( !m_source_set || m_start_tick < 0 )
			return;

		if( ticks < 0 || m_demo.m_timer_start < 0 )
			return;

		// the run's start moves to where our timer has it, and the track with it.
		const std::int32_t moved = server_tick - ticks - m_start_tick;

		if( moved != 0 ) {
			m_played.m_given_tick   = -1;
			m_played.m_given_server = -1;
		}

		m_start_tick += moved;

		// but not of one on its way back: it goes to a tick of its run.
		if( m_track_tick >= 0 && m_way.m_phase == way_phase_t::none )
			m_into -= moved;
	}

	// -- each server tick --

	follow_t Replay::follow( std::int32_t server_tick, const player_state_t& player ) {
		if( !ready( ) || m_start_tick < 0 || server_tick == m_last_tick )
			return follow_t::none;

		if( m_start_tick == starts_later && server_tick < m_demo.m_run_start )
			m_start_tick = m_demo.m_run_start;

		// how many ticks have run since the last time?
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

		// on its way back only what falls in our game goes on, and what the runner does counts.
		if( m_way.m_phase != way_phase_t::none ) {
			watch_runner( server_tick );
			keep_tick( server_tick );

			if( !come_back( server_tick, player ) )
				return fail( );
		}

		if( m_way.m_phase != way_phase_t::none ) {
			fall( server_tick, ran );
			return follow_t::none;
		}

		if( m_recovery.m_target >= 0 )
			start_again( server_tick );

		if( m_ended )
			return after_end( server_tick, player.m_position );

		m_player_at = player.m_position;
		look_up_once( );
		fall( server_tick, ran );
		advance( server_tick, player );

		// is the run over?
		const std::int32_t tick = whole_tick( );

		if( tick > m_last_command ) {
			// said once, also when it goes back from there and ends again.
			const bool told       = m_recovery.m_end_told;
			m_ended               = true;
			m_recovery.m_end_told = true;
			report_off( );
			report_outcomes( );

			return told ? follow_t::none : follow_t::ended;
		}

		// off its track the game moves it, and nothing of its run plays.
		if( m_fell != body_reason_t::none ) {
			if( recovers( ) && !recover( server_tick, player ) )
				return fail( );

			return follow_t::none;
		}

		if( m_recovery.m_goal_count > 0 )
			end_tries( tick );

		if( recovers( ) )
			take_up_after_load( );

		// the player may need another try with what it made.
		if( recovers( ) && !go_for_player( server_tick, player.m_position ) )
			return fail( );

		// or what it did itself, or carries, is gone.
		if( recovers( ) && m_way.m_phase == way_phase_t::none && !go_for_work( server_tick, player.m_position ) )
			return fail( );

		if( m_way.m_phase != way_phase_t::none )
			return follow_t::none;

		// what the run did up to this tick.
		signal( tick );
		place_drops( tick );
		fly( tick );
		press_together( tick, server_tick );
		outcomes( tick, server_tick );

		// where is it now? the server can run fewer of the player's commands in a frame than it runs ticks, so
		// it is where the run was after its newest command, not at the server's tick.
		// standing, it is at the track's place there; slowing, between its ticks, as fast as the track plays.
		const std::int32_t at       = player_tick( server_tick );
		const bool         standing = m_into >= m_stop - 1e-9;
		const bool         between  = at == tick && track( ) > tick;
		path_t             path{ };

		if( !( between ? path_at( m_demo.m_moments, track( ), path ) : path_at( m_demo.m_moments, at, path ) ) )
			return follow_t::none;

		idle( standing, tick, player );
		keep_crouch( at, standing );
		set_motion( path, at, standing );

		if( !place( player, path, ran, at ) )
			return fail( );

		// after it, so what it holds comes through a portal on the same tick.
		hold_objects( tick, path );

		return follow_t::none;
	}

	// our entities its links and its body read, once a level.
	void Replay::look_up_once( ) {
		if( m_game.m_looked_up || !m_adapts )
			return;

		look_up( m_game.m_keep_rest );
		look_up_body( m_game.m_keep_rest );
		m_game.m_looked_up = true;
	}

	void Replay::stop_damage( ) {
		std::int64_t damage{ };

		if( !m_sources.m_set_damage || !m_sources.m_field )
			return;

		if( !m_sources.m_field( m_sources.m_context, m_slot + 1, "m_takedamage", damage ) ||
		    damage == sdk::DAMAGE_NO )
			return;

		// kept for the end of the run (release).
		if( m_sources.m_set_damage( m_sources.m_context, m_slot, sdk::DAMAGE_NO ) )
			m_damage = static_cast< std::uint8_t >( damage );
	}

	void Replay::keep_crouch( std::int32_t at, bool standing ) {
		const demos::runner_state_t* runner = demos::runner_at( m_demo.m_runner_states, at );

		// where its run's was whole, ours may become so too.
		const bool waits = standing && runner && !runner->m_ducked;

		if( ( !waits && m_played.m_crouch_left < 0 ) || !m_sources.m_field || !m_sources.m_set_crouch_time )
			return;

		std::int64_t begun{ };
		m_sources.m_field( m_sources.m_context, m_slot + 1, "m_Local.m_bDucking", begun );

		if( begun == 0 ) {
			m_played.m_crouch_left = -1;
			return;
		}

		// still as far as where it began to stand, also on the tick it goes on.
		if( m_played.m_crouch_left >= 0 )
			m_sources.m_set_crouch_time( m_sources.m_context, m_slot, static_cast< std::int32_t >( m_played.m_crouch_left ) );
		else
			m_sources.m_field( m_sources.m_context, m_slot + 1, "m_Local.m_nDuckTimeMsecs", m_played.m_crouch_left );

		if( !waits )
			m_played.m_crouch_left = -1;
	}

	void Replay::set_motion( path_t& path, std::int32_t at, bool standing ) const {
		if( standing )
			path.m_velocity = { };
		else {
			// as fast as the track plays.
			const auto rate = static_cast< float >( m_rate );
			path.m_velocity = { path.m_velocity.m_x * rate, path.m_velocity.m_y * rate, path.m_velocity.m_z * rate };

			path_t before{ };

			if( path_at( m_demo.m_moments, at - 1, before ) )
				give_rise( path, before );

			own_velocity( path, at );
		}

		const aside_at_t aside = aside_at( at );
		path.m_position        = offset_by( path.m_position, aside.m_off );
		path.m_velocity        = offset_by( path.m_velocity, aside.m_move, ticks_per_second );
	}

	// a single player demo's packets come with every place it has, and tell how fast the runner was there: with that
	// the game's next step is the run's own, to the last digit.
	void Replay::own_velocity( path_t& path, std::int32_t at ) const {
		// halfway through a portal it is on either side.
		if( m_demo.m_robot != robot_t::none || path.m_portal )
			return;

		// the packet with the place of a tick is sent on the next one.
		const demos::runner_state_t* packet = demos::runner_at( m_demo.m_runner_states, at + 1 );

		if( packet && packet->m_tick == at + 1 )
			path.m_velocity = packet->m_velocity;
	}

	// as p2-practice plays a partner: each tick it is put where its run had it, in Exact clear of the other
	// player (else its body stops at them).
	bool Replay::place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at ) {
		if( m_placed_known )
			measure_off( player, path, at );

		// out of the other player's way.
		const demos::runner_state_t* runner = demos::runner_at( m_demo.m_runner_states, at );
		const bool                   ducked = runner && runner->m_ducked;
		vector_t                     to     = path.m_position;

		if( m_gives_way && m_exact )
			to = clear_of( to, ducked, m_watched );
		else if( m_gives_way && robots_collide( ) )
			to = beside( to, ducked, m_watched );

		m_placed_known = apart( to, path.m_position ) == 0.0f;

		// a jump counts only when it leaves the floor on the tick of its press, which ours can miss.
		if( runner && runner->m_jumped && m_sources.m_set_jumped )
			m_sources.m_set_jumped( m_sources.m_context, m_slot );

		if( player.m_ducked && m_sources.m_end_crouch && stands_up( m_demo, at, to, body_world( ) ) )
			m_sources.m_end_crouch( m_sources.m_context, m_slot );

		// near enough to be drawn smoothly? the game's own movement stays on: it runs the run's command from
		// there, to the run's next place, crouches it and touches the triggers on its way.
		const float away = apart( player.m_position, to );

		if( away <= jump_reach * static_cast< float >( ran ) )
			return m_sources.m_place( m_sources.m_context, m_slot, to, path.m_velocity );

		// else it is a teleport.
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

	// how far that tick took it from its run (one on its run's place before).
	void Replay::measure_off( const player_state_t& player, const path_t& path, std::int32_t at ) {
		const float off = apart( player.m_position, path.m_position );

		// a portal the run went through, where ours didn't, is counted apart.
		if( off > jump_reach ) {
			++m_off.m_trips;
			return;
		}

		m_off.m_total += off;
		++m_off.m_ticks;

		if( off > m_off.m_most ) {
			m_off.m_most = off;
			m_off.m_at   = at;
		}
	}

	void Replay::report_off( ) {
		if( m_off.m_ticks > 0 )
			console_detail( "[p2sr] %s: off its run after each server tick: %.2f units on average over %u ticks, %.1f "
			                "at most at run tick %d; %u portal trips\n",
			                m_name, m_off.m_total / static_cast< double >( m_off.m_ticks ), m_off.m_ticks,
			                static_cast< double >( m_off.m_most ), m_off.m_at, m_off.m_trips );

		m_off.m_ticks = 0;
		m_off.m_trips = 0;
	}

	// the run's pings, countdowns and taunts up to its tick, each once.
	void Replay::signal( std::int32_t tick ) {
		const std::vector< partner_signal_t >& signals = m_demo.m_signals;

		// back in time (a savestate, a restart) they come again, without those said before it went back.
		if( tick < m_played.m_signal_tick )
			m_played.m_next_signal = first_signal( signals, std::max( tick, m_recovery.m_said_until + 1 ) );

		m_played.m_signal_tick = tick;

		while( m_played.m_next_signal < signals.size( ) && signals[ m_played.m_next_signal ].m_tick <= tick ) {
			const partner_signal_t& played = signals[ m_played.m_next_signal++ ];

			// after a jump ahead the skipped ones don't.
			if( tick - played.m_tick > signal_late_ticks )
				continue;

			m_sources.m_run( m_sources.m_context, played.m_command.c_str( ) );
			console_detail( "[p2sr] %s: signal at run tick %d: %.40s\n", m_name, played.m_tick,
			                played.m_command.c_str( ) );
		}
	}

	std::int32_t Replay::player_tick( std::int32_t server_tick ) const noexcept {
		const std::int32_t server = run_tick( server_tick );

		if( m_played.m_command_tick < m_demo.m_run_start || m_played.m_command_tick > server )
			return server;

		return server - m_played.m_command_tick <= max_step ? m_played.m_command_tick : server;
	}

	// -- its view --

	// the client draws its player between the last two positions it got, a server step behind the newest: the
	// view goes with it, so the run's turns are as smooth on the screen as its moves.
	double Replay::view( std::int32_t server_tick, float frame_time ) {
		if( !ready( ) || m_start_tick < 0 )
			return -1.0;

		// after its run's end only its way back has one.
		if( m_ended ) {
			if( m_way.m_phase != way_phase_t::none && m_sources.m_set_view )
				m_sources.m_set_view( m_sources.m_context, m_slot, m_view.m_idle_now );

			return -1.0;
		}

		// did the server send a new position?
		if( server_tick != m_view.m_tick ) {
			m_view.m_step  = m_view.m_tick >= 0 ? std::clamp( server_tick - m_view.m_tick, 1, max_step ) : 1;
			m_view.m_tick  = server_tick;
			m_view.m_since = 0.0f;
		}

		// this frame is drawn about a frame's time after the last.
		m_view.m_since += frame_time;

		const double drawn = view_tick( player_tick( server_tick ) );
		vector_t     view{ };

		if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), drawn, view ) )
			return -1.0;

		if( m_sources.m_set_view )
			m_sources.m_set_view( m_sources.m_context, m_slot, idle_view( view ) );

		return drawn;
	}

	double Replay::view_tick( std::int32_t now ) const {
		const double drawn = drawn_tick( now, m_view.m_step, m_view.m_since );

		// the runner's own screen showed their mouse at once, a step before the player drawn, but no portal the
		// player isn't through yet.
		if( m_own_view ) {
			const double own  = drawn + static_cast< double >( m_view.m_step );
			const auto   last = static_cast< std::int32_t >( std::ceil( own ) );

			return std::min( own, static_cast< double >( next_trip( now, last ) ) );
		}

		// where the run crossed a portal since, the client already shows the player past it (the crossing isn't
		// drawn in between), and the view is the newest.
		const auto from = static_cast< std::int32_t >( std::floor( drawn ) );

		return next_trip( from, now ) < now ? static_cast< double >( now ) : drawn;
	}

	// the first tick from one to another on which the run went through a portal; to when it did on none.
	std::int32_t Replay::next_trip( std::int32_t from, std::int32_t to ) const {
		path_t path{ };

		for( std::int32_t tick = from; tick < to; ++tick ) {
			if( path_at( m_demo.m_moments, tick, path ) && path.m_portal )
				return tick;
		}

		return to;
	}

	// standing, it looks where the run looked there, or at the other player when they come near, turning slowly. what
	// it carries turns with its view, off the button it holds down with it: then it goes on looking there.
	void Replay::idle( bool standing, std::int32_t tick, const player_state_t& player ) {
		// once it goes on, its view eases back to the run's.
		if( !standing ) {
			if( m_view.m_idling )
				m_view.m_idle_easing = view_apart( m_view.m_idle_now, m_view.m_idle_run ) > idle_turn ? idle_ease : 0;
			else if( m_view.m_idle_easing > 0 )
				--m_view.m_idle_easing;

			m_view.m_idling = false;
			return;
		}

		// it just stopped: from the run's view there.
		if( !m_view.m_idling ) {
			if( !view_at( m_demo.m_commands, m_demo.m_moments, std::max( m_demo.m_lag, 0 ), tick, m_view.m_idle_run ) )
				return;

			m_view.m_idle_now    = m_view.m_idle_run;
			m_view.m_idling      = true;
			m_view.m_idle_easing = 0;
		}

		const bool carrying = std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ),
		                                   [ & ]( const partner_held_t& held ) { return carries( held, tick ); } );
		const bool watching = m_watched.m_known && !carrying &&
		                      apart( m_watched.m_position, player.m_position ) <= idle_watch_reach;
		const vector_t wanted = watching ? facing( player.m_position, m_watched.m_position ) : m_view.m_idle_run;

		m_view.m_idle_now = turned_toward( m_view.m_idle_now, wanted, idle_turn );
	}

	vector_t Replay::idle_view( const vector_t& run ) const noexcept {
		if( m_view.m_idling )
			return m_view.m_idle_now;

		if( m_view.m_idle_easing <= 0 )
			return run;

		return view_between( run, m_view.m_idle_now,
		                     static_cast< float >( m_view.m_idle_easing ) / static_cast< float >( idle_ease ) );
	}

	// -- its commands --

	// the command the player made for the run's tick the engine asks about; nothing before the run or after
	// it. a batch's older commands come again.
	bool Replay::command_for( std::int32_t tick, player_command_t& command ) {
		const std::vector< demos::demo_usercmd_t >& commands = m_demo.m_commands;

		if( commands.empty( ) || m_start_tick < 0 )
			return false;

		m_played.m_newest_server = std::max( m_played.m_newest_server, tick );

		// off its track it makes itself small (no new overlap in the air, no
		// bounce on repulsion gel) and looks where it looked.
		if( m_fell != body_reason_t::none || m_way.m_phase != way_phase_t::none ) {
			command           = { };
			command.m_angles  = m_view.m_idle_now;
			command.m_buttons = way_buttons( );
			return true;
		}

		const std::int32_t track_tick = run_tick( tick );

		if( track_tick < m_demo.m_run_start || track_tick > m_last_command )
			return false;

		// each track tick's command runs once.
		if( stands_on( track_tick, tick ) )
			return still_command( track_tick, command );

		const demos::demo_usercmd_t* recorded = demos::usercmd_at( commands, track_tick );

		if( !recorded )
			return false;

		m_played.m_command_tick = std::max( m_played.m_command_tick, track_tick );

		if( track_tick > m_played.m_given_tick ) {
			m_played.m_given_tick   = track_tick;
			m_played.m_given_server = tick;
		}

		// the recorded one, with what it uses and shoots fitted to our game.
		const demos::usercmd_t* before = recorded == commands.data( ) ? nullptr : &( recorded - 1 )->m_command;
		const demos::usercmd_t  made   = without_done( recorded->m_command, track_tick, tick );
		command_from( made, command );
		use_ours( made, track_tick, command );
		wait_shot( made, before, track_tick, command );
		spare_portals( track_tick, command );

		if( !crouch_counts( m_demo.m_runner_states, track_tick ) )
			command.m_buttons &= ~sdk::IN_DUCK;

		// a shot or use aims as in the run and ends the easing back (a portal
		// fired right after a wait landed elsewhere).
		if( ( command.m_buttons & fire_buttons ) != 0 )
			m_view.m_idle_easing = 0;
		else
			command.m_angles = idle_view( command.m_angles );

		if( m_swap_portals )
			command.m_buttons = swapped_shots( command.m_buttons );

		return true;
	}

	// a server tick that passes no whole track tick (standing or slowing into a link), or whose track tick was
	// given already, for a server tick after which its body still couldn't take the step.
	bool Replay::stands_on( std::int32_t track_tick, std::int32_t tick ) const noexcept {
		if( track_tick == static_cast< std::int32_t >( std::floor( track_at( tick - 1 ) ) ) )
			return true;

		return track_tick <= m_played.m_given_tick && tick > m_played.m_given_server;
	}

	// still, with the run's crouch there and its idle view.
	bool Replay::still_command( std::int32_t track_tick, player_command_t& command ) {
		const demos::demo_usercmd_t* there = demos::usercmd_at( m_demo.m_commands, track_tick );

		if( !there )
			return false;

		command                 = { };
		command.m_angles        = idle_view( there->m_command.m_angles );
		m_played.m_command_tick = std::max( m_played.m_command_tick, track_tick );

		if( crouch_counts( m_demo.m_runner_states, track_tick ) )
			command.m_buttons = there->m_command.m_buttons & sdk::IN_DUCK;

		return true;
	}
}
