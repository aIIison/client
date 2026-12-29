#include "lobby_gate.h"

#include "callback.h"
#include "game_state.h"
#include "text.h"

namespace p2sr::coop_lobby {
	namespace {
		// the main menu opens at the menu's first frame, and the lobby over it.
		constexpr std::int32_t menu_frames{ 2 };

		constexpr const char* not_left{ "The map couldn't be left, so the coop lobby didn't open. Leave it in the pause "
		                                "menu, then try again" };
	}

	LobbyGate::LobbyGate( ) : SelfAdding{ "lobby_gate", stage_t::menus } {
	}

	LobbyGate::~LobbyGate( ) {
		remove( );
	}

	bool LobbyGate::install( const sources_t& sources ) {
		remove( );

		if( !sources.m_events || !sources.m_holds || !sources.m_leave )
			return false;

		if( !sources.m_host || !sources.m_join || !sources.m_show || !sources.m_notice )
			return false;

		if( !sources.m_events->add_listener< frame_event_t >( member_callback< &LobbyGate::on_frame >, this ) )
			return false;

		m_sources = sources;
		return true;
	}

	void LobbyGate::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		drop( );
		m_sources = { };
	}

	void LobbyGate::drop( ) noexcept {
		m_phase       = phase_t::idle;
		m_waited      = 0.0f;
		m_menu_frames = 0;
	}

	// -- what is asked for --

	bool LobbyGate::at_once( ) const {
		return !waits( ) && !m_sources.m_holds( m_sources.m_context );
	}

	bool LobbyGate::host( const char* map, lobby_mode_t mode ) {
		// without the gate nobody can tell, so nothing opens.
		if( !m_sources.m_host || !map )
			return false;

		if( at_once( ) )
			return m_sources.m_host( m_sources.m_context, map, mode );

		request_t request{ };
		request.m_mode = mode;
		copy_text( request.m_map, map );

		return ask( request );
	}

	bool LobbyGate::join( std::uint64_t lobby ) {
		if( !m_sources.m_join || !lobby )
			return false;

		if( at_once( ) )
			return m_sources.m_join( m_sources.m_context, lobby );

		request_t request{ };
		request.m_lobby = lobby;

		return ask( request );
	}

	bool LobbyGate::ask( const request_t& request ) {
		m_request = request;

		// the map is being left already: the last one asked for counts.
		if( waits( ) )
			return true;

		drop( );

		if( !m_sources.m_leave( m_sources.m_context ) ) {
			m_sources.m_notice( m_sources.m_context, not_left );
			return false;
		}

		m_phase = phase_t::leaves;
		m_sources.m_notice( m_sources.m_context, "Your game here ends first: the coop lobby opens once its map is left" );

		return true;
	}

	// -- the wait --

	void LobbyGate::on_frame( const frame_event_t& event ) {
		if( m_phase == phase_t::idle )
			return;

		m_waited += event.m_frame_time;

		if( m_phase == phase_t::shows ) {
			// a session that never comes has said why itself.
			if( m_sources.m_show( m_sources.m_context ) || m_waited >= longest_wait )
				drop( );

			return;
		}

		const bool in_menu = event.m_state && !event.m_state->m_map[ 0 ] && !event.m_state->m_loading;
		const bool left    = in_menu && !m_sources.m_holds( m_sources.m_context );
		m_menu_frames      = left ? m_menu_frames + 1 : 0;

		if( m_menu_frames >= menu_frames ) {
			go_on( );
			return;
		}

		if( m_waited < longest_wait )
			return;

		drop( );
		m_sources.m_notice( m_sources.m_context, not_left );
	}

	void LobbyGate::go_on( ) {
		const bool invite = m_request.m_lobby != 0;
		const bool went   = invite ? m_sources.m_join( m_sources.m_context, m_request.m_lobby )
		                           : m_sources.m_host( m_sources.m_context, m_request.m_map, m_request.m_mode );

		drop( );

		if( went ) {
			m_phase = phase_t::shows;
			return;
		}

		m_sources.m_notice( m_sources.m_context,
		                    invite ? "The invite couldn't be accepted" : "The lobby couldn't be created" );
	}
}
