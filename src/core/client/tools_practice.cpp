#include "tools_part.h"

#include "boards/boards.h"
#include "boards/playback.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "coop_part.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame_screen.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "leaderboard.h"
#include "loading_part.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "settings/feature_settings.h"
#include "ui.h"
#include "ui_backend.h"
#include "vulkan_layer.h"

#include <cstddef>

namespace p2sr {

	namespace {
		// what the fixes keep of the frames before a load isn't the game's any more.
		void savestate_done( void* context, const savestate_done_t& result ) {
			auto&      owner  = *static_cast< Client* >( context );
			const bool loaded = result.m_op == savestate_op_t::load;
			owner.game( ).m_fixes.hold_render_threading( false );
			if( loaded && result.m_ok )
				owner.game( ).m_fixes.invalidate_render_caches( );
			// the load let go of every held button, the partner view's too.
			owner.coop( ).m_remote_view.savestate_done( loaded, result.m_ok );
			owner.coop( ).m_recorded_partner.savestate_done( loaded, result.m_slot + 1, result.m_ok );
			practice::Practice::instant_done( &owner.tools( ).m_practice_tools,
			                                  practice::instant_done_t{ loaded, result.m_slot + 1, result.m_ok,
			                                                            result.m_ms, result.m_bytes, result.m_error } );
		}

		// instant savestates: through the engine bridge, which runs
		// them at the start of a frame and tells the tools how it went.
		bool request_savestate( void* client, bool load, std::size_t slot ) {
			auto& self = *static_cast< Client* >( client );
			if( slot < 1 ||
			    !self.game( ).m_engine.request_savestate( load ? savestate_op_t::load : savestate_op_t::save, slot - 1,
			                                              &savestate_done, client ) )
				return false;
			self.game( ).m_fixes.hold_render_threading( true );
			return true;
		}

		// why there are no instant savestates now; null while there are.
		const char* instant_problem( void* client ) {
			const auto& self = *static_cast< const Client* >( client );
			if( const char* need = self.loading( ).savestates_need( ) )
				return need;
			if( !self.loading( ).m_instant_problem.empty( ) )
				return self.loading( ).m_instant_problem.c_str( );
			return self.game( ).m_engine.instant_savestates( ) ? nullptr
			                                                   : self.game( ).m_engine.instant_savestates_problem( );
		}
	}

	void ToolsPart::install_practice( ) {
		// the practice tools (3.6): each checks its row and run mode when used,
		// so nothing here depends on the mode at start.
		practice::practice_sources_t tool_sources{ };
		tool_sources.m_events    = &m_client->events( );
		tool_sources.m_config    = &m_client->config( );
		tool_sources.m_state     = &m_client->game_state( );
		tool_sources.m_user_data = m_client->user_data( ).c_str( );
		tool_sources.m_context   = m_client;
		tool_sources.m_run       = member_callback< &Client::run_command >;
		tool_sources.m_teleport  = []( void* client, const vector_t* position, const vector_t* angles,
                                      const vector_t* velocity ) {
            return static_cast< Client* >( client )->game( ).m_engine.teleport( 0, position, angles, velocity );
		};
		tool_sources.m_cvar  = member_callback< &Client::game, &GamePart::variable_value >;
		tool_sources.m_toast = []( void* client, const char* text ) {
			static_cast< Client* >( client )->ui( ).toast( text, toast_t::success );
		};
		tool_sources.m_mode        = member_callback< &Client::mode >;
		tool_sources.m_keep_cheats = []( void* client ) {
			return static_cast< const Client* >( client )->solo_coop_run( );
		};

		// a P2SR guest follows the host's mode over the coop link.
		tool_sources.m_guest_follows = []( void* client ) {
			const Client& self = *static_cast< const Client* >( client );
			return self.coop( ).m_coop_link.installed( ) && self.game_state( ).m_coop_role == coop_role_t::host &&
			       self.game( ).m_engine.coop_partner( ) == coop_partner_t::p2sr;
		};
		tool_sources.m_splitscreen = []( void* client ) {
			return static_cast< const Client* >( client )->game( ).m_engine.coop_partner( ) ==
			       coop_partner_t::splitscreen;
		};
		tool_sources.m_row = []( void* client, feature_t row ) {
			const auto& self = *static_cast< Client* >( client );
			return self.feature( row ) != 0 && self.feature_available( row );
		};

		tool_sources.m_instant             = &request_savestate;
		tool_sources.m_instant_online_test = m_client->test_mode( );
		tool_sources.m_instant_problem     = &instant_problem;

		// a coop guest's bookmarks go through its P2SR host, whose server
		// moves the guest's player, the partner.
		tool_sources.m_host_problem = []( void* client ) -> const char* {
			const auto& self = *static_cast< const Client* >( client );
			return self.feature_available( feature_t::coop_link )
			           ? self.coop( ).m_coop_link.teleport_problem( )
			           : "the coop link couldn't start, and only the host's game can move a player";
		};
		tool_sources.m_ask_host = []( void* client, const practice::bookmark_t& bookmark ) {
			return static_cast< Client* >( client )->coop( ).m_coop_link.request_teleport(
			    { bookmark.m_position, bookmark.m_angles, bookmark.m_velocity } );
		};
		tool_sources.m_teleport_guest = []( void* client, const vector_t* position, const vector_t* angles,
		                                    const vector_t* velocity ) {
			return static_cast< Client* >( client )->game( ).m_engine.teleport( 1, position, angles, velocity );
		};
		tool_sources.m_timer      = &m_client->run( ).m_timer;
		tool_sources.m_triggers   = &m_triggers;
		const bool practice_ready = m_practice_tools.install( tool_sources );
		for( const feature_t row : { feature_t::teleports, feature_t::noclip, feature_t::timescale,
		                             feature_t::segment_loops, feature_t::savestates } )
			m_client->available( )[ static_cast< std::size_t >( row ) ] = practice_ready;
		m_client->require( practice_ready,
		                   "practice tools unavailable: their key settings or listeners couldn't be added" );
	}
}
