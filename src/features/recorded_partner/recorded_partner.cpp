#include "recorded_partner.h"

#include "callback.h"
#include "console.h"
#include "display_format.h"
#include "find_or_add.h"
#include "level_end.h"
#include "report.h"
#include "text.h"
#include "challenge_mode/cm_model.h"
#include "coop/robot_switch.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

// a session with a recorded partner: what starts and ends it, the demo it fetches for each map, and the
// partner's part in every frame.
namespace p2sr::recorded_partner {
	namespace {
		// the setting stores the partner's robot (what its
		// key says); its row reads from the player's side: You play Blue
		// is a partner playing orange.
		constexpr setting_choice_t robots[]{
		    { "orange", "Blue (Atlas)" },
		    { "blue", "Orange (P-body)" },
		};
		constexpr setting_choice_t timings[]{
		    { "adaptive", "Adaptive" },
		    { "strict", "Exact" },
		};

		// a map the partner can play: coop, and its name fits.
		bool partner_map( const char* map ) noexcept {
			return cm::coop_map( map ) && std::strlen( map ) < max_map_name;
		}

		// You play.
		setting_info_t robot_setting_info( ) noexcept {
			setting_info_t info{ };
			info.m_name         = robot_setting;
			info.m_owner        = "client";
			info.m_section      = "Practice";
			info.m_label        = "You play";
			info.m_description  = "A board run's partner plays the other robot.";
			info.m_type         = setting_type_t::choice;
			info.m_default_text = "orange";
			info.m_choices      = robots;
			info.m_choice_count = std::size( robots );

			return info;
		}

		// Recorded partner, on or off.
		setting_info_t row_setting_info( ) noexcept {
			setting_info_t info{ };
			info.m_name        = row_setting;
			info.m_owner       = "client";
			info.m_section     = "Practice";
			info.m_label       = "Recorded partner";
			info.m_description = "Replays a board run's partner. Switching it on starts the chamber again.";
			info.m_type        = setting_type_t::toggle;
			info.m_maximum     = 1.0;

			return info;
		}
	}

	setting_info_t timing_setting_info( ) noexcept {
		setting_info_t info{ };
		info.m_name         = timing_setting;
		info.m_owner        = "client";
		info.m_section      = "Practice";
		info.m_label        = "Partner timing";
		info.m_description  = "Adaptive waits for what it needs from you. Exact plays its recording, tick for tick.";
		info.m_type         = setting_type_t::choice;
		info.m_default_text = "adaptive";
		info.m_choices      = timings;
		info.m_choice_count = std::size( timings );

		return info;
	}

	replay_sources_t replay_sources( const sources_t& sources ) noexcept {
		replay_sources_t out{ };
		out.m_set_source      = sources.m_set_source;
		out.m_teleport        = sources.m_teleport;
		out.m_run             = sources.m_run;
		out.m_entity          = sources.m_entity;
		out.m_move            = sources.m_move;
		out.m_problem         = sources.m_problem;
		out.m_context         = sources.m_context;
		out.m_set_view        = sources.m_set_view;
		out.m_place           = sources.m_place;
		out.m_field           = sources.m_field;
		out.m_paint           = sources.m_paint;
		out.m_sweep           = sources.m_sweep;
		out.m_sweep_past      = sources.m_sweep_past;
		out.m_players_collide = sources.m_players_collide;
		out.m_set_damage      = sources.m_set_damage;
		out.m_set_jumped      = sources.m_set_jumped;
		out.m_end_crouch      = sources.m_end_crouch;
		out.m_set_crouch_time = sources.m_set_crouch_time;
		out.m_fade            = sources.m_fade;

		return out;
	}

	// -- set up --

	RecordedPartner::RecordedPartner( )
	    : Feature{ "recorded_partner",
	               "practise a coop map with a recorded partner from the Practice screen: in Solo Co-op the other robot "
	               "replays a board run's partner from its demo, adapting to you where its run needed its runner or "
	               "repeating its run exactly" } {
		practice_only( );

		// at a map load the switched robot lets go while the last level's partner is still known.
		after< coop::RobotSwitch >( );
	}

	RecordedPartner::~RecordedPartner( ) {
		remove( );
	}

	bool RecordedPartner::install( const sources_t& sources ) {
		remove( );

		// what it can't do without.
		if( !sources.m_events || !sources.m_config || !sources.m_demo )
			return false;

		if( !sources.m_set_source || !sources.m_teleport || !sources.m_run )
			return false;

		if( !sources.m_place || !sources.m_start )
			return false;

		m_sources = sources;
		m_replay.set_sources( replay_sources( sources ), "recorded_partner" );

		// its settings.
		m_robot_setting  = find_or_add( *m_sources.m_config, robot_setting_info( ) );
		m_timing_setting = find_or_add( *m_sources.m_config, timing_setting_info( ) );
		m_row_setting    = find_or_add( *m_sources.m_config, row_setting_info( ) );

		const bool added = m_robot_setting != invalid_setting && m_timing_setting != invalid_setting &&
		                   m_row_setting != invalid_setting;

		// and the events it follows.
		const bool listening = added && listen( *m_sources.m_events );
		m_installed          = listening;

		if( !listening )
			remove( );

		return listening;
	}

	bool RecordedPartner::listen( Events& events ) {
		const bool level = events.add_listener< map_loaded_event_t >( member_callback< &RecordedPartner::on_map_loaded >, this ) &&
		                   events.add_listener< level_start_event_t >( member_callback< &RecordedPartner::on_level_start >, this ) &&
		                   events.add_listener< mode_changed_event_t >( member_callback< &RecordedPartner::on_mode >, this ) &&
		                   events.add_listener< frame_event_t >( member_callback< &RecordedPartner::on_frame >, this );

		return level && events.add_listener< portal_placed_event_t >( member_callback< &RecordedPartner::on_portal >, this ) &&
		       events.add_listener< player_spawn_event_t >( member_callback< &RecordedPartner::on_spawn >, this ) &&
		       events.add_listener< cm_timer_start_event_t >( member_callback< &RecordedPartner::on_timer_start >, this ) &&
		       events.add_listener< entity_input_event_t >( member_callback< &RecordedPartner::on_input >, this ) &&
		       events.add_listener< cm_timer_stop_event_t >( member_callback< &RecordedPartner::on_timer_stop >, this ) &&
		       events.add_listener< coop_level_transition_event_t >( member_callback< &RecordedPartner::on_transition >, this );
	}

	void RecordedPartner::remove( ) {
		stop( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_installed = false;
		m_sources   = { };
		m_replay.set_sources( { }, "recorded_partner" );
	}

	void RecordedPartner::set_enabled( bool enabled ) {
		if( !enabled )
			stop( );
	}

	// -- a session --

	bool RecordedPartner::arm( const char* map ) {
		if( !m_installed || !on( ) || !partner_map( map ) )
			return false;

		stop( );
		m_session = true;

		return arm_map( map );
	}

	// the partner for one map of the session, with the WR of that map.
	bool RecordedPartner::arm_map( const char* map ) {
		drop( );
		copy_text( m_map, sizeof( m_map ), map );
		m_robot    = partner_robot( );
		m_fetching = true;
		m_replay.set_slot( robot_slot( m_robot ) );
		fetch( );

		return true;
	}

	void RecordedPartner::stop( ) {
		report_view( );
		drop( );
		unname( );
		m_session = m_session_started = m_left_to_menu = false;

		// recoveries are a full run's alone.
		if( m_full.m_on )
			m_replay.set_recovers( false );

		m_full = { };
	}

	void RecordedPartner::hold_run_start( std::int32_t tick ) {
		if( m_sources.m_set_run_start )
			m_sources.m_set_run_start( m_sources.m_context, tick );
	}

	// the partner in play goes; the session stays.
	void RecordedPartner::drop( ) {
		m_replay.clear( );
		hold_run_start( -1 );
		m_map[ 0 ] = '\0';
		m_fetching = false;
		m_files    = { };
		m_cued = m_wait_link = -1;
		m_stand_cued         = body_reason_t::none;
	}

	bool RecordedPartner::run_clock( const char* map, std::int32_t& run_start, std::int32_t& timer_seen,
	                                 std::int32_t& last_command ) const noexcept {
		if( !map || !m_replay.ready( ) || std::strcmp( map, m_map ) != 0 )
			return false;

		run_start    = m_replay.demo( ).m_run_start;
		timer_seen   = m_replay.demo( ).m_timer_seen;
		last_command = m_replay.last_command( );

		return true;
	}

	// an orange partner is the second splitscreen player: the coop scoreboard shows its runner's name once the level
	// has that player. a blue one is the first, whose name is the player's own Steam name (docs/re/coop.md, "The
	// second player's name").
	void RecordedPartner::name_partner( ) {
		if( !m_sources.m_name || m_replay.start_tick( ) < 0 || !m_replay.ready( ) )
			return;

		const char* runner = m_replay.demo( ).m_runner;

		if( m_robot != robot_t::orange || !runner[ 0 ] ) {
			unname( );
			return;
		}

		m_named = m_sources.m_name( m_sources.m_context, runner ) || m_named;
	}

	void RecordedPartner::unname( ) {
		if( m_named && m_sources.m_name )
			m_sources.m_name( m_sources.m_context, nullptr );

		m_named = false;
	}

	void RecordedPartner::say( const char* text ) {
		console_print( "[p2sr] recorded_partner: %s\n", text );

		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, text );
	}

	// -- its demo --

	// asks the boards for the partner's demo until it is there; then reads
	// it on a thread of its own.
	void RecordedPartner::fetch( ) {
		// the partner's is there: the other robot's next.
		if( !m_files.m_path.empty( ) ) {
			fetch_other( );
			return;
		}

		// how far are the boards?
		char               path[ 512 ];
		std::int32_t       ticks{ };
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, m_robot, path, sizeof( path ),
		                                             &ticks );

		switch( state ) {
		case demo_state_t::unknown:
		case demo_state_t::downloading:
			return;

		case demo_state_t::no_demo:
			say( "The board run has no demo of the partner's robot, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;

		case demo_state_t::failed:
			say( "The partner's demo couldn't be downloaded, so there is no recorded partner" );
			m_fetching = false;
			unname( );
			return;

		case demo_state_t::ready:
			break;
		}

		m_files.m_path  = path;
		m_files.m_ticks = ticks;
		fetch_other( );
	}

	// the other robot's demo of the run, for the run's timer when the partner's hasn't it: a guest's demo can begin
	// after the timer started. without it the partner plays all the same, placed by the run's time.
	void RecordedPartner::fetch_other( ) {
		char               path[ 512 ];
		const robot_t      other = m_robot == robot_t::blue ? robot_t::orange : robot_t::blue;
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, other, path, sizeof( path ), nullptr );

		if( state == demo_state_t::unknown || state == demo_state_t::downloading )
			return;

		if( state == demo_state_t::ready && m_files.m_path != path )
			m_files.m_other = path;

		if( m_sources.m_game_root )
			m_files.m_game_root = m_sources.m_game_root( );

		m_fetching = false;

		// read in a moment, and then the run's start is known.
		hold_run_start( starts_later );
		m_replay.load( m_files, robot_slot( m_robot ) );
	}

	namespace {
		// where the run's start comes from, for the log.
		const char* start_source( const replay_demo_t& demo ) noexcept {
			if( demo.m_shared_timer )
				return "the timer's start in the other robot's demo";

			return demo.m_timer_start >= 0 ? "its timer's start" : "placed by the run's time";
		}

		void log_links( const replay_demo_t& demo ) {
			console_detail( "[p2sr] recorded_partner: its track has %zu links\n", demo.m_links.size( ) );

			for( const link_t& link : demo.m_links ) {
				const char* what = link.m_gates[ 0 ].m_name[ 0 ] ? link.m_gates[ 0 ].m_name : link.m_target;

				console_detail(
				    "[p2sr] recorded_partner: %s link: made %d, used %d, blocks at %d (loiters from %d), "
				    "lag %d (%s)\n",
				    link_kind_name( link.m_kind ), link.m_made, link.m_used, link.m_block, link.m_loiter, link.m_lag, what );
			}
		}

		void log_ties( const replay_demo_t& demo ) {
			for( const tie_t& tie : demo.m_ties )
				console_detail( "[p2sr] recorded_partner: %s tie on its %s: made %d, touched from %d to %d, ended %d, "
				                "holds it from %d to %d\n",
				                tie_kind_name( tie.m_kind ), thing_kind_name( tie.m_touch.m_kind ), tie.m_touch.m_made,
				                tie.m_touch.m_first, tie.m_touch.m_last, tie.m_touch.m_end, tie.m_block,
				                last_held( tie ) );
		}
	}

	void RecordedPartner::take_loaded( ) {
		if( !m_replay.take( ) ) {
			say( "The partner's demo couldn't be read, so there is no recorded partner" );
			drop( );
			unname( );
			return;
		}

		run_taken( );
	}

	// the run's start is known now, and what was read goes to the log.
	void RecordedPartner::run_taken( ) {
		++m_runs_read;

		const replay_demo_t& demo = m_replay.demo( );
		hold_run_start( demo.m_run_start );

		const char* robot  = m_robot == robot_t::blue ? "blue" : "orange";
		const char* runner = demo.m_runner[ 0 ] ? demo.m_runner : "a runner";

		console_detail( "[p2sr] recorded_partner: %s plays %s from %s's demo of %zu commands, its run from server tick "
		                "%d (%s) to %d, its first command at %d, "
		                "its commands %d ticks late%s, %zu pings and taunts, %zu drops, its board time %d ticks\n",
		                m_map, robot, runner, demo.m_commands.size( ), demo.m_run_start, start_source( demo ),
		                m_replay.last_command( ), demo.m_commands.front( ).m_tick, std::max( demo.m_lag, 0 ),
		                demo.m_lag < 0 ? " (no packet tells)" : "", demo.m_signals.size( ), demo.m_drops.size( ),
		                m_files.m_ticks );
		log_links( demo );
		log_ties( demo );

		name_partner( );
	}

	bool RecordedPartner::strict_timing( ) const noexcept {
		// a full run is always adaptive.
		if( m_full.m_on )
			return false;

		const char* timing = m_sources.m_config->text( m_timing_setting );
		return timing && std::strcmp( timing, "strict" ) == 0;
	}

	// -- savestates and status --

	std::string RecordedPartner::status( ) const {
		char body[ 40 ];
		body_status( body, sizeof( body ) );

		return std::string{ "partner body: " } + body;
	}

	void RecordedPartner::report( Report& report ) const {
		const char* word = state_word( );

		if( on( ) && m_replay.started( ) )
			word = "controlling";
		else if( on( ) && armed( ) )
			word = m_replay.ready( ) ? "ready" : "preparing";
		else if( on( ) && m_full.m_on )
			word = "no_segment";
		else if( on( ) && m_session )
			word = "waiting";

		report.state( "recorded_partner", word );
		report.value( "robot", slot( ) < 0 ? "none" : robot_name( m_robot ) );
		report.value( "full_run", m_full.m_on );
		report.value( "run_over", m_full.m_ended || m_full.m_over );
	}

	void RecordedPartner::body_status( char* text, std::size_t size ) const noexcept {
		const char* way = on_foot( m_replay.way_back( ).m_phase ) ? "walks" : "fades";

		if( m_full.m_over )
			copy_text( text, size, "let go (the level is over)" );
		else if( !armed( ) || !m_replay.started( ) )
			copy_text( text, size, "none" );
		else if( m_replay.exact( ) )
			copy_text( text, size, "exact" );
		else if( m_replay.way_back( ).m_phase == way_phase_t::rests )
			std::snprintf( text, size, "rests (%s)", body_reason_name( m_replay.way_back( ).m_missing ) );
		else if( m_replay.way_back( ).m_use >= 0 )
			std::snprintf( text, size, "comes back for the player (%s)", way );
		else if( m_replay.way_back( ).m_phase != way_phase_t::none )
			std::snprintf( text, size, "comes back (%s)", way );
		else if( m_replay.fell( ) != body_reason_t::none )
			std::snprintf( text, size, "released (%s)", body_reason_name( m_replay.fell( ) ) );
		else if( m_replay.stand( ) == body_reason_t::none )
			copy_text( text, size, "on track" );
		else if( m_replay.stand( ) == body_reason_t::keep ) {
			const tie_t& tie = m_replay.demo( ).m_ties[ static_cast< std::size_t >( m_replay.stand_tie( ) ) ];
			std::snprintf( text, size, "stands (keep: %s)", thing_kind_name( tie.m_touch.m_kind ) );
		}
		else
			std::snprintf( text, size, "stands (%s)", body_reason_name( m_replay.stand( ) ) );
	}

	void RecordedPartner::savestate_done( bool load, std::size_t slot, bool worked ) {
		if( !worked || slot < 1 || slot > std::size( m_saved ) )
			return;

		clock_save_t& kept    = m_saved[ slot - 1 ];
		char*         map     = m_saved_map[ slot - 1 ];
		const bool    playing = armed( ) && m_replay.ready( );

		// saved: the clock is kept with its map.
		if( !load ) {
			if( playing ) {
				m_replay.save_clock( kept );
				copy_text( map, max_map_name, m_map );
			}
			else {
				kept     = { };
				map[ 0 ] = '\0';
			}

			return;
		}

		if( m_full.m_on && load_run_clock( kept, std::strcmp( map, m_map ) == 0 ) )
			return;

		// loaded: only the same map's goes back.
		if( playing && kept.m_kept && std::strcmp( map, m_map ) == 0 ) {
			m_replay.load_clock( kept );
			m_cued = m_wait_link = -1;
			m_stand_cued         = body_reason_t::none;
			m_rewound            = true;
		}
	}

	// -- the events --

	// in a session every coop map arms the partner for it (the same map, a restart, keeps it unless a takeover plays
	// another run); any other map ends the session.
	void RecordedPartner::on_map_loaded( const map_loaded_event_t& event ) {
		m_left_to_menu = false;

		if( !m_session )
			return;

		// its session says which run a level plays.
		if( m_full.m_on ) {
			run_loads( );
			return;
		}

		if( !partner_map( event.m_map ) ) {
			stop( );
			return;
		}

		// another map, or a takeover of this one began, and the WR was beaten since the partner read it.
		const bool same_map = std::strcmp( event.m_map, m_map ) == 0;

		if( !same_map || takeover_run_differs( ) ) {
			console_detail( "[p2sr] recorded_partner: %s %s\n",
			                same_map ? "it plays the takeover's run on" : "the session goes on to", event.m_map );
			arm_map( event.m_map );
			return;
		}

		// the run is still to come. level_start can be a long way off, while an instant restart's start is kept.
		m_replay.start( starts_later );
	}

	// the level's start is the timeline's: the run's start in the demo. the
	// player takes the other robot (a map load gives the first one back).
	void RecordedPartner::on_level_start( const level_start_event_t& event ) {
		if( m_full.m_on ) {
			run_level_started( event );
			return;
		}

		if( !armed( ) || !event.m_map || std::strcmp( event.m_map, m_map ) != 0 )
			return;

		// the player's robot.
		if( m_robot == robot_t::blue )
			m_sources.m_run( m_sources.m_context, coop::switch_command );

		begin_level( event.m_tick );
	}

	// the run from the level's start, or from where our timer starts.
	void RecordedPartner::begin_level( std::int32_t tick ) {
		// nothing was said in this level yet.
		m_session_started = true;
		m_end_said        = false;
		m_cued = m_wait_link = -1;
		m_stand_cued         = body_reason_t::none;
		m_run_origin         = tick;
		m_rewound            = false;
		m_lines.clear( );
		sync( { partner_sync::kind_t::level } );

		m_replay.set_exact( strict_timing( ) );
		m_replay.keep_in_step( in_step( ) );

		const bool waits = m_sources.m_run_start_waits &&
		                   m_sources.m_run_start_waits( m_sources.m_context );

		if( !m_replay.start( waits ? starts_later : tick ) ) {
			say( "The partner can't be played in this game, so there is no recorded partner" );
			stop( );
			return;
		}

		name_partner( );
	}

	// the run's time is ours: it starts where our timer starts.
	void RecordedPartner::on_timer_start( const cm_timer_start_event_t& event ) {
		if( !armed( ) )
			return;

		m_replay.timer_started( event.m_tick );
		m_run_origin = event.m_tick;
	}

	void RecordedPartner::on_mode( const mode_changed_event_t& event ) {
		if( event.m_mode != run_mode_t::practice )
			stop( );
	}

	void RecordedPartner::on_frame( const frame_event_t& event ) {
		if( m_session && event.m_state )
			frame( *event.m_state, event.m_frame_time );
	}

	// the chamber is done: how long the partner waited for the player,
	// when it did, if its run's end didn't say so already (the run's demo
	// goes on a little past the finish).
	void RecordedPartner::on_timer_stop( const cm_timer_stop_event_t& event ) {
		if( !armed( ) || !event.m_finished )
			return;

		if( !m_end_said && m_replay.waited( ) > 0 )
			say_end( "The run is done" );
	}

	// one of its run's outcomes happened in our game.
	void RecordedPartner::on_input( const entity_input_event_t& event ) {
		if( !armed( ) )
			return;

		if( !event.m_target_name || !event.m_class_name || !event.m_input_name )
			return;

		// before the input runs, so the partner can fall or be blown up by it.
		if( m_full.m_on && ends_level( event ) )
			let_go( event.m_target_name, event.m_tick );

		const char* parameter = event.m_parameter ? event.m_parameter : "";
		m_replay.heard( event.m_target_name, event.m_input_name, parameter, event.m_tick );
	}

	// where the partner's portals land, to compare with the run's; the
	// player's, for the links and ties on them.
	void RecordedPartner::on_portal( const portal_placed_event_t& event ) {
		if( armed( ) )
			m_replay.portal( event );
	}

	// the player is back from a death: the partner may have to do something for them again.
	void RecordedPartner::on_spawn( const player_spawn_event_t& event ) {
		if( armed( ) )
			m_replay.respawned( event.m_player );
	}

	// -- each frame --

	// the menu ends a session once a level of it started (a start from a
	// map passes the menu before its own load).
	void RecordedPartner::frame( const game_state_t& state, float frame_time ) {
		if( m_session_started && !state.m_map[ 0 ] && !state.m_loading ) {
			console_detail( "[p2sr] recorded_partner: the session ended at the menu\n" );
			const bool chambers = !m_full.m_on;
			stop( );
			m_left_to_menu = chambers;
			return;
		}

		// You play changed: this chamber starts again with the robots swapped.
		// compared here, so a change taken back before this frame starts nothing. a full run has its own robot.
		if( !m_full.m_on && m_robot != partner_robot( ) && replays_here( state ) ) {
			console_detail( "[p2sr] recorded_partner: You play changed, so %s starts again\n", state.m_map );
			m_sources.m_start( m_sources.m_context, state.m_map );
			return;
		}

		// its demo, as it comes.
		if( m_fetching )
			fetch( );

		if( m_replay.done( ) )
			take_loaded( );

		if( m_full.m_on && !follows_level( state ) )
			return;

		if( !armed( ) )
			return;

		if( m_sources.m_timer_ticks )
			m_replay.timer_ticks( state.m_tick, m_sources.m_timer_ticks( m_sources.m_context ) );

		// Partner timing, for the next level start.
		m_replay.set_exact( strict_timing( ) );
		m_replay.keep_in_step( in_step( ) );
		m_replay.set_watched( state.m_player );

		// once per server tick it follows its run; a placement the game refuses ends the partner.
		const follow_t did = m_replay.follow( state.m_tick, state.m_partner );

		if( did == follow_t::failed ) {
			say( "The game refused to place the partner on its run, so there is no recorded partner" );
			stop( );
			return;
		}

		check_view( state, m_replay.view( state.m_tick, frame_time ) );

		// our run's time, as the recording's counts from its start.
		const std::int32_t ours = state.m_tick - m_run_origin;

		if( m_rewound ) {
			m_rewound = false;
			m_lines.clear( );
			sync( { partner_sync::kind_t::rewind, ours } );
		}

		// what does it wait for?
		if( m_replay.stand( ) != body_reason_t::none || m_replay.blocked_link( ) >= 0 )
			m_lines.waits( state.m_tick );

		cue_recovery( );
		cue_wait( ours );
		cue_stand( ours );

		if( did == follow_t::ended ) {
			m_full.m_ended = true;
			say_end( "The recorded partner's run has ended" );
			report_view( );
		}
	}

	// this map is one the partner in play, if there is one, plays.
	bool RecordedPartner::replays_here( const game_state_t& state ) const noexcept {
		if( state.m_loading || !partner_map( state.m_map ) )
			return false;

		return !armed( ) || std::strcmp( state.m_map, m_map ) == 0;
	}

	bool RecordedPartner::in_step( ) const {
		return m_sources.m_in_step && m_sources.m_in_step( m_sources.m_context );
	}

	// both play the WR, but a new one can come while a chamber is played. a takeover starts only once its run's demos
	// are here, so the answer is there at once.
	bool RecordedPartner::takeover_run_differs( ) const {
		if( !in_step( ) )
			return false;

		char               path[ 512 ];
		std::int32_t       ticks{ };
		const demo_state_t state = m_sources.m_demo( m_sources.m_context, m_map, m_robot, path, sizeof( path ),
		                                             &ticks );

		return state == demo_state_t::ready && m_files.m_path != path;
	}

	void RecordedPartner::say_end( const char* first ) {
		const std::int32_t waited = m_replay.waited( );

		if( m_end_said || waited <= 0 ) {
			say( first );
			return;
		}

		// with how long it waited, once.
		m_end_said = true;

		char time[ 32 ];
		char text[ 160 ];

		display::format_time( waited, time, sizeof( time ) );
		std::snprintf( text, sizeof( text ), "%s. The recorded partner waited %s for you", first, time );
		say( text );
	}

	// -- test mode --

	bool RecordedPartner::test_hold( std::int32_t into, std::int32_t ticks ) {
		const bool playing = armed( ) && m_replay.ready( );

		if( !playing || into < 0 || ticks <= 0 ) {
			console_print(
			    "[p2sr] recorded_partner: can't wait %d ticks at %d into its run: no partner's demo in play\n", ticks,
			    into );
			return false;
		}

		const std::int32_t tick = m_replay.demo( ).m_run_start + into;
		m_replay.hold( tick, ticks );
		console_print( "[p2sr] recorded_partner: waits %d ticks at run tick %d (%d into the run), for a test\n", ticks,
		               tick, into );

		return true;
	}

	bool RecordedPartner::test_back( std::int32_t into ) {
		const std::int32_t tick = m_replay.demo( ).m_run_start + into;

		if( !armed( ) || into < 0 || !m_replay.go_back( tick ) ) {
			console_print( "[p2sr] recorded_partner: can't go back to %d into its run: it may not (set_recovers), or it "
			               "hasn't played that yet\n",
			               into );
			return false;
		}

		console_print( "[p2sr] recorded_partner: goes back to run tick %d (%d into the run), for a test\n", tick, into );

		return true;
	}

	// test mode, once a server tick while the run plays: the partner's view on the server (its newest command's) and
	// as the server sent it, against the run's at the partner's tick; the client's own view of it against the run's
	// where the client draws it.
	void RecordedPartner::check_view( const game_state_t& state, double drawn ) {
		if( !m_sources.m_client_view || drawn < 0.0 || state.m_tick == m_view_checked )
			return;

		m_view_checked = state.m_tick;

		const replay_demo_t& demo      = m_replay.demo( );
		const std::int32_t   player    = slot( );
		const double         player_at = static_cast< double >( m_replay.player_tick( state.m_tick ) );
		vector_t             angles{ };

		if( state.m_partner.m_known )
			recorded_partner::check_view( m_views[ 0 ], demo, state.m_partner.m_angles, player_at );

		if( m_sources.m_client_view( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 1 ], demo, angles, drawn );

		if( m_sources.m_sent_eye_angles && m_sources.m_sent_eye_angles( m_sources.m_context, player, angles ) )
			recorded_partner::check_view( m_views[ 2 ], demo, angles, player_at );
	}

	// the checks' lines, once.
	void RecordedPartner::report_view( ) {
		if( m_view_checked < 0 )
			return;

		print_view_check( "recorded_partner", "its view on the server", m_views[ 0 ] );
		print_view_check( "recorded_partner", "the client's view of it", m_views[ 1 ] );
		print_view_check( "recorded_partner", "the eye angles the server sent for it", m_views[ 2 ] );
		m_view_checked = -1;

		for( view_check_t& check : m_views )
			check = view_check_t{ };
	}
}
