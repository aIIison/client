#include "coop_lobby_screen.h"

#include "text.h"
#include "workshop/map_files.h"

// the coop lobby on a workshop map.
namespace p2sr::coop_lobby {
	void CoopLobbyScreen::bind_workshop( model_binder_t& bind ) {
		workshop_view_t& view = m_workshop.bound( );

		bind.value( "workshop", m_view.m_workshop );
		bind.value( "map_name", view.m_name );
		bind.value( "map_author", view.m_author );
		bind.value( "map_picture", view.m_picture );
		bind.value( "map_size", view.m_size );
		bind.value( "map_note", view.m_note );
		bind.value( "map_problem", view.m_problem );
		bind.value( "map_here", view.m_here );
		bind.value( "map_getting", view.m_getting );
		bind.value( "map_can_get", view.m_can_get );
		bind.value( "map_percent", view.m_percent );

		bind.event< &CoopLobbyScreen::play_solo >( "solo" );
		bind.event< &CoopLobbyScreen::get_map >( "get_map" );
		bind.event< &CoopLobbyScreen::cancel_get >( "cancel_get" );
	}

	// without a session the map is only picked: the player chooses between a lobby and split screen.
	bool CoopLobbyScreen::pick_workshop( const char* map, const lobby_state_t& lobby ) {
		if( lobby.m_role == lobby_role_t::guest )
			return true;

		if( !m_workshop.pick( map ) )
			return false;

		m_campaign = false;

		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  hosting = lobby.m_role == lobby_role_t::host;

		return !hosting || ( actions.m_host && actions.m_host( actions.m_context, map, lobby_mode_t::workshop ) );
	}

	void CoopLobbyScreen::refresh_workshop( const lobby_state_t& lobby ) {
		m_workshop.follow( lobby );
		build_view( lobby, m_campaign, m_view, !m_campaign && m_workshop.map( )[ 0 ], m_goes_on );

		if( !m_view.m_workshop )
			return;

		copy_text( m_view.m_map, m_workshop.view( ).m_name );

		// a guest is ready once the map is here; its host had it before the lobby.
		if( lobby.m_role == lobby_role_t::guest ) {
			m_view.m_you_ready     = m_workshop.view( ).m_here;
			m_view.m_partner_ready = m_view.m_has_partner;
		}

		m_workshop.write_status( lobby, m_view.m_status, sizeof( m_view.m_status ) );
	}

	const char* CoopLobbyScreen::what( ) const noexcept {
		if( m_view.m_workshop )
			return "map";

		return m_view.m_campaign ? "run" : "chamber";
	}

	bool CoopLobbyScreen::play_solo( ) {
		if( !m_view.m_workshop || m_view.m_in_session )
			return false;

		const bool started = m_workshop.play_solo( );
		if( !started )
			notice( "The map couldn't start" );

		return started;
	}

	bool CoopLobbyScreen::get_map( ) {
		const bool guest = m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest );
		if( !guest || !m_view.m_workshop || !m_workshop.view( ).m_can_get )
			return false;

		m_workshop.get( );
		refresh( );

		return true;
	}

	void CoopLobbyScreen::cancel_get( ) {
		m_workshop.cancel( );
		refresh( );
	}
}
