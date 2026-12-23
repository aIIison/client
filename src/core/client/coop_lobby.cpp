#include "coop_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_commands.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "run_part.h"
#include "screen_input.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <cstdint>

namespace p2sr {

	namespace {
		// the lobby screen, the match session behind it and the host swap.
		bool start_lobby( Client& client ) {
			coop_lobby::coop_lobby_actions_t actions{ };
			actions.m_context = &client;
			actions.m_state   = []( void* context ) -> const lobby_state_t* {
                const MatchLobby& match = static_cast< Client* >( context )->coop( ).m_match_lobby;
                return match.connected( ) ? &match.state( ) : nullptr;
			};
			actions.m_host  = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::host >;
			actions.m_start = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::start >;
			actions.m_leave = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::leave >;
			actions.m_join  = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::join >;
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
				client.coop( ).m_coop_link.set_reset_listener(
				    member_callback< &Client::coop, &CoopPart::m_coop_lobby,
				                     &coop_lobby::CoopLobbyScreen::reset_by_host >,
				    &client );
			}
			if( !client.coop( ).m_coop_lobby.install(
			        { &client.ui( ), &client.events( ), &client.game_state( ), actions, &client.config( ) } ) )
				return false;

			MatchLobby::sources_t sources{ };
			sources.m_events  = &client.events( );
			sources.m_context = &client;
			sources.m_changed =
			    member_callback< &Client::coop, &CoopPart::m_coop_lobby, &coop_lobby::CoopLobbyScreen::changed >;
			// found out on the game thread: the row goes off, and p2sr_status says why.
			sources.m_failed  = &Client::row_failed< feature_t::coop_lobby >;
			sources.m_command = member_callback< &Client::run_command >;
			// a partner gone takes the player back to the lobby; a
			// host swap moves both players itself.
			sources.m_disconnected = []( void* context, disconnect_reason_t reason, const lobby_state_t& before ) {
				auto& client = *static_cast< Client* >( context );
				client.coop( ).m_coop_lobby.disconnected(
				    reason, before, client.coop( ).m_host_swap.phase( ) != coop::swap_phase_t::idle );
			};
			if( !client.coop( ).m_match_lobby.install( sources ) )
				return false;

			client.coop( ).install_host_swap( );
			return true;
		}

		// the chat and the takeover that feeds it.
		bool start_chat( Client& client ) {
			chat::chat_sources_t sources{ };
			sources.m_ui      = &client.ui( );
			sources.m_events  = &client.events( );
			sources.m_config  = &client.config( );
			sources.m_context = &client;
			sources.m_run     = []( void* context, const char* line ) {
                static_cast< Client* >( context )->run_command( line );
			};
			sources.m_filter_flags = []( void* context ) {
				const char* value =
				    static_cast< Client* >( context )->game( ).m_engine.console_variable( "cl_chatfilters" );
				std::int32_t flags{ };
				return value && parse_whole( value, flags ) ? flags : chat::default_filter_flags;
			};
			sources.m_hud = []( void* context ) {
				return static_cast< Client* >( context )->feature_active( feature_t::hud );
			};
			if( !client.coop( ).m_chat.install( sources ) )
				return false;

			ChatTakeover::sources_t takeover{ };
			takeover.m_events  = &client.events( );
			takeover.m_context = &client;
			takeover.m_line    = []( void* context, std::int32_t player, std::int32_t filter, const char* text,
                                  const void* source ) {
                auto& client = *static_cast< Client* >( context );
                return client.coop( ).m_chat.receive( player, filter, text, source );
			};
			takeover.m_open = []( void* context, bool team ) {
				auto& client = *static_cast< Client* >( context );
				return client.coop( ).m_chat.open( team );
			};
			takeover.m_failed = []( void* context, const char* why ) {
				static_cast< Client* >( context )->feature_failed( feature_t::chat_takeover, why );
			};
			return client.coop( ).m_chat_takeover.install( takeover );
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
		actions.m_steam_id = []( void* context ) {
			const EngineBridge& engine = static_cast< Client* >( context )->game( ).m_engine;
			const std::uint64_t id     = engine.steam_account_id( );
			return id ? id : engine.local_steam_id( );
		};

		// a host's fullgame run ends as a reset; a CM attempt ends with its level.
		actions.m_end_run = []( void* context ) { static_cast< Client* >( context )->run( ).m_fullgame.reset_run( ); };
		actions.m_leave   = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::leave >;
		actions.m_disconnect = member_callback< &Client::menus, &MenusPart::leave_map >;
		actions.m_host       = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::host >;
		actions.m_invite     = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invite >;
		actions.m_join       = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::join >;
		actions.m_invites    = member_callback< &Client::coop, &CoopPart::m_match_lobby, &MatchLobby::invites >;
		actions.m_notice     = []( void* context, const char* text ) {
            static_cast< Client* >( context )->ui( ).toast( text );
		};

		// the new session's lobby opens, where the new host starts the map.
		actions.m_hosting = []( void* context ) { static_cast< Client* >( context )->coop( ).m_coop_lobby.open( ); };
		m_host_swap.set_actions( actions );
		m_coop_link.set_swap_listener(
		    member_callback< &Client::coop, &CoopPart::m_host_swap, &coop::HostSwap::receive >, m_client );

		m_client->require( m_client->events( ).add_listener< frame_event_t >( &host_swap_frame, m_client ),
		                   "the coop host swap isn't offered: no room for its frame listener" );
	}

	// what the swap sees of the game each frame: a few fields, no allocation.
	void CoopPart::host_swap_frame( void* context, const frame_event_t& event ) {
		CoopPart&           client = static_cast< Client* >( context )->coop( );
		const game_state_t& state  = *event.m_state;
		const MatchLobby&   match  = client.m_match_lobby;
		coop::swap_frame_t  frame{ };
		frame.m_role            = state.m_coop_role;
		frame.m_partner         = client.m_client->game( ).m_engine.coop_partner( );
		frame.m_protocol        = client.m_client->game( ).m_engine.coop_partner_protocol( );
		frame.m_linked          = client.m_client->feature_active( feature_t::coop_link );
		frame.m_partner_present = state.m_coop_role == coop_role_t::host && state.m_partner.m_known;
		frame.m_at_menu         = !state.m_map[ 0 ] && !state.m_loading;
		frame.m_map             = state.m_map;
		frame.m_lobby           = match.connected( ) ? &match.state( ) : nullptr;
		frame.m_frame_time      = event.m_frame_time;
		client.m_host_swap.frame( frame );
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
