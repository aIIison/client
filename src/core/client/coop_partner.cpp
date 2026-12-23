#include "coop_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "config.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_player.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "leaderboard_guard.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "run/ghost.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "triggers/trigger_tools.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace {
		// the boards' answer about the partner's demo, as the partner knows it.
		recorded_partner::demo_state_t partner_demo( void* context, const char* map, robot_t robot, char* path,
		                                             std::size_t size, std::int32_t* ticks ) {
			switch( static_cast< Client* >( context )->menus( ).m_boards.partner_demo(
			    map, timer::comparison_t::board_run, robot, path, size, ticks ) ) {
			case boards::run_status_t::ready:
				return recorded_partner::demo_state_t::ready;
			case boards::run_status_t::downloading:
				return recorded_partner::demo_state_t::downloading;
			case boards::run_status_t::no_demo:
				return recorded_partner::demo_state_t::no_demo;
			case boards::run_status_t::unknown:
				return recorded_partner::demo_state_t::unknown;
			default:
				return recorded_partner::demo_state_t::failed;
			}
		}
	}

	void CoopPart::install_recorded_partner( ) {
		// a recorded partner for a coop map: the boards' demo of the
		// partner's side, the engine's command source and teleport for it.
		recorded_partner::sources_t partner_sources{ };
		partner_sources.m_events     = &m_client->events( );
		partner_sources.m_config     = &m_client->config( );
		partner_sources.m_demo       = &partner_demo;
		partner_sources.m_set_source = []( void* context, std::int32_t player, command_source_fn_t source,
		                                   void* source_context ) {
			return static_cast< Client* >( context )->game( ).m_engine.set_command_source( player, source,
			                                                                               source_context );
		};
		partner_sources.m_teleport = []( void* context, std::int32_t player, const vector_t* position,
		                                 const vector_t* angles, const vector_t* velocity ) {
			return static_cast< Client* >( context )->game( ).m_engine.teleport( player, position, angles, velocity );
		};
		partner_sources.m_run   = member_callback< &Client::run_command >;
		partner_sources.m_toast = []( void* context, const char* text ) {
			static_cast< Client* >( context )->ui( ).toast( text, toast_t::info );
		};
		partner_sources.m_sync = []( void* context, const partner_sync::event_t& event ) {
			partner_sync::record( static_cast< Client* >( context )->coop( ).m_partner_waits, event );
		};
		partner_sources.m_chat = []( void* context, std::int32_t player, const char* text ) {
			static_cast< Client* >( context )->coop( ).m_chat.receive( player, 0, text, nullptr );
		};

		// an orange partner's runner on the coop scoreboard.
		// the chat keeps the name-change lines this causes out of its feed.
		partner_sources.m_name = []( void* context, const char* name ) {
			auto& client = *static_cast< Client* >( context );
			client.coop( ).m_chat.client_renamed( name );
			return client.game( ).m_engine.name_second_player( name );
		};

		// what the partner drops goes where the run's went.
		partner_sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
			return static_cast< Client* >( context )->game( ).m_engine.server_entity( index, entity );
		};
		partner_sources.m_move = []( void* context, std::int32_t index, const vector_t* position,
		                             const vector_t* angles, const vector_t* velocity ) {
			return static_cast< Client* >( context )->game( ).m_engine.move_entity( index, position, angles, velocity );
		};
		partner_sources.m_problem = []( void* context, const char* why ) {
			static_cast< Client* >( context )->require( false, why );
		};
		partner_sources.m_context = m_client;
		partner_sources.m_timer_ticks =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::cm_timer_ticks >;
		partner_sources.m_set_run_start =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_run_start >;
		partner_sources.m_run_start_waits =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::run_start_waits >;
		partner_sources.m_set_view =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_view_angles >;
		partner_sources.m_place = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::place_player >;
		if( m_client->test_mode( ) ) {
			partner_sources.m_client_view =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::client_view >;
			partner_sources.m_sent_eye_angles =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::sent_eye_angles >;
		}
		partner_sources.m_game_root = &Client::game_root;
		partner_sources.m_field =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::server_entity_field >;
		partner_sources.m_paint = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::paint_at >;
		partner_sources.m_sweep = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::sweep >;
		partner_sources.m_players_collide =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::players_collide >;
		partner_sources.m_set_damage =
		    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::set_player_damage >;
		partner_sources.m_start = member_callback< &Client::coop, &CoopPart::start_partner >;

		m_client->require( feature_t::recorded_partner, m_recorded_partner.install( partner_sources ),
		                   "recorded_partner couldn't start: its settings or listeners couldn't be added" );

		if( m_client->test_mode( ) )
			install_test_drive( partner_sources );
	}

	void CoopPart::install_test_drive( const recorded_partner::sources_t& partner_sources ) {
		// p2sr_test_drive: a player driven from a demo the way the
		// partner is, with the partner's engine side. test mode only.
		{
			recorded_partner::test_drive_sources_t drive_sources{ };
			drive_sources.m_events = &m_client->events( );
			drive_sources.m_replay = recorded_partner::replay_sources( partner_sources );
			drive_sources.m_player =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::server_player >;
			drive_sources.m_drawn = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::drawn_view >;
			drive_sources.m_user_data       = m_client->user_data( ).c_str( );
			drive_sources.m_timer_ticks     = partner_sources.m_timer_ticks;
			drive_sources.m_run_start_waits = partner_sources.m_run_start_waits;
			drive_sources.m_partner_slot    = member_callback< &Client::coop, &CoopPart::m_recorded_partner,
			                                                   &recorded_partner::RecordedPartner::slot >;
			drive_sources.m_partner_clock   = member_callback< &Client::coop, &CoopPart::m_recorded_partner,
			                                                   &recorded_partner::RecordedPartner::run_clock >;
			drive_sources.m_game_root       = &Client::game_root;

			// the player can die.
			drive_sources.m_replay.m_set_damage = nullptr;
			m_client->require( m_test_drive.install( drive_sources ),
			                   "p2sr_test_drive couldn't start: no room for its event listeners" );
		}
	}

	// a coop map with a recorded partner: Solo Co-op even beside a
	// partner, always in challenge mode.
	bool CoopPart::start_partner( const char* map ) {
		m_client->set_mode( run_mode_t::practice );
		if( !m_recorded_partner.arm( map ) )
			return false;
		if( start_solo_coop( map, true ) )
			return true;
		m_recorded_partner.stop( );
		return false;
	}
}
