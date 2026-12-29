#include "game_part.h"

#include "bundled_dxvk.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "os.h"
#include "report.h"
#include "run/run_mode.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "user_data.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"
#include "window.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

// what the game draws through: the UI's render hook, the display adjustments, the bundled DXVK, the client's
// Vulkan layer and the latency rows.
namespace p2sr {

	namespace {
		// what the game's screens said (clicks, keys, typing).
		void run_ui_events( void*, const frame_event_t& ) {
			UiBackend::instance( ).run_events( );
		}

		// the layer stays out of this start: p2sr_status says why, and the probe finds the vendor's latency path
		// without it.
		void leave_layer_out( const char* why ) {
			vulkan_layer( ).set_boot_problem( why );
			vulkan_layer( ).start_probe( );
		}

		// under the bundled DXVK, loaded just before, where the loader ignores its environment.
		void place_layer_under_dxvk( ) {
			const std::uintptr_t dxvk = os::find_module( os::dxvk_module_name );

			if( !dxvk || !vulkan_layer( ).place_under( dxvk ) )
				leave_layer_out(
				    "the client's Vulkan layer couldn't be put under DXVK in a game run as administrator" );
		}
	}

	// -- the UI and the display adjustments --

	void GamePart::install_display( ) {
		Events& events = m_client->events( );

		// the UI draws through the game's D3D9 device once it exists; the documents live next to the core in ui/.
		// whether the renderer chain is right is only known later, so the hook reports that itself.
		const std::filesystem::path user_data = std::filesystem::u8path( m_client->user_data( ) );
		const std::string           ui_log    = ( user_data / "logs" / "ui.log" ).u8string( );

		m_client->require( m_render.install( m_client->ui_folder( ).c_str( ), ui_log.c_str( ) ),
		                   "UI unavailable: the render hook couldn't start" );

		// the screens' events (clicks, keys, typing) are raised where the UI takes input, on the thread that
		// presents, and run here on the game thread: first of every frame, so the frame's other listeners already
		// see what they did.
		m_client->require( events.add_listener< frame_event_t >( &run_ui_events, m_client ),
		                   "the screens don't answer: no room for the UI's frame listener" );

		// the UI draws from the engine's start-up (the boot screen), but takes the window's input only once the
		// engine runs frames: by then the engine's and the input system's window handlers are in, so the UI's
		// goes over them as it always has.
		m_client->require( events.add_listener< frame_event_t >( game_callback< &GamePart::attach_input >, m_client ),
		                   "the screens take no input: no room for the UI's input listener" );

		// the display adjustments join the render hook once it draws. the first frame comes before the fixes'
		// (KeptOptions::restore runs p2sr_intensity, which this registers).
		m_client->require( events.add_listener< frame_event_t >( game_callback< &GamePart::attach_display >, m_client ),
		                   "display adjustments unavailable: no room for their frame listener" );

		m_client->require( events.add_listener< client_shutdown_event_t >( game_callback< &GamePart::game_quits >, m_client ),
		                   "a quit can crash: no room for the listener that leaves the graphics device" );
	}

	// the first frame, once.
	void GamePart::attach_input( const frame_event_t& ) {
		m_client->events( ).remove_listener< frame_event_t >( game_callback< &GamePart::attach_input >, m_client );
		m_render.attach_input( );
	}

	void GamePart::attach_display( const frame_event_t& ) {
		// their console part, on the first frame.
		if( !m_display.installed( ) && !m_display.install( m_engine.cvar( ) ) ) {
			stop_attaching_display( );
			display_failed( "display adjustments unavailable: the console or mat_monitorgamma and mat_viewportscale "
			                "weren't found; Brightness, Render scale and Intensity do nothing under Vulkan" );
			return;
		}

		// the render hook finds the device on its own thread; until then, try again next frame.
		const render_state_t state = m_render.state( );

		if( state == render_state_t::waiting_for_modules || state == render_state_t::waiting_for_device )
			return;

		// their device hooks, tried once.
		stop_attaching_display( );

		portal2_modules_t modules;
		modules.refresh( );

		if( state != render_state_t::drawing || !m_display.attach( m_render.device( ), modules ) ) {
			display_failed( "display adjustments unavailable: the D3D9 device's SetViewport couldn't be hooked; "
			                "Brightness in a window, Render scale and Intensity do nothing" );
			return;
		}

		m_render.set_display( &m_display );

		display_known( &m_display );

		if( m_display.viewport_commit_found( ) )
			return;

		m_client->require( false,
		                   "display adjustments: shaderapivk's zero-size viewport skip didn't match; with Render "
		                   "scale below 100% a hidden split-screen view may show" );
	}

	void GamePart::stop_attaching_display( ) {
		m_client->events( ).remove_listener< frame_event_t >( game_callback< &GamePart::attach_display >, m_client );
	}

	// they stay off, and the fixes go on without them.
	void GamePart::display_failed( const char* why ) {
		m_client->require( false, why );
		display_known( nullptr );
	}

	void GamePart::display_known( DisplayHooks* display ) {
		if( !m_display_handover.display_known( display ) )
			return;

		// the other fixes are in already.
		m_client->components( ).install( stage_t::display );
		m_client->apply_enabled_state( );
	}

	// the client itself stops only after the game's main has returned. the connection to the X server is closed by then,
	// and a driver that ends the device after that can crash.
	void GamePart::game_quits( const client_shutdown_event_t& ) {
		m_client->components( ).remove( stage_t::display );
		m_display_handover.reset( );

		m_render.set_display( nullptr );
		m_display.remove( );
		m_render.release_device( );

		// the modules these patch are still loaded.
		m_client->components( ).remove( stage_t::first_frame );
	}

	// -- the bundled DXVK --

	// it loads now or not at all: the engine, and the game's own DXVK with it, loads after the client starts. without
	// ours the game draws through its own, and p2sr_status says why.
	void GamePart::install_bundled_dxvk( ) {
		std::string problem;
		const bool  loaded = boot::load_bundled_dxvk( Client::core_folder( ), problem );

		m_client->require( loaded, ( "the game draws through its own, slower DXVK: " + problem ).c_str( ) );
	}

	// -- the client's Vulkan layer --

	// it goes in now or not at all: the renderer makes its Vulkan instance once, at the engine's start. it loads in
	// every game, as a window's vsync and the display times need it, and it measured free (docs/performance.md).
	void GamePart::install_vulkan_layer( ) {
		// development: the cost measure, or a driver that minds it.
		if( os::environment_variable( "P2SR_NO_VULKAN_LAYER" ) == "1" ) {
			leave_layer_out( "the client's Vulkan layer is off for this start (P2SR_NO_VULKAN_LAYER)" );
			return;
		}

		// where the loader ignores its environment (a game run as administrator), it goes straight under DXVK
		// instead: only one of the two ways, so it never loads twice. P2SR_VULKAN_LAYER_UNDER_DXVK=1 takes that
		// way in any game (tests).
		if( os::loader_ignores_environment( ) || os::environment_variable( "P2SR_VULKAN_LAYER_UNDER_DXVK" ) == "1" ) {
			place_layer_under_dxvk( );
			return;
		}

		// the loader's environment: a manifest in the user data folder names the core library.
		const std::uintptr_t        core   = os::module_containing( reinterpret_cast< const void* >( &VulkanLayer::negotiate ) );
		const std::string           path   = core ? os::module_path( core ) : std::string{ };
		const std::filesystem::path folder = std::filesystem::u8path( m_client->user_data( ) ) / "vulkan";
		std::string                 problem;

		if( path.empty( ) || !boot::install_vulkan_layer( path, folder.u8string( ), problem ) )
			leave_layer_out( "the client's Vulkan layer manifest couldn't be written" );
	}

	void GamePart::report( Report& report ) const {
		m_engine.report( report );
		m_display.report( report );

		// what presents wait for: in a window the client's Vulkan layer decides, not the game's device.
		const present_path_t path     = m_render.present_path( );
		const VulkanLayer&   layer    = vulkan_layer( );
		const bool           vsync    = m_mat_vsync && m_mat_vsync->GetInt( ) != 0;
		const char* const    display  = path.m_windowed ? "window" : "fullscreen";
		const bool           replaces = path.m_windowed && vsync && layer.window_vsync_possible( );

		report.state( "window_vsync", path.m_known ? display : "unknown" );
		report.value( "width", path.m_width );
		report.value( "height", path.m_height );
		report.value( "mat_vsync", vsync );
		report.value( "client_waits", replaces );
		report.value( "present_mode", layer.presented_mode( ) );
	}

	void GamePart::follow_window( const frame_event_t& ) {
		os::keep_window_place( UiBackend::instance( ).window( ) );

		// mat_vsync in a window: the game asks DXVK for immediate presents in every window and never resets the device
		// for mat_vsync there, so the layer presents in FIFO while it is on.
		if( !m_mat_vsync )
			m_mat_vsync = m_engine.find_variable( "mat_vsync" );

		const present_path_t path      = m_render.present_path( );
		const bool           in_window = path.m_known && path.m_windowed;

		vulkan_layer( ).set_window_vsync( m_mat_vsync && in_window && m_mat_vsync->GetInt( ) != 0 );
	}

	// -- NVIDIA Reflex and AMD Anti-Lag 2 --

	// the vendor's extensions go on the game's device wherever the GPU has them, so the rows switch live.
	void GamePart::install_latency_rows( ) {
		Config& config = m_client->config( );

		const bool added = m_latency_rows.add( config ) &&
		                   config.add_listener( game_callback< &GamePart::follow_latency_rows >, m_client ) &&
		                   m_client->events( ).add_listener< frame_event_t >(
		                       game_callback< &GamePart::offer_latency_rows >, m_client );

		m_client->require(
		    added, "NVIDIA Reflex and AMD Anti-Lag 2 rows couldn't be added: Low latency keeps the client's pacing" );

		choose_latency_path( );
	}

	// the layer runs the vendor path the rows ask for, where the game's device has it; Low latency's pacing steps
	// aside meanwhile (fixes/latency/frame_limiter.h).
	void GamePart::choose_latency_path( ) noexcept {
		vulkan_layer( ).choose( m_latency_rows.chosen( m_client->config( ) ) );
		vulkan_layer( ).set_boost( m_latency_rows.boost( m_client->config( ) ) );
	}

	void GamePart::follow_latency_rows( setting_id_t setting ) {
		if( m_latency_rows.owns( setting ) )
			choose_latency_path( );
	}

	// only the row of the GPU's vendor stays. it changes once, on the game thread, where the settings screen reads it.
	void GamePart::offer_latency_rows( const frame_event_t& ) {
		if( m_latency_offered )
			return;

		// is the vendor path known? from the layer's device, which DXVK makes at the first Present, or from the
		// probe without the layer. after a while the wait is over: neither row stays.
		constexpr std::uint32_t wait_frames{ 600 };
		latency_path_t          have = latency_path_t::client;

		if( !vulkan_layer( ).offered( have ) && ++m_latency_frames < wait_frames )
			return;

		m_latency_offered = true;
		m_latency_rows.offer( have );
		choose_latency_path( );
	}
}
