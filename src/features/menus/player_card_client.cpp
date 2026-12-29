#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "client/coop_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "fullgame/fullgame_screen.h"
#include "player_card.h"
#include "settings/open_settings.h"
#include "shell.h"

#include <cstdint>
#include <cstdlib>

// what the player card asks of the client: the player's standing on the boards, and what its clicks open.
namespace p2sr::menu {
	void PlayerCard::install( ) {
		if( !install( client_sources( ) ) )
			fail( "the UI refused its data" );
	}

	player_card_sources_t PlayerCard::client_sources( ) const {
		player_card_sources_t sources{ };
		sources.m_ui        = &ui( );
		sources.m_config    = &config( );
		sources.m_events    = &events( );
		sources.m_context   = &client( );
		sources.m_user_data = client( ).user_data( ).c_str( );

		// what the boards and Steam know of the player.
		sources.m_standing         = component_callback< &boards::Boards::standing >;
		sources.m_standing_pending = component_callback< &boards::Boards::standing_pending >;
		sources.m_board_revision   = component_callback< &boards::Boards::revision >;
		sources.m_steam_id         = component_callback< &PlayerCard::steam_id >;
		sources.m_avatar           = coop_callback< &CoopPart::m_match_lobby, &MatchLobby::medium_avatar >;

		// its rows and its button.
		sources.m_open_profile  = component_callback< &PlayerCard::open_board_profile >;
		sources.m_open_browser  = component_callback< &PlayerCard::open_challenge_mode >;
		sources.m_open_category = component_callback< &PlayerCard::open_fullgame_board >;
		sources.m_open_setting  = component_callback< &settings::OpenSettings::open_row >;

		return sources;
	}

	// the account "you" is on the boards, remembered from the last start.
	std::uint64_t PlayerCard::steam_id( ) const {
		return std::strtoull( get< boards::Boards >( ).profile( ), nullptr, 10 );
	}

	// false until the player's account is known.
	bool PlayerCard::open_board_profile( ) {
		return os::open_url( client( ).menus( ).m_leaderboard.profile_page( get< boards::Boards >( ).profile( ) ).c_str( ) );
	}

	bool PlayerCard::open_challenge_mode( ) {
		return client( ).menus( ).open_screen( cm::CmScreen::screen_id );
	}

	bool PlayerCard::open_fullgame_board( const char* category ) {
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::browser );

		return get< fullgame::FullgameScreen >( ).open_board( category );
	}
}
