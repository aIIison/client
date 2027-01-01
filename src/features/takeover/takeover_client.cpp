#include "takeover.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "command_arguments.h"
#include "console.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "demos/demos.h"
#include "display_format.h"
#include "fps/multicore.h"
#include "practice/practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/replay_report.h"
#include "report.h"
#include "run/ghost.h"
#include "run/instant_restart.h"
#include "run/restart.h"
#include "run/timer.h"
#include "savestates/savestates.h"
#include "settings/open_settings.h"
#include "takeover_hud.h"
#include "text.h"
#include "ui.h"

// what the takeover asks of the client: the run it plays, which is the WR, the player it plays it with, its lead-in's
// savestate, and its key's command.
namespace p2sr::takeover {
	namespace {
		using ghost::demo_state_t;
		using recorded_partner::Replay;
		using recorded_partner::run_files_t;

		// a run that plays goes to the place of the robot it plays.
		void put_replay( std::array< const Replay*, 2 >& robots, const Replay& replay ) {
			const std::int32_t slot = replay.slot( );

			if( replay.started( ) && ( slot == 0 || slot == 1 ) )
				robots[ static_cast< std::size_t >( slot ) ] = &replay;
		}

		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		// -- the run --

		// in Solo Co-op a recorded partner plays the other robot; without one the takeover plays both, and the player's
		// own is the one they control.
		robots_t robots_here( void* context ) {
			const Client& client = client_of( context );
			robots_t      robots{ };

			if( !cm::coop_map( client.game_state( ).m_map ) )
				return robots;

			const std::int32_t partner = client.get< recorded_partner::RecordedPartner >( ).slot( );
			robots.m_both              = partner < 0;
			robots.m_slot              = robots.m_both ? client.game( ).controlled_slot( ) : 1 - partner;

			return robots;
		}

		// the WR's demo. the ghost has a download of its own, which a map that isn't loaded leaves alone.
		demo_state_t record_demo( boards::Boards& boards, const char* map, run_files_t& files ) {
			char               file[ max_store_path ]{ };
			const demo_state_t state = ghost::demo_state( boards.partner_demo(
			    map, timer::comparison_t::world_record, robot_t::none, file, sizeof( file ), &files.m_ticks ) );

			files.m_path = file;

			return state;
		}

		// both robots' demos of the WR, the player's own first.
		demo_state_t both_demos( boards::Boards& boards, const char* map, std::int32_t slot, run_files_t& files ) {
			// both are asked for at once, so they download side by side.
			constexpr auto record = timer::comparison_t::world_record;
			char           paths[ 2 ][ max_store_path ]{ };

			const demo_state_t blue = ghost::demo_state(
			    boards.partner_demo( map, record, robot_t::blue, paths[ 0 ], sizeof( paths[ 0 ] ), &files.m_ticks ) );
			const demo_state_t orange = ghost::demo_state(
			    boards.partner_demo( map, record, robot_t::orange, paths[ 1 ], sizeof( paths[ 1 ] ), nullptr ) );

			files.m_path  = paths[ slot ];
			files.m_other = paths[ 1 - slot ];

			return blue == demo_state_t::ready ? orange : blue;
		}

		demo_state_t run_demo( void* context, const char* map, const robots_t& robots, run_files_t& files ) {
			const Client&   client = client_of( context );
			boards::Boards& boards = client.get< boards::Boards >( );

			if( !cm::coop_map( map ) )
				return record_demo( boards, map, files );

			// the boards fetch one run's two demos at a time, and a partner still waits for its own.
			if( client.get< recorded_partner::RecordedPartner >( ).fetching( ) )
				return demo_state_t::downloading;

			return both_demos( boards, map, robots.m_slot, files );
		}

		std::uint32_t run_revision( void* context ) {
			const Client&         client = client_of( context );
			const boards::Boards& boards = client.get< boards::Boards >( );

			return client.get< timer::Timer >( ).revision( ) + boards.revision( ) + boards.runs_revision( ) +
			       client.get< recorded_partner::RecordedPartner >( ).runs_read( );
		}

		// with a recorded partner that is the partner's to say.
		void start_run_at( void* context, std::int32_t tick ) {
			const Client& client = client_of( context );

			if( client.get< recorded_partner::RecordedPartner >( ).slot( ) < 0 )
				client.game( ).set_run_start( tick );
		}

		// -- the level and the game --

		// the level loads: the run plays from its very start, not from a kept one. started from the pause menu, the game
		// has to run first.
		bool load_chamber( void* context ) {
			const Client& client = client_of( context );

			return !client.get< instant_restart::InstantRestart >( ).busy( ) &&
			       client.get< restart::Restart >( ).request_checked( restart::restart_t::resume_and_reload );
		}

		void rush( void* context, bool rushes ) {
			client_of( context ).game( ).rush( ).set( rush_t::takeover, rushes );
		}

		bool cheats_on( void* context ) {
			return client_of( context ).get< practice::Practice >( ).cheats_on( nullptr, nullptr );
		}

		// the cover is part of the HUD, which the player may have switched off.
		bool can_cover( void* context ) {
			const Client& client = client_of( context );

			return client.get< TakeoverHud >( ).works( ) && client.get< hud::Hud >( ).on( );
		}

		// -- its lead-in, kept for the retries --

		bool can_keep_lead_in( void* context ) {
			const Client& client = client_of( context );

			// a demo that isn't ours goes on: every retry would cut its file.
			const bool other_demo = client.game( ).recording( ) && !client.get< demos::Demos >( ).recording( );

			return !other_demo && !client.get< practice::Savestates >( ).instant_problem( );
		}

		void drop_lead_in( void* ) {
			savestates::drop( savestates::lead_in_slot );
		}

		// -- p2sr_takeover --

		// lists what happens in the run, and takes over at the one of that number: 0 when the key is pressed.
		void pick_by_number( Takeover& takeover, const char* number ) {
			std::int32_t picked{ -1 };
			std::int32_t index{ };
			parse_whole( number, picked );

			if( picked == 0 )
				takeover.set_point( 0 );

			for( const run_point_t& point : takeover.timeline( ).m_points ) {
				char time[ 16 ];
				display::format_time( point.m_ticks, time, sizeof( time ) );
				console_print( "[p2sr] takeover: %d %s %s\n", ++index, time, point.m_name );

				if( index == picked )
					takeover.set_point( point.m_ticks );
			}
		}

		// what the Take over bind runs. game tests also print the points, and pick one by its number.
		void takeover_command( const sdk::CCommand& command ) {
			Takeover& takeover = g_client.get< Takeover >( );

			if( command.ArgC( ) < 2 )
				takeover.press( );
			else
				pick_by_number( takeover, command.Arg( 1 ) );
		}
	}

	void Takeover::install( ) {
		if( !install( client_sources( ) ) )
			fail( "its settings, its listeners or the player's controls were refused" );
	}

	takeover_sources_t Takeover::client_sources( ) {
		takeover_sources_t sources{ };

		// the player it plays, as the recorded partner is played.
		sources.m_replay          = recorded_partner::replay_sources( get< recorded_partner::RecordedPartner >( ).client_sources( ) );
		sources.m_player          = engine_callback< &EngineBridge::server_player >;
		sources.m_timer_ticks     = engine_callback< &EngineBridge::cm_timer_ticks >;
		sources.m_run_start_waits = engine_callback< &EngineBridge::run_start_waits >;
		sources.m_set_run_start   = &start_run_at;

		// its hurry, and what lets it.
		sources.m_rush      = &rush;
		sources.m_cheats_on = &cheats_on;
		sources.m_can_cover = &can_cover;

		// its lead-in, kept for the retries.
		sources.m_can_keep = &can_keep_lead_in;
		sources.m_keep     = component_callback< &Takeover::ask_to_keep >;
		sources.m_load     = component_callback< &Takeover::ask_to_load >;
		sources.m_drop     = &drop_lead_in;

		// what it follows, and the run.
		sources.m_events       = &events( );
		sources.m_config       = &config( );
		sources.m_state        = &client( ).game_state( );
		sources.m_robots       = &robots_here;
		sources.m_run_demo     = &run_demo;
		sources.m_run_revision = &run_revision;
		sources.m_user_data    = client( ).user_data( ).c_str( );
		sources.m_game_root    = &Client::game_root;

		// what it asks of the client.
		sources.m_restart = &load_chamber;
		sources.m_fade_in = member_callback< &Client::ui, &Ui::fade_in_picture >;
		sources.m_show    = component_callback< &TakeoverHud::show >;
		sources.m_changed = component_callback< &Takeover::show_state >;
		sources.m_toast   = &show_toast< toast_t::info >;

		return sources;
	}

	void Takeover::first_frame( ) {
		game( ).add_word_command( "p2sr_takeover",
		                          "Practice: start a takeover, take the controls, or play up to the point again; with "
		                          "a word, list the run's points or pick one",
		                          "points|<n>", &takeover_command );
	}

	std::string Takeover::status( ) const {
		return std::string{ "takeover: " } + ( running( ) ? "on" : "off" ) + ", " +
		       ( m_run->problem( ) ? m_run->problem( ) : "its run is read" );
	}

	void Takeover::report( Report& report ) const {
		report_phase( report );

		// the runs that play now, the partner's or this one's.
		const auto& partner = get< recorded_partner::RecordedPartner >( );

		std::array< const Replay*, 2 > robots{ };
		put_replay( robots, partner.replay( ) );
		put_replay( robots, m_replay );
		put_replay( robots, m_other );

		recorded_partner::report_replays( report, robots[ 0 ], robots[ 1 ] );
	}

	void Takeover::report_phase( Report& report ) const {
		static constexpr const char* phases[]{ "ready", "reading", "restarting", "hurrying", "playing", "yours", "loading" };

		const char* word = state_word( );

		if( on( ) && !m_run->problem( ) )
			word = phases[ static_cast< std::size_t >( m_phase ) ];
		else if( on( ) )
			word = "no_run";

		report.state( "takeover", word );

		if( !running( ) )
			return;

		// the robots it plays, the run's ticks the player takes over at and sees it from, and the run's time.
		const bool blue = m_run->robots( ).m_slot == 0;
		report.value( "blue", blue || m_run->robots( ).m_both );
		report.value( "orange", !blue || m_run->robots( ).m_both );
		report.value( "target", m_target );
		report.value( "lead_in", m_lead_in );
		report.value( "run_ticks", m_run->timeline( ).m_ticks );
		report.value( "retry_kept", m_savestate == savestate_t::kept );
		report.value( "rushed", m_fast );
	}

	// the splits, the ghost and the route line are the WR's while it is on, and its row lists the run's points.
	void Takeover::show_state( ) {
		get< timer::Timer >( ).compare_with_record( started( ) );
		get< settings::OpenSettings >( ).screen( ).show_changes( );
	}

	// -- the lead-in's savestate --

	bool Takeover::ask_to_keep( ) {
		return request_lead_in( false );
	}

	bool Takeover::ask_to_load( ) {
		return request_lead_in( true );
	}

	// at the start of a later frame, as the player's own savestates.
	bool Takeover::request_lead_in( bool load ) {
		const auto done      = component_callback< &Takeover::lead_in_done >;
		const auto operation = load ? savestate_op_t::load : savestate_op_t::save;

		if( !game( ).request_savestate( operation, savestates::lead_in_slot, done, &client( ) ) )
			return false;

		// a demo still being written would come back with every retry, over the file of its finish: a taken over
		// attempt has none.
		if( !load )
			get< demos::Demos >( ).stop_recording( );

		// the other robot lets go of what it holds: the player is back on their own.
		if( load )
			get< coop::RobotSwitch >( ).level_restarts( );

		// the multicore fix leaves the render mode alone until it is done.
		get< Multicore >( ).hold( true );
		return true;
	}

	void Takeover::lead_in_done( const savestate_done_t& result ) {
		const bool load = result.m_op == savestate_op_t::load;

		get< practice::Savestates >( ).savestate_ran( load && result.m_worked );

		if( result.m_worked )
			console_detail( "[p2sr] takeover: the lead-in %s in %.0f ms (%u MB)\n", load ? "loaded" : "was kept",
			                result.m_ms, static_cast< unsigned >( result.m_bytes >> 20 ) );

		// the takeover hears of the level's end itself.
		if( result.m_level_gone )
			return;

		// the load let go of every held button, the partner view's too, and took the partner back.
		get< coop::RemoteView >( ).savestate_done( load, result.m_worked );
		get< recorded_partner::RecordedPartner >( )
		    .savestate_done( load, recorded_partner::lead_in_slot, result.m_worked );

		// the timer, the split triggers and the place on the route line go with it.
		practice::Practice& practice = get< practice::Practice >( );

		if( load && result.m_worked )
			practice.bring_back( m_lead_in_attempt );
		else if( result.m_worked )
			practice.keep_with_savestate( m_lead_in_attempt );

		// and the run follows.
		if( load )
			loaded( result.m_worked, result.m_error );
		else
			kept( result.m_worked, result.m_error );
	}
}
