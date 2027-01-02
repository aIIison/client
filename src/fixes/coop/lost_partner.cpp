#include "lost_partner.h"

#include "bridge/coop_logic.h"
#include "client.h"
#include "console.h"
#include "engine/net_channel.h"
#include "fixes.h"

#include <utility>

namespace p2sr {

	LostPartner::LostPartner( )
	    : Feature{ "leave_without_partner",
	               "when hosting online coop, go back to the coop lobby once the partner is gone, where the run can go on" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	void LostPartner::install( ) {
		if( !get< Fixes >( ).interfaces( ).engine_server( ) ) {
			fail( "the engine's server wasn't found on this build" );
			return;
		}

		listen< &LostPartner::on_frame >( );
	}

	void LostPartner::session_changed( bool partner ) {
		m_gone    = !partner && ( m_partner || m_gone );
		m_partner = partner;
	}

	void LostPartner::on_frame( const frame_event_t& event ) {
		if( !left_alone( *event.m_state, *get< Fixes >( ).interfaces( ).engine_server( ) ) )
			return;

		// what the game's server asks for.
		console_detail( "[p2sr] leave_without_partner: the partner is gone\n" );
		client( ).run_command( "disconnect \"Partner disconnected\"" );
	}

	bool LostPartner::left_alone( const game_state_t& state, sdk::IVEngineServer& server ) noexcept {
		// one who is lost while a level loads is missed once it did: until then the server gives every guest 300 seconds.
		if( state.m_loading )
			return false;

		const bool                  hosts = state.online_host( );
		sdk::INetChannelInfo* const guest = hosts ? server.GetPlayerNetInfo( guest_client ) : nullptr;

		// a guest whose connection only broke off for a moment is still in the session, and keeps its time. one who left gets
		// this until they are gone, as every level begins with 300 seconds again.
		if( guest && m_gone )
			guest->SetTimeout( sdk::INetChannelInfo::shortest_timeout, false );

		const bool alone  = hosts && !guest;
		const bool before = std::exchange( m_guest, guest != nullptr );
		m_gone            = m_gone && !alone;

		return alone && before;
	}

}
