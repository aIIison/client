#include "cm_screen.h"

#include "boards/boards.h"
#include "boards/chamber_watch.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_finish_screen.h"
#include "coop/coop_lobby_screen.h"
#include "demos/demos.h"
#include "menus/menu_screen.h"
#include "practice/practice_screen.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"

// what the challenge mode browser starts: a chamber, the Practice screen or the
// coop lobby on it, and its PB demo.
namespace p2sr::cm {
	// -- Play --

	bool CmScreen::play( ) {
		if( m_selected >= 0 )
			get< run_mode::RunMode >( ).play_in_run_mode( );

		return start_selected( );
	}

	bool CmScreen::play_map( const char* map ) {
		const std::int32_t index = map_index( map );
		if( index < 0 || !installed( ) )
			return false;

		m_chapter     = chapter_of( map );
		m_search[ 0 ] = '\0';
		m_selected    = index;
		refresh( );

		return start_selected( );
	}

	bool CmScreen::start_selected( ) {
		if( m_selected < 0 )
			return false;

		// without a partner, the coop lobby starts a coop chamber once one is in and ready.
		const cm_map_t& map     = cm_maps[ m_selected ];
		const bool      lobby   = partner_missing( map );
		const bool      started = lobby ? host_in_lobby( map.m_file ) : play_chamber( map.m_file );

		if( !started ) {
			notice( lobby ? lobby_unavailable_text : "The chamber couldn't start" );
			return false;
		}

		remember( map.m_file );
		return true;
	}

	bool CmScreen::play_chamber( const char* map ) {
		get< CmFinishScreen >( ).set_chamber_list( chamber_list_t::browser );

		return get< map_start::MapStart >( ).play_chamber( map );
	}

	// a coop chamber never starts in single player.
	bool CmScreen::partner_missing( const cm_map_t& map ) const {
		return map.m_mode == cm_mode_t::coop && !get< map_start::MapStart >( ).partner_ready( );
	}

	bool CmScreen::host_in_lobby( const char* map ) {
		// is the lobby switched on?
		if( !get< coop_lobby::CoopLobbyScreen >( ).on( ) )
			return false;

		get< CmFinishScreen >( ).set_chamber_list( chamber_list_t::browser );

		// it goes through the pre-run check first.
		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &CmScreen::open_lobby_at >,
		                                                           map );
	}

	bool CmScreen::open_lobby_at( const char* map, const char* ) {
		return get< coop_lobby::CoopLobbyScreen >( ).open( map );
	}

	// Continue offers the chamber next; the menu also remembers it when it loads.
	void CmScreen::remember( const char* map ) {
		config( ).set_text( config( ).find( menu::MenuScreen::last_chamber_setting ), map );
		config( ).set_text( m_browsed, map );
	}

	// -- Practice --

	bool CmScreen::practice( ) {
		if( m_selected < 0 )
			return false;

		if( !open_practice( cm_maps[ m_selected ].m_file ) ) {
			notice( "The Practice screen couldn't open" );
			return false;
		}

		return true;
	}

	// practice is set up on the Practice screen, which opens over the browser: Back shows it again.
	bool CmScreen::open_practice( const char* map ) {
		practice::PracticeScreen& practice = get< practice::PracticeScreen >( );

		// let in the answers the browser held back: the recorded partner may wait for one.
		get< boards::Boards >( ).hold( false );

		if( !practice.open_at( map ) )
			return false;

		// the browser's chambers are played in challenge mode.
		practice.set_challenge( true );
		return true;
	}

	// -- Watch PB --

	bool CmScreen::watch( ) {
		if( m_selected < 0 )
			return false;

		if( !watch_pb( cm_maps[ m_selected ].m_file ) ) {
			notice( "No PB demo to watch for this chamber" );
			return false;
		}

		return true;
	}

	// plays the faster PB: the one on the boards or the local one.
	bool CmScreen::watch_pb( const char* map ) {
		boards::Boards& boards = get< boards::Boards >( );

		// one download at a time.
		if( boards.downloading( ) ) {
			notice( "Another demo is still downloading" );
			return true;
		}

		// is there a local PB?
		demo_t             local{ };
		const bool         has_local   = get< demos::Demos >( ).local_pb( map, local );
		const std::int32_t local_ticks = has_local ? local.m_ticks : no_time;

		// play the boards' PB: they only answer when theirs is faster.
		if( boards.on( ) && boards.watch_own( map, local_ticks ) ) {
			notice( "Getting your PB's demo from the boards" );
			return true;
		}

		// play the local one.
		return has_local && get< boards::ChamberWatch >( ).play_local_pb( map );
	}
}
