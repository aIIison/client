#include "fullgame_screen.h"

#include "challenge_mode/cm_finish.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "match_lobby.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"

#include <cstdio>

// playing from the Full game screen: Play, Practice and Continue, and what it says of a run that doesn't count.
namespace p2sr::fullgame {
	// -- the buttons --

	bool FullgameScreen::play( ) {
		get< run_mode::RunMode >( ).play_in_run_mode( );

		return launch( false );
	}

	bool FullgameScreen::practice( ) {
		return launch( true );
	}

	bool FullgameScreen::launch( bool practice ) {
		const category_t&     category = current( );
		const start_choice_t& choice   = start( );
		const start_plan_t    plan     = start_plan( category, choice );

		// the save may have come or gone since the screen opened, or it never did (the tests' console
		// command).
		if( plan.m_save ) {
			m_found = find_run_saves( m_run_saves.c_str( ) );
			refresh( );

			if( !m_found[ static_cast< std::size_t >( &choice - start_choices ) ] ) {
				notice( m_view.m_start_note );
				return false;
			}
		}

		if( practice )
			get< run_mode::RunMode >( ).practise_until_menu( );

		bool        started{ };
		const char* failure{ };

		if( plan.m_save ) {
			started = play_run_save( plan.m_save );
			failure = "The save couldn't load";
		}
		else if( plan.m_session == session_t::coop ) {
			// a coop map never starts alone: the lobby plays it as a campaign run or says why it can't.
			started = play_coop_fullgame( plan.m_map, category.m_name );
			failure = cm::lobby_unavailable_text;
		}
		else if( plan.m_session == session_t::splitscreen ) {
			started = play_solo_coop( plan.m_map );
			failure = "The splitscreen game couldn't start";
		}
		else {
			started = play_fullgame( plan.m_map );
			failure = "The run couldn't start";
		}

		if( started )
			return true;

		// a mode that was switched for it goes back.
		get< run_mode::RunMode >( ).end_visit( );
		notice( failure );

		return false;
	}

	bool FullgameScreen::resume( ) {
		// is there one?
		if( !m_save.m_found ) {
			notice( "No save to continue yet" );
			return false;
		}

		// then load it. a run that is going goes on with it.
		preflight::start_t start{ };
		start.m_run         = component_callback< &FullgameScreen::load_save >;
		start.m_context     = &client( );
		start.m_target      = m_save.m_name;
		start.m_run_goes_on = get< Timer >( ).state( ) == timer::timer_state_t::running;

		if( get< preflight::PreflightScreen >( ).start( start ) )
			return true;

		notice( "The save couldn't load" );
		return false;
	}

	// -- the starts, behind the pre-run check --

	// a category starts at its first map, out of challenge mode, so the fullgame timer starts with it.
	bool FullgameScreen::play_fullgame( const char* map ) {
		auto& check = get< preflight::PreflightScreen >( );
		return check.start_checked( component_callback< &FullgameScreen::start_run >, map );
	}

	bool FullgameScreen::start_run( const char* map, const char* ) {
		return get< Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) );
	}

	// the full game or its first chapter from one of the client's run saves.
	bool FullgameScreen::play_run_save( const char* save ) {
		auto& check = get< preflight::PreflightScreen >( );
		return check.start_checked( component_callback< &FullgameScreen::start_run_save >, save );
	}

	bool FullgameScreen::start_run_save( const char* save, const char* ) {
		return get< Timer >( ).end_run_after( load_save( save, nullptr ) );
	}

	bool FullgameScreen::load_save( const char* save, const char* ) {
		char command[ 96 ];

		return load_line( save, command, sizeof( command ) ) && client( ).run_command( command );
	}

	// at once when this game hosts its partner already, else through the coop lobby, which shows the category's name.
	bool FullgameScreen::play_coop_fullgame( const char* map, const char* category ) {
		auto& check = get< preflight::PreflightScreen >( );
		return check.start_checked( component_callback< &FullgameScreen::start_coop_run >, map, category );
	}

	bool FullgameScreen::start_coop_run( const char* map, const char* category ) {
		// without a partner, the coop lobby hosts the campaign on this map. its Start ends a run that is going.
		if( !get< map_start::MapStart >( ).partner_ready( ) )
			return get< coop_lobby::CoopLobbyScreen >( ).open( map, category );

		// an online session becomes a campaign first: a challenge mode one would load the map in that mode.
		if( MatchLobby& match = get< MatchLobby >( ); match.state( ).m_role == lobby_role_t::host )
			match.host( map, lobby_mode_t::campaign );

		return get< Timer >( ).end_run_after( get< map_start::MapStart >( ).start_map( map, false ) );
	}

	// Solo Co-op: a splitscreen game of its own on the category's map.
	bool FullgameScreen::play_solo_coop( const char* map ) {
		auto& check = get< preflight::PreflightScreen >( );
		return check.start_checked( component_callback< &FullgameScreen::start_solo_coop_run >, map );
	}

	bool FullgameScreen::start_solo_coop_run( const char* map, const char* ) {
		return get< Timer >( ).end_run_after( get< map_start::MapStart >( ).start_solo_coop( map ) );
	}

	// -- the end --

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
