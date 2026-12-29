#include "viewsnaps.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client/command_arguments.h"
#include "client/game_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "console.h"
#include "core_start.h"
#include "custom_actions/custom_actions.h"
#include "latency/mouse_reads.h"
#include "settings/held_values.h"
#include "ui.h"
#include "viewsnap_hud.h"
#include "viewsnaps_base.h"
#include "viewsnaps_panel.h"

#include <algorithm>

// what the viewsnaps ask of the client (docs/viewsnaps-plan.md), and their console command.
namespace p2sr::viewsnaps {
	namespace {
		Client& client_of( void* context ) {
			return *static_cast< Client* >( context );
		}

		// -- the player --

		settings::play_t play_now( const Client& client ) {
			const game_state_t& state    = client.game_state( );
			const bool          guest    = state.m_coop_role == coop_role_t::guest;
			const bool          in_level = state.m_map[ 0 ] != '\0';
			const bool          coop     = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;

			// the level.
			settings::play_t play{ };
			play.m_in_level = in_level;
			play.m_coop     = in_level && coop;

			// the robots played here.
			play.m_blue   = !guest;
			play.m_orange = guest || state.m_splitscreen;

			// the kind of play.
			play.m_challenge_mode = state.m_challenge_mode;
			play.m_practice       = client.mode( ) == run_mode_t::practice;

			return play;
		}

		// the place that picks a route.
		void where_player( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			const Client&          client = client_of( context );
			const game_state_t&    state  = client.game_state( );
			const settings::play_t play   = play_now( client );

			// the conditions that may hold, and the map.
			here.m_possible = route_conditions( play );
			here.m_map      = state.m_map;

			// the kind of run. a demo's map load is no attempt, although the game may still be in challenge mode.
			challenge = state.m_challenge_mode && !state.m_demo_playback;
			category  = srconfigs_category( state.m_challenge_mode, play.m_coop, client.solo_coop_run( ) );
		}

		// false when no level runs, or the player isn't known yet.
		bool player_view( void* context, float& pitch, float& yaw ) {
			const game_state_t& state = client_of( context ).game_state( );

			pitch = state.m_player.m_angles.m_x;
			yaw   = state.m_player.m_angles.m_y;

			return state.m_map[ 0 ] != '\0' && state.m_player.m_known;
		}

		bool zoom_held( void* context ) {
			return ( client_of( context ).game_state( ).m_player.m_buttons & sdk::IN_ZOOM ) != 0;
		}

		bool arm_key_bound( void* context ) {
			const Client& client = client_of( context );

			return arm_key_set( engine_callback< &EngineBridge::key_binding >, context,
			                    client.get< custom_actions::CustomActions >( ).actions( ),
			                    client.settings( ).m_feature_settings.here( ) );
		}

		void toast_line( void* context, const char* text, bool warning ) {
			client_of( context ).ui( ).toast( text, warning ? toast_t::warning : toast_t::info );
		}

		// -- the count divider on the game's mouse read (platform/raw_mouse.h) --

		void set_count_divider( void* context, std::uint32_t x, std::uint32_t y ) {
			client_of( context ).get< MouseReads >( ).mouse( ).set_count_divider( x, y );
		}

		// what the game would get of these raw reads, an x and a y each. false while the read isn't hooked.
		bool divide_reads( void* context, const std::int32_t* raw, std::size_t reads, std::int32_t* game ) {
			const RawMouse& mouse = client_of( context ).get< MouseReads >( ).mouse( );

			// a copy, so the game's own divider doesn't move.
			CountDivider divider = mouse.count_divider( );

			// feed it every read.
			for( std::size_t read = 0; read < reads; ++read ) {
				int x = raw[ read * 2 ];
				int y = raw[ read * 2 + 1 ];

				divider.apply( x, y );

				game[ read * 2 ]     = x;
				game[ read * 2 + 1 ] = y;
			}

			// the answer only means something while the read is hooked.
			return mouse.divider_installed( );
		}

		// -- p2sr_snap --

		// the viewsnap binds (next, prev, reset, record, edit), and for the game test status, arm <step> and divide
		// <raw x> <raw y> [...].
		void snap_command( const sdk::CCommand& command ) {
			// the route editor.
			if( argument_is( command, 1, "edit" ) ) {
				g_client.get< ViewsnapsPanel >( ).open_in_level( );
				return;
			}

			// the binds.
			Viewsnaps& viewsnaps = g_client.get< Viewsnaps >( );

			if( viewsnaps.action( command.Arg( 1 ) ) )
				return;

			// the tests' actions. the longest is divide: its name and the command's, then an x and a y for each read.
			constexpr std::size_t most_arguments = 2 + 2 * most_divide_reads;

			const auto arguments = arguments_of< most_arguments >( command );
			const int  count     = std::min( command.ArgC( ), static_cast< int >( most_arguments ) );

			viewsnaps.command( count, arguments.data( ), &console_print_line, nullptr );
		}
	}

	void Viewsnaps::install( ) {
		// the newest set, fetched or shipped, and the player's own files.
		const std::string  shipped   = Client::core_folder( ) + "/viewsnaps/base";
		const std::string& user_data = client( ).user_data( );

		m_base_folder = base_to_read( shipped.c_str( ), user_data.c_str( ) );
		m_user_folder = user_data + "/viewsnaps/user";

		if( !install( client_sources( ) ) )
			fail( "their settings or listeners couldn't be added" );

		// the player's own files that can't be read, as the Viewsnaps page names them.
		for( const broken_file_t& file : broken_files( ) )
			early_log( "[p2sr] viewsnaps: %s", broken_text( file ).c_str( ) );
	}

	sources_t Viewsnaps::client_sources( ) {
		sources_t sources{ };
		sources.m_context = &client( );

		// what they follow, and where the routes are.
		sources.m_events      = &events( );
		sources.m_config      = &config( );
		sources.m_base_folder = m_base_folder.c_str( );
		sources.m_user_folder = m_user_folder.c_str( );

		// the game's console.
		sources.m_run  = member_callback< &Client::run_command >;
		sources.m_cvar = member_callback< &Client::game, &GamePart::variable_value >;
		sources.m_held = &get< settings::HeldValues >( );

		// the player.
		sources.m_where    = &where_player;
		sources.m_view     = &player_view;
		sources.m_zoomed   = &zoom_held;
		sources.m_run_mode = menus_callback< &MenusPart::in_run_mode >;

		// what they show.
		sources.m_toast = &toast_line;
		sources.m_hint  = component_callback< &ViewsnapHud::show >;

		// the key a load needs to arm.
		sources.m_arm_key_set = &arm_key_bound;

		// the game's mouse read. until it is hooked at the first frame, nobody calls these.
		sources.m_set_divider = &set_count_divider;
		sources.m_divide      = &divide_reads;

		return sources;
	}

	void Viewsnaps::first_frame( ) {
		// status, arm and divide are for tests.
		game( ).add_word_command( "p2sr_snap", "Viewsnaps: arm a snap, reset the mouse, record or edit",
		                          "next|prev|reset|record|edit", &snap_command );
		game( ).add_old_command( "p2sr_viewsnap", "Now p2sr_snap.", &snap_command );

		// the row goes; the routes can still be read and edited.
		if( !get< MouseReads >( ).mouse( ).divider_installed( ) )
			client( ).feature_failed( which( ), "they need the game's mouse read, which isn't hooked on this build" );
	}
}
