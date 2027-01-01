#include "guest_settings.h"

#include "bridge/coop_logic.h"
#include "client.h"
#include "console.h"
#include "engine/game_client.h"
#include "fixes.h"

#include <algorithm>

namespace p2sr {

	GuestSettings::GuestSettings( )
	    : Feature{ "keep_guest_settings",
	               "when hosting online coop, keep hearing the partner's settings after many levels in one session: their "
	               "Restart, their PB and their answer to a progress reset" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	void GuestSettings::install( ) {
		// is the count where this client writes it?
		for( const Signature& check : sdk::received_settings_checks ) {
			if( check.find( ) )
				continue;

			fail( check.ported( ) ? "the engine's count of a player's settings wasn't found on this build; after about 30 "
			                        "levels in one session the host stops hearing its partner's Restart"
			                      : "not ported to this OS yet; after about 30 levels in one session the host stops "
			                        "hearing its partner's Restart" );
			return;
		}

		if( !get< Fixes >( ).interfaces( ).engine_server( ) ) {
			fail( "the engine's server wasn't found on this build" );
			return;
		}

		listen< &GuestSettings::on_level_start >( );
	}

	std::string GuestSettings::detail( ) const {
		return "set back " + std::to_string( m_set_back ) + " times, from " + std::to_string( m_most ) + " at most";
	}

	void GuestSettings::on_level_start( const level_start_event_t& ) {
		sdk::IVEngineServer& server = *get< Fixes >( ).interfaces( ).engine_server( );
		const std::int32_t   count  = set_back_guest_settings( client( ).game_state( ), server );
		if( count == 0 )
			return;

		++m_set_back;
		m_most = ( std::max )( m_most, count );

		// the tests read this line.
		console_detail( "[p2sr] keep_guest_settings: the partner had sent %d settings, and the count starts over\n",
		                count );
	}

	std::int32_t set_back_guest_settings( const game_state_t& state, sdk::IVEngineServer& server ) noexcept {
		if( !state.online_host( ) )
			return 0;

		// is there a guest?
		sdk::INetChannelInfo* const channel = server.GetPlayerNetInfo( guest_client );
		sdk::CGameClient* const     guest   = channel ? sdk::CGameClient::of( channel ) : nullptr;
		if( !guest )
			return 0;

		const std::int32_t count = guest->received_settings;
		guest->received_settings = 0;

		return count;
	}

}
