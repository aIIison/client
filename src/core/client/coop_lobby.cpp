#include "coop_part.h"

#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "game_state.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "text.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <cstdint>

namespace p2sr {

	namespace {
		// the session as the lobby screen shows it; null without one.
		const lobby_state_t* lobby_state( void* context ) {
			const MatchLobby& match = static_cast< const Client* >( context )->coop( ).m_match_lobby;
			return match.connected( ) ? &match.state( ) : nullptr;
		}

		// what the lobby screen does: it drives the match session.
		coop_lobby::coop_lobby_actions_t lobby_actions( Client& client ) {
			coop_lobby::coop_lobby_actions_t actions{ };
			actions.m_context = &client;
			actions.m_state   = &lobby_state;
			actions.m_host    = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::host >;
			actions.m_start   = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::start >;
			actions.m_leave   = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::leave >;
			actions.m_join    = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::join >;
			actions.m_invite_overlay =
			    member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invite_overlay >;
			actions.m_invite   = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invite >;
			actions.m_friends  = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::friends >;
			actions.m_invites  = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invites >;
			actions.m_avatar   = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::avatar >;
			actions.m_set_mode = member_callback< &Client::set_mode >;

			// the progress reset: the game's own commands, the menu,
			// and the coop link to a partner on the client.
			actions.m_command   = member_callback< &Client::run_command >;
			actions.m_leave_map = member_callback< &Client::menus, &MenusPart::leave_map >;
			actions.m_set_global =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_server_global >;
			actions.m_partner  = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::coop_partner >;
			actions.m_progress = &CoopPart::coop_progress;
			if( client.feature_available( feature_t::coop_link ) ) {
				actions.m_send_reset =
				    member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::send_reset >;
				actions.m_reset_confirmed =
				    member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::reset_confirmed >;
			}

			return actions;
		}

		// a partner gone takes the player back to the lobby; a
		// host swap moves both players itself.
		void partner_gone( void* context, disconnect_reason_t reason, const lobby_state_t& before ) {
			auto& client = *static_cast< Client* >( context );
			client.coop( ).m_coop_lobby.disconnected( reason, before,
			                                          client.coop( ).m_host_swap.phase( ) != coop::swap_phase_t::idle );
		}

		// what the match session tells the lobby screen.
		MatchLobby::sources_t match_sources( Client& client ) {
			MatchLobby::sources_t sources{ };
			sources.m_events  = &client.events( );
			sources.m_context = &client;
			sources.m_changed =
			    member_callback< &Client::coop, &CoopPart::m_coop_lobby, &coop_lobby::CoopLobbyScreen::changed >;

			// found out on the game thread: the row goes off, and p2sr_status says why.
			sources.m_failed       = &Client::row_failed< feature_t::coop_lobby >;
			sources.m_command      = member_callback< &Client::run_command >;
			sources.m_disconnected = &partner_gone;
			return sources;
		}

		// the lobby screen, the match session behind it and the host swap.
		bool start_lobby( Client& client ) {
			if( client.feature_available( feature_t::coop_link ) )
				client.coop( ).m_coop_link.set_reset_listener(
				    member_callback< &Client::coop, &CoopPart::m_coop_lobby,
				                     &coop_lobby::CoopLobbyScreen::reset_by_host >,
				    &client );

			if( !client.coop( ).m_coop_lobby.install( { &client.ui( ), &client.events( ), &client.game_state( ),
			                                            lobby_actions( client ), &client.config( ) } ) )
				return false;

			if( !client.coop( ).m_match_lobby.install( match_sources( client ) ) )
				return false;

			client.coop( ).install_host_swap( );
			return true;
		}

		// the player's cl_chatfilters; the game's default while it can't be read.
		std::int32_t chat_filter_flags( void* context ) {
			const char* value =
			    static_cast< Client* >( context )->game( ).m_engine.console_variable( "cl_chatfilters" );
			std::int32_t flags{ };
			return value && parse_whole( value, flags ) ? flags : chat::default_filter_flags;
		}

		bool hud_on( void* context ) {
			return static_cast< const Client* >( context )->feature_active( feature_t::hud );
		}

		// the chat and the takeover that feeds it.
		bool start_chat( Client& client ) {
			chat::chat_sources_t sources{ };
			sources.m_ui           = &client.ui( );
			sources.m_events       = &client.events( );
			sources.m_config       = &client.config( );
			sources.m_context      = &client;
			sources.m_run          = member_callback< &Client::run_command >;
			sources.m_filter_flags = &chat_filter_flags;
			sources.m_hud          = &hud_on;
			if( !client.coop( ).m_chat.install( sources ) )
				return false;

			ChatTakeover::sources_t takeover{ };
			takeover.m_events  = &client.events( );
			takeover.m_context = &client;
			takeover.m_line    = member_callback< &Client::coop, &CoopPart::m_chat, &chat::Chat::receive >;
			takeover.m_open    = member_callback< &Client::coop, &CoopPart::m_chat, &chat::Chat::open >;
			takeover.m_failed  = &Client::row_failed< feature_t::chat_takeover >;
			return client.coop( ).m_chat_takeover.install( takeover );
		}

		// this player's Steam account, else the engine's own id of the local player.
		std::uint64_t own_steam_id( void* context ) {
			const EngineBridge& engine = static_cast< const Client* >( context )->game( ).m_engine;
			const std::uint64_t id     = engine.steam_account_id( );
			return id ? id : engine.local_steam_id( );
		}

		// the new session's lobby opens, where the new host starts the map.
		void open_new_lobby( void* context ) {
			static_cast< Client* >( context )->coop( ).m_coop_lobby.open( );
		}
	}

	// the coop lobby: the CM browser's coop Play and Practice and a
	// friend's session joined from the Steam overlay open it. it drives
	// the game's own match session through frontend/match_lobby.h; on an
	// OS without its values, or when the game's interfaces aren't found,
	// the row stays unavailable and the stock coop flow stays.
	void CoopPart::install_coop_lobby( ) {
		if( !MatchLobby::supported( ) )
			return;

		m_client->require_ui( feature_t::coop_lobby, coop_lobby::CoopLobbyScreen::document, &start_lobby );
	}

	// the coop host swap (coop/host_swap.h): both players on the
	// client agree in the pause menu, then each takes the stock path. the
	// guest leaves its session and creates one from the menu, inviting the
	// host; the host closes its session and accepts that invite. it talks
	// over the coop link and acts through the match lobby: without the
	// link it isn't offered.
	void CoopPart::install_host_swap( ) {
		if( !m_client->feature_available( feature_t::coop_link ) )
			return;

		coop::swap_actions_t actions{ };
		actions.m_context  = m_client;
		actions.m_send     = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::send_swap >;
		actions.m_post     = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::post_swap >;
		actions.m_read     = member_callback< &Client::coop, &CoopPart::m_coop_link, &coop::Link::partner_swap >;
		actions.m_steam_id = &own_steam_id;

		// a host's fullgame run ends as a reset; a CM attempt ends with its level.
		actions.m_end_run    = member_callback< &Client::run, &RunPart::m_fullgame, &fullgame::Timer::reset_run >;
		actions.m_leave      = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::leave >;
		actions.m_disconnect = member_callback< &Client::menus, &MenusPart::leave_map >;
		actions.m_host       = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::host >;
		actions.m_invite     = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invite >;
		actions.m_join       = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::join >;
		actions.m_invites    = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invites >;
		actions.m_notice     = &show_toast< toast_t::info >;
		actions.m_hosting    = &open_new_lobby;
		m_host_swap.set_actions( actions );
		m_coop_link.set_swap_listener(
		    member_callback< &Client::coop, &CoopPart::m_host_swap, &coop::HostSwap::receive >, m_client );

		m_client->require( m_client->events( ).add_listener< frame_event_t >( &host_swap_frame, m_client ),
		                   "the coop host swap isn't offered: no room for its frame listener" );
	}

	// what the swap sees of the game each frame: a few fields, no allocation.
	void CoopPart::host_swap_frame( void* context, const frame_event_t& event ) {
		CoopPart&           self  = static_cast< Client* >( context )->coop( );
		const game_state_t& state = *event.m_state;
		const MatchLobby&   match = self.m_match_lobby;
		coop::swap_frame_t  frame{ };
		frame.m_role            = state.m_coop_role;
		frame.m_partner         = self.m_client->game( ).m_engine.coop_partner( );
		frame.m_protocol        = self.m_client->game( ).m_engine.coop_partner_protocol( );
		frame.m_linked          = self.m_client->feature_active( feature_t::coop_link );
		frame.m_partner_present = state.m_coop_role == coop_role_t::host && state.m_partner.m_known;
		frame.m_at_menu         = !state.m_map[ 0 ] && !state.m_loading;
		frame.m_map             = state.m_map;
		frame.m_lobby           = match.connected( ) ? &match.state( ) : nullptr;
		frame.m_frame_time      = event.m_frame_time;
		self.m_host_swap.frame( frame );
	}

	// the client's chat: its own feed on the HUD and its own chat box,
	// in place of the game's. the takeover hands it every line the game's
	// chat HUD prints and the say and say_team binds. its feed is a HUD
	// element, so with the HUD row off the game's own chat stays. where the
	// takeover can't hook (its vtable or slots not found) the chat
	// never starts, its feature stays unavailable and the game's chat stays, as
	// with the pause menu; p2sr_status says why.
	void CoopPart::install_chat( ) {
		if( !ChatTakeover::supported( ) )
			return;

		m_client->require_ui( feature_t::chat_takeover, chat::Chat::document, &start_chat );
	}
}
