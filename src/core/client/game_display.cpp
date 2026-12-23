#include "game_part.h"

#include "boards/boards.h"
#include "bundled_dxvk.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/remote_view.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "hud/crosshair.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard.h"
#include "load_hooks.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "os.h"
#include "platform_signatures.h"
#include "recorded_partner/recorded_partner.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "startup_picture.h"
#include "startup_stages.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "user_data.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace p2sr {

	void GamePart::install_display( ) {
		// the UI draws through the game's D3D9 device once it exists; the
		// documents live next to the core in ui/. whether the renderer chain
		// is right is only known later, so the hook reports that itself.
		const std::string ui_log =
		    ( std::filesystem::u8path( m_client->user_data( ) ) / "logs" / "ui.log" ).u8string( );

		m_client->require( m_render.install( m_client->ui_folder( ).c_str( ), ui_log.c_str( ) ),
		                   "UI unavailable: the render hook couldn't start" );

		// the screens' events (clicks, keys, typing) are raised where the UI
		// takes input, on the thread that presents, and run here on the game
		// thread: first of every frame, so the frame's other listeners
		// already see what they did.
		m_client->require( m_client->events( ).add_listener< frame_event_t >(
		                       []( void*, const frame_event_t& ) { UiBackend::instance( ).run_events( ); }, m_client ),
		                   "the screens don't answer: no room for the UI's frame listener" );

		// the UI draws from the engine's start-up (the boot screen),
		// but takes the window's input only once the engine runs frames: by
		// then the engine's and the input system's window handlers are in,
		// so the UI's goes over them as it always has.
		m_client->require( m_client->events( ).add_listener< frame_event_t >( &attach_input, m_client ),
		                   "the screens take no input: no room for the UI's input listener" );

		// the display adjustments join the render hook once it draws.
		// the first frame comes before the fixes' (restore_options runs
		// r_intensity, which this registers).
		m_client->require( m_client->events( ).add_listener< frame_event_t >( &attach_display, m_client ) &&
		                       m_client->events( ).add_listener< client_shutdown_event_t >( &remove_display, m_client ),
		                   "display adjustments unavailable: no room for their listeners" );
	}

	// the first frame, once.
	void GamePart::attach_input( void* context, const frame_event_t& ) {
		GamePart& client = static_cast< Client* >( context )->game( );
		client.m_client->events( ).remove_listener< frame_event_t >( &attach_input, context );
		client.m_render.attach_input( );
	}

	void GamePart::attach_display( void* context, const frame_event_t& ) {
		GamePart& client = static_cast< Client* >( context )->game( );
		if( !client.m_display.installed( ) && !client.m_display.install( client.m_engine.cvar( ) ) ) {
			client.m_client->events( ).remove_listener< frame_event_t >( &attach_display, context );
			client.m_client->require( false,
			                          "display adjustments unavailable: the console or mat_monitorgamma and "
			                          "mat_viewportscale weren't found; Brightness, Render scale and Intensity do "
			                          "nothing under Vulkan" );
			client.m_fixes.attach_display( nullptr );
			return;
		}

		// the render hook finds the device on its own thread; until then, try
		// again next frame.
		const render_state_t state = client.m_render.state( );
		if( state == render_state_t::waiting_for_modules || state == render_state_t::waiting_for_device )
			return;

		client.m_client->events( ).remove_listener< frame_event_t >( &attach_display, context );
		portal2_modules_t modules;
		modules.refresh( );
		if( state != render_state_t::drawing || !client.m_display.attach( client.m_render.device( ), modules ) ) {
			client.m_client->require( false,
			                          "display adjustments unavailable: the D3D9 device's SetViewport couldn't be "
			                          "hooked; Brightness in a window, Render scale and Intensity do nothing" );
			client.m_fixes.attach_display( nullptr );
			return;
		}

		client.m_render.set_display( &client.m_display );

		// the performance fixes get its hooks, as p2boost's Plugin hands them
		// over.
		client.m_fixes.attach_display( &client.m_display );
		if( !client.m_display.viewport_commit_found( ) )
			client.m_client->require(
			    false,
			    game::portal2_platform_signatures( ).viewport_commit_skip
			        ? "display adjustments: shaderapivk's zero-size viewport skip didn't match; with Render scale "
			          "below 100% a hidden split-screen view may show"
			        : "display adjustments: shaderapivk's zero-size viewport skip isn't ported to this OS yet; with "
			          "Render scale below 100% a hidden split-screen view may show" );
	}

	void GamePart::remove_display( void* context, const client_shutdown_event_t& ) {
		GamePart& client = static_cast< Client* >( context )->game( );
		client.m_fixes.release_display( );
		client.m_render.set_display( nullptr );
		client.m_display.remove( );
	}

	// the bundled DXVK loads now or not at all: the engine, and the game's
	// own DXVK with it, loads after the client starts. from here its row says
	// whether this run renders through it, which the run badge reads; its
	// setting says what the next start loads. the row stays switchable, and
	// a failure leaves the game's own DXVK and says why in p2sr_status.
	void GamePart::install_bundled_dxvk( ) {
		int&        row = m_client->features( )[ static_cast< std::size_t >( feature_t::newer_dxvk ) ];
		std::string problem;
		row = row && boot::load_bundled_dxvk( Client::core_folder( ), problem ) ? 1 : 0;

		m_client->require( feature_t::newer_dxvk, true, "" );

		m_client->require( problem.empty( ), ( "newer_dxvk: " + problem + "; the game's own DXVK runs" ).c_str( ) );
	}

	// the layer goes into the loader's environment now or not at all: the
	// renderer makes its Vulkan instance once, at the engine's start. it
	// loads in every game: a window's vsync and the display times
	// need it, and it measured free (docs/performance.md). the vendor's
	// extensions go on the game's device wherever the GPU has them, so the
	// Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows switch live.
	// P2SR_NO_VULKAN_LAYER=1 leaves it out (development:
	// the cost measure, a driver that minds it). where the loader ignores
	// its environment (a game run as administrator), the layer goes
	// straight under the bundled DXVK, loaded just before, instead: only one
	// of the two ways, so it never loads twice.
	void GamePart::install_vulkan_layer( ) {
		if( os::environment_variable( "P2SR_NO_VULKAN_LAYER" ) == "1" ) {
			vulkan_layer( ).set_boot_problem(
			    "the client's Vulkan layer is off for this start (P2SR_NO_VULKAN_LAYER)" );
			vulkan_layer( ).start_probe( );
			return;
		}

		// P2SR_VULKAN_LAYER_UNDER_DXVK=1 takes that way in any game (tests).
		if( os::loader_ignores_environment( ) || os::environment_variable( "P2SR_VULKAN_LAYER_UNDER_DXVK" ) == "1" ) {
			const std::uintptr_t dxvk = os::find_module( os::dxvk_module_name );
			if( !dxvk ) {
				vulkan_layer( ).set_boot_problem(
				    "in a game run as administrator the client's Vulkan layer needs Newer DXVK on" );
				vulkan_layer( ).start_probe( );
			} else if( !vulkan_layer( ).place_under( dxvk ) ) {
				vulkan_layer( ).set_boot_problem(
				    "the client's Vulkan layer couldn't be put under DXVK in a game run as administrator" );
				vulkan_layer( ).start_probe( );
			}
			return;
		}

		const std::uintptr_t core = os::module_containing( reinterpret_cast< const void* >( &VulkanLayer::negotiate ) );
		const std::string    path = core ? os::module_path( core ) : std::string{ };
		std::string          problem;
		if( path.empty( ) ||
		    !boot::install_vulkan_layer(
		        path, ( std::filesystem::u8path( m_client->user_data( ) ) / "vulkan" ).u8string( ), problem ) ) {
			vulkan_layer( ).set_boot_problem( "the client's Vulkan layer manifest couldn't be written" );
			vulkan_layer( ).start_probe( );
		}
	}

	// mat_vsync in a window: the game asks DXVK for immediate
	// presents in every window and never resets the device for mat_vsync
	// there, so the layer presents in FIFO while it is on.
	void GamePart::follow_window_vsync( void* client, const frame_event_t& ) {
		GamePart& self = static_cast< Client* >( client )->game( );
		if( !self.m_mat_vsync )
			self.m_mat_vsync = self.m_engine.find_variable( "mat_vsync" );
		const present_path_t path = self.m_render.present_path( );
		vulkan_layer( ).set_window_vsync( self.m_mat_vsync && path.m_known && path.m_windowed &&
		                                  self.m_mat_vsync->value_integer( ) != 0 );
	}

	void GamePart::install_latency_rows( ) {
		m_client->require(
		    m_latency_rows.add( m_client->config( ) ) &&
		        m_client->config( ).add_listener( &follow_latency_rows, m_client ) &&
		        m_client->events( ).add_listener< frame_event_t >( &offer_latency_rows, m_client ),
		    "NVIDIA Reflex and AMD Anti-Lag 2 rows couldn't be added: Low latency keeps the client's pacing" );
		choose_latency_path( );
	}

	// the layer runs the vendor path the rows ask for, where the game's
	// device has it; Low latency's pacing steps aside meanwhile
	// (fixes/latency/frame_limiter.h).
	void GamePart::choose_latency_path( ) noexcept {
		vulkan_layer( ).choose( m_latency_rows.chosen( m_client->config( ) ) );
		vulkan_layer( ).set_boost( m_latency_rows.boost( m_client->config( ) ) );
	}

	void GamePart::follow_latency_rows( void* client, setting_id_t setting ) {
		GamePart& self = static_cast< Client* >( client )->game( );
		if( self.m_latency_rows.owns( setting ) )
			self.choose_latency_path( );
	}

	// once the vendor path is known (the layer's device, which DXVK makes
	// at the first Present, or the probe's answer without the layer), or
	// 600 frames passed without either, only that vendor's row stays. it
	// changes once, on the game thread, where the settings screen reads it.
	void GamePart::offer_latency_rows( void* client, const frame_event_t& ) {
		GamePart& self = static_cast< Client* >( client )->game( );
		if( self.m_latency_offered )
			return;

		latency_path_t have = latency_path_t::client;
		if( !vulkan_layer( ).offered( have ) && ++self.m_latency_frames < 600 )
			return;

		self.m_latency_offered = true;
		self.m_latency_rows.offer( have );
		self.choose_latency_path( );
	}
}
