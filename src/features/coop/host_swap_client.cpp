#include "host_swap.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop_link.h"
#include "coop_lobby_screen.h"
#include "fullgame/fullgame.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "menus/menu_screen.h"
#include "ui.h"

// what the host swap asks of the client, what it sees of the game, and its command.
namespace p2sr::coop {
	using coop_lobby::CoopLobbyScreen;

	namespace {
		// p2sr_coop_swap_host: the pause menu's Swap host as a command to bind. the swap
		// starts once both players pressed it; pressed again while waiting, it withdraws.
		void coop_swap_host_command( const sdk::CCommand& ) {
			HostSwap&   swap = g_client.get< HostSwap >( );
			const char* why  = swap.unavailable( );
			const bool  idle = swap.phase( ) == swap_phase_t::idle;

			// can it start at all?
			if( idle && why[ 0 ] ) {
				console_print( "[p2sr] swap host isn't offered: %s\n", why );
				return;
			}

			// press it.
			if( !swap.act( ) ) {
				console_print( "[p2sr] swap host: a swap is already under way\n" );
				return;
			}

			// say what it waits for.
			swap_view_t view{ };
			swap.view( view );
			console_print( "[p2sr] %s: %s\n", view.m_title, view.m_note );
		}
	}

	HostSwap::HostSwap( ) : SelfAdding{ "host_swap", stage_t::menus } {
		// it acts through the lobby and its match session, so it stops before they go.
		after< CoopLobbyScreen >( );
	}

	void HostSwap::install( ) {
		Link& link = get< Link >( );

		// the players agree over the link, and the lobby makes the new session.
		if( link.works( ) && get< CoopLobbyScreen >( ).works( ) ) {
			set_actions( client_actions( ) );
			link.set_swap_listener( member_callback< &HostSwap::receive >, this );
		}

		// it moves on frame by frame. without the lobby or the link it still sees where the player is, for its entry.
		listen< &HostSwap::on_frame >( );
	}

	void HostSwap::remove( ) {
		get< Link >( ).set_swap_listener( nullptr, nullptr );
		set_actions( { } );
	}

	void HostSwap::follow( ) {
		set_enabled( get< Link >( ).on( ) && get< CoopLobbyScreen >( ).on( ) );
	}

	swap_actions_t HostSwap::client_actions( ) const {
		swap_actions_t actions{ };
		actions.m_context = &client( );

		// talk to the partner.
		actions.m_send = component_callback< &Link::send_swap >;
		actions.m_post = component_callback< &Link::post_swap >;
		actions.m_read = component_callback< &Link::partner_swap >;

		// leave the old session. a host's fullgame run ends as a reset; an attempt ends with its level.
		actions.m_end_run    = component_callback< &fullgame::Timer::reset_run >;
		actions.m_leave      = component_callback< &MatchLobby::leave >;
		actions.m_disconnect = component_callback< &menu::GameMenu::leave_map >;

		// meet in the new one.
		actions.m_steam_id = component_callback< &HostSwap::own_steam_id >;
		actions.m_host     = component_callback< &MatchLobby::host >;
		actions.m_invite   = component_callback< &MatchLobby::invite >;
		actions.m_join     = component_callback< &MatchLobby::join >;
		actions.m_invites  = component_callback< &MatchLobby::invites >;
		actions.m_start    = component_callback< &CoopLobbyScreen::start_session >;

		// what the player sees: the loading screen, and the rest only when something goes wrong.
		actions.m_cover   = component_callback< &HostSwap::cover_map >;
		actions.m_uncover = component_callback< &HostSwap::uncover_map >;
		actions.m_notice  = &show_toast< toast_t::info >;
		actions.m_hosting = component_callback< &HostSwap::open_new_lobby >;

		return actions;
	}

	std::uint64_t HostSwap::own_steam_id( ) const {
		const std::uint64_t account = game( ).steam_account_id( );

		// without the Steam API, the engine's own idea of the local player.
		return account ? account : game( ).local_steam_id( );
	}

	// where the new host sees a swap that didn't go by itself.
	void HostSwap::open_new_lobby( ) {
		get< CoopLobbyScreen >( ).open( );
	}

	// the loading screen from the old map to the new one. the main menu would open under it and take its clicks.
	bool HostSwap::cover_map( const char* map, std::int32_t step ) {
		// the bar's share of a step. the rest is the map's own load.
		constexpr std::int32_t step_percent{ 8 };

		const std::int32_t percent = step * step_percent;
		if( !get< loading::LoadingScreen >( ).hold( map, percent, percent + step_percent ) )
			return false;

		get< menu::MenuScreen >( ).keep_closed( true );
		return true;
	}

	void HostSwap::uncover_map( ) {
		get< loading::LoadingScreen >( ).release( );
		get< menu::MenuScreen >( ).keep_closed( false );

		// the lobby has missed the new session. who joined it is no news by now.
		get< CoopLobbyScreen >( ).changed( false );
	}

	// what the swap sees of the game each frame: a few fields, no allocation.
	void HostSwap::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		const bool          host  = state.m_coop_role == coop_role_t::host;

		swap_frame_t seen{ };

		// the players, and whether their clients can talk.
		seen.m_role            = state.m_coop_role;
		seen.m_partner         = game( ).coop_partner( );
		seen.m_protocol        = game( ).coop_partner_protocol( );
		seen.m_linked          = get< Link >( ).on( );
		seen.m_partner_present = host && state.m_partner.m_known;

		// where this game is.
		seen.m_at_menu    = !state.m_map[ 0 ] && !state.m_loading;
		seen.m_map        = state.m_map;
		seen.m_lobby      = get< CoopLobbyScreen >( ).game_session( );
		seen.m_frame_time = event.m_frame_time;

		frame( seen );
	}

	void HostSwap::first_frame( ) {
		game( ).add_command( "p2sr_coop_swap_host",
		                     "Coop: press Swap host (the swap starts once both players pressed it; again to withdraw).",
		                     &coop_swap_host_command );
	}
}
