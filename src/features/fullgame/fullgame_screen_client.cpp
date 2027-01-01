#include "fullgame_screen.h"

#include "boards/playback.h"
#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_finish.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "demos/engine_demo_player.h"
#include "fullgame.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "os.h"
#include "partner_screen/partner_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"
#include "user_data.h"
#include "version.h"

#include <cstdio>
#include <string>

// what the Full game screen asks of the client: a run's starts, its demos, and its console command.
namespace p2sr::fullgame {
	namespace {
		// p2sr_fullgame_new: the screen's Play (tests/game/fullgame_menu.cfg).
		void new_command( const sdk::CCommand& ) {
			const bool started = g_client.get< FullgameScreen >( ).play( );

			console_print( started ? "[p2sr] fullgame screen: playing\n"
			                       : "[p2sr] fullgame screen: the run couldn't start\n" );
		}
	}

	void FullgameScreen::install( ) {
		// the game's own saves, which Continue loads the newest of; only read.
		m_game_saves = folder_of( os::executable_path( ) ) + "/portal2/SAVE";

		// the run saves bundled with the client; the screen keeps its own copy.
		const std::string run_saves = Client::run_saves_folder( );

		// what the screen works with.
		sources_t sources{ };
		sources.m_store     = &store( );
		sources.m_config    = &config( );
		sources.m_timer     = &get< Timer >( );
		sources.m_saves     = m_game_saves.c_str( );
		sources.m_run_saves = run_saves.c_str( );
		sources.m_actions   = client_actions( );
		sources.m_pictures  = &get< menu::MenuScreen >( ).pictures( );

		// the Board tab: speedrun.com's boards, cached in the user data folder.
		sources.m_user_data  = client( ).user_data( ).c_str( );
		sources.m_user_agent = user_agent( );
		sources.m_game_root  = &Client::game_root;

		if( install( sources ) )
			listen< &FullgameScreen::on_finish >( );
	}

	void FullgameScreen::first_frame( ) {
		game( ).add_command( "p2sr_fullgame_new", "Play the selected category through the Full game screen.", &new_command );
	}

	fullgame_actions_t FullgameScreen::client_actions( ) const {
		fullgame_actions_t actions{ };
		actions.m_context = &client( );

		// start a run.
		actions.m_run_mode    = component_callback< &run_mode::RunMode::play_in_run_mode >;
		actions.m_not_started = component_callback< &run_mode::RunMode::end_visit >;
		actions.m_start       = component_callback< &FullgameScreen::play_fullgame >;
		actions.m_load        = component_callback< &FullgameScreen::play_run_save >;
		actions.m_coop_lobby  = component_callback< &FullgameScreen::play_coop_fullgame >;
		actions.m_splitscreen = component_callback< &FullgameScreen::play_solo_coop >;
		actions.m_continue    = component_callback< &FullgameScreen::continue_fullgame >;

		// watch a run from the board: its demos one after another, or its video.
		actions.m_play_demo = component_callback< &boards::PlaybackControls::play >;
		actions.m_demo_ends = engine_callback< &EngineBridge::demo_ends >;
		actions.m_demo_tick = component_callback< &demos::EngineStartFix::playback_tick >;

		// without the partner there is nobody to practise with.
		if( get< recorded_partner::RecordedPartner >( ).installed( ) )
			actions.m_practise_partner = component_callback< &partner_screen::PartnerScreen::open >;

		return actions;
	}

	// a category starts at its first map, out of challenge mode, so the fullgame timer starts with it.
	bool FullgameScreen::play_fullgame( const char* map, bool practice ) {
		if( practice )
			get< run_mode::RunMode >( ).practise_until_menu( );

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &FullgameScreen::start_run >, map );
	}

	bool FullgameScreen::start_run( const char* map, const char* ) {
		return get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) );
	}

	// the full game or its first chapter from one of the client's run saves.
	bool FullgameScreen::play_run_save( const char* save, bool practice ) {
		if( practice )
			get< run_mode::RunMode >( ).practise_until_menu( );

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &FullgameScreen::start_run_save >, save );
	}

	bool FullgameScreen::start_run_save( const char* save, const char* ) {
		return get< fullgame::Timer >( ).end_run_after( load_save( save, nullptr ) );
	}

	bool FullgameScreen::load_save( const char* save, const char* ) {
		char command[ 96 ];

		return load_line( save, command, sizeof( command ) ) && client( ).run_command( command );
	}

	// the game's newest save, which goes on with a run that is going.
	bool FullgameScreen::continue_fullgame( const char* save ) {
		preflight::start_t start{ };

		start.m_run         = component_callback< &FullgameScreen::load_save >;
		start.m_context     = &client( );
		start.m_target      = save;
		start.m_run_goes_on = get< Timer >( ).state( ) == timer::timer_state_t::running;

		return get< preflight::PreflightScreen >( ).start( start );
	}

	bool FullgameScreen::play_coop_fullgame( const char* map, const char* category, bool practice ) {
		if( practice )
			get< run_mode::RunMode >( ).practise_until_menu( );

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &FullgameScreen::start_coop_run >, map, category );
	}

	bool FullgameScreen::start_coop_run( const char* map, const char* category ) {
		// without a partner, the coop lobby hosts the campaign on this map. its Start ends a run that is going.
		if( !get< map_start::MapStart >( ).partner_ready( ) )
			return get< coop_lobby::CoopLobbyScreen >( ).open( map, category );

		// an online session becomes a campaign first: a challenge mode one would load the map in that mode.
		if( MatchLobby& match = get< MatchLobby >( ); match.state( ).m_role == lobby_role_t::host )
			match.host( map, lobby_mode_t::campaign );

		return get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) );
	}

	// Solo Co-op: a splitscreen game of its own on the category's map.
	bool FullgameScreen::play_solo_coop( const char* map, bool practice ) {
		if( !cm::coop_map( map ) )
			return false;

		if( practice )
			get< run_mode::RunMode >( ).practise_until_menu( );

		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &FullgameScreen::start_solo_coop_run >, map );
	}

	bool FullgameScreen::start_solo_coop_run( const char* map, const char* ) {
		return get< fullgame::Timer >( ).end_run_after( get< map_start::MapStart >( ).start_solo_coop( map ) );
	}

	// a full game run has no panel, so one that doesn't count says so here.
	void FullgameScreen::on_finish( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode )
			return;

		const Timer& timer = get< Timer >( );
		const char*  why   = cm::not_counted_reason( timer.practice( ), timer.not_legal( ) );
		if( !why && timer.skipped_map( ) )
			why = "it skipped a map. Start again on the first one";
		if( !why && timer.reconnected( ) )
			why = "the connection was lost in it";

		if( !why )
			return;

		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "This run doesn't count: %s", why );

		ui( ).toast( text, toast_t::warning );
		console_detail( "[p2sr] %s\n", text );
	}
}
