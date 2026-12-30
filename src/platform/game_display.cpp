#include "game_display.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "display.h"
#include "components.h"
#include "latency/frame_limiter.h"
#include "portal2_context.h"
#include "present_path.h"
#include "renderer_libraries.h"
#include "report.h"
#include "ui_backend.h"
#include "vulkan_layer.h"
#include "window.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <new>
#include <string>
#include <system_error>

namespace p2sr {
	GameDisplay::GameDisplay( ) : SelfAdding{ "display", stage_t::start } {
	}

	// -- in and out --

	void GameDisplay::install( ) {
		// a test's client runs without the game.
		if( &client( ) == &g_client )
			install_renderer_libraries( client( ) );

		// the UI draws through the game's D3D9 device once it exists. whether the renderer chain is right is only known
		// later, so the hook reports that itself.
		const std::string log = client( ).user_data( ) + "/logs/ui.log";

		client( ).require( m_render.install( Client::ui_folder( ).c_str( ), log.c_str( ) ),
		                   "UI unavailable: the render hook couldn't start" );

		// world drawing: the bridge projects its shapes into these lines every frame and the UI draws them.
		m_lines.reset( new( std::nothrow ) ScreenLines{ } );
		client( ).require( m_lines != nullptr, "world drawing unavailable: no memory for its lines" );

		UiBackend& backend = UiBackend::instance( );
		backend.set_screen_lines( m_lines.get( ) );

		game( ).set_screen_lines( m_lines.get( ) );
		game( ).set_scene_draw( member_callback< &UiBackend::draw_scene >, &backend );
		game( ).set_scene_backdrop( &m_render.scene_backdrop( ) );

		m_adjustments_tried = false;
		listen< &GameDisplay::on_frame >( );
	}

	void GameDisplay::remove( ) {
		// the display adjustments' passes run from the render hook, so they leave it first. after the game's own
		// shutdown they are out already.
		m_render.set_display( nullptr );
		m_adjustments.remove( );

		vulkan_layer( ).set_window_vsync( false );
		m_render.set_present_timing( nullptr );

		// it stops drawing and shuts RmlUi down.
		m_render.remove( );

		// at process exit the backend may be gone before the client.
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_screen_lines( nullptr );
	}

	// the UI draws from the engine's start-up (the boot screen), but takes the window's input only once the engine runs
	// frames: by then the engine's and the input system's window handlers are in, so the UI's goes over them.
	void GameDisplay::first_frame( ) {
		m_render.attach_input( );
	}

	// the client itself stops only after the game's main has returned. the connection to the X server is closed by then,
	// and a driver that ends the device after that can crash.
	void GameDisplay::leave_device( ) {
		m_handover.reset( );

		m_render.set_display( nullptr );
		m_adjustments.remove( );
		m_render.release_device( );
	}

	std::string GameDisplay::ui_problem( const char* document ) const {
		// can the UI draw at all?
		if( !m_render.installed( ) )
			return "the UI can't draw";

		// is its document next to the core?
		std::error_code             error;
		const std::filesystem::path path = std::filesystem::u8path( Client::ui_folder( ) ) / document;

		return std::filesystem::is_regular_file( path, error ) ? "" : std::string{ "ui/" } + document + " is missing";
	}

	// -- every frame --

	void GameDisplay::on_frame( const frame_event_t& ) {
		// what the screens said (clicks, keys, typing) is raised on the thread that presents, and runs here: first of
		// every frame, so the frame's other listeners already see what it did.
		UiBackend::instance( ).run_events( );

		if( !m_adjustments_tried )
			attach_adjustments( );

		follow_window( );
	}

	void GameDisplay::follow_window( ) {
		os::keep_window_place( UiBackend::instance( ).window( ) );

		// mat_vsync in a window: the game asks DXVK for immediate presents in every window and never resets the device
		// for mat_vsync there, so the layer presents in FIFO while it is on.
		if( !m_mat_vsync )
			m_mat_vsync = game( ).find_variable( "mat_vsync" );

		const present_path_t path      = m_render.present_path( );
		const bool           in_window = path.m_known && path.m_windowed;

		const bool vsync = m_mat_vsync && m_mat_vsync->GetInt( ) != 0;
		vulkan_layer( ).set_window_vsync( in_window && vsync );

		// the window may move to another display, so Low latency gets its rate again every now and then.
		if( vsync && ++m_frames % frames_per_look == 0 )
			get< FrameLimiter >( ).set_refresh_rate( os::refresh_rate( UiBackend::instance( ).window( ) ) );
	}

	// -- the display adjustments --

	void GameDisplay::attach_adjustments( ) {
		// their console part.
		if( !m_adjustments.installed( ) && !m_adjustments.install( game( ).cvar( ) ) ) {
			adjustments_failed( "display adjustments unavailable: the console or mat_monitorgamma and mat_viewportscale "
			                    "weren't found; Brightness, Render scale and Intensity do nothing under Vulkan" );
			return;
		}

		// the render hook finds the device on its own thread; until then, try again next frame.
		const render_state_t state = m_render.state( );

		if( state == render_state_t::waiting_for_modules || state == render_state_t::waiting_for_device )
			return;

		portal2_modules_t modules;
		modules.refresh( );

		if( state != render_state_t::drawing || !m_adjustments.attach( m_render.device( ), modules ) ) {
			adjustments_failed( "display adjustments unavailable: the D3D9 device's SetViewport couldn't be hooked; "
			                    "Brightness in a window, Render scale and Intensity do nothing" );
			return;
		}

		m_render.set_display( &m_adjustments );
		adjustments_known( &m_adjustments );

		client( ).require( m_adjustments.viewport_commit_found( ),
		                   "display adjustments: shaderapivk's zero-size viewport skip didn't match; with Render "
		                   "scale below 100% a hidden split-screen view may show" );
	}

	// they stay off, and the fixes go on without them.
	void GameDisplay::adjustments_failed( const char* why ) {
		client( ).require( false, why );
		adjustments_known( nullptr );
	}

	void GameDisplay::adjustments_known( DisplayHooks* display ) {
		m_adjustments_tried = true;

		if( !m_handover.display_known( display ) )
			return;

		// the other fixes are in already.
		client( ).components( ).install( stage_t::display );
		client( ).apply_enabled_state( );
	}

	void GameDisplay::fixes_are_in( ) {
		// Low latency's pacing and the driver's wait both follow the game's Presents.
		m_render.set_present_timing( &get< FrameLimiter >( ).present_timing( ) );

		if( m_handover.fixes_installed( ) )
			client( ).components( ).install( stage_t::display );
	}

	// -- what p2sr_status says --

	std::string GameDisplay::status( ) const {
		return adjustments_status( ) + "\n" + present_status( );
	}

	std::string GameDisplay::adjustments_status( ) const {
		if( !m_adjustments.available( ) )
			return m_adjustments.installed( ) ? "display: waiting for the renderer" : "display: off";

		// the gamma pass counts every final-frame pass (Brightness in a window, or Intensity). the commit patch is on
		// only while Render scale is below 100%.
		char line[ 256 ];
		std::snprintf( line, sizeof( line ),
		               "display: %s, gamma passes %llu, viewport passes %llu, viewport commit patch %s, p2sr_intensity %g",
		               m_adjustments.windowed( ) ? "windowed" : "exclusive fullscreen",
		               static_cast< unsigned long long >( m_adjustments.gamma_passes( ) ),
		               static_cast< unsigned long long >( m_adjustments.viewport_passes( ) ),
		               m_adjustments.viewport_commit_installed( ) ? "on" : "off", m_adjustments.intensity( ) );

		return line;
	}

	std::string GameDisplay::present_status( ) const {
		// is the game's window borderless?
		std::int32_t width{ };
		std::int32_t height{ };
		bool         windowed{ };
		bool         borderless{ };
		const bool   has_mode = game( ).video_mode( width, height, windowed, borderless );

		// the present path the game asked DXVK for; flip or composed is the driver's call, which only PresentMon sees.
		const present_path_t asked = m_render.present_path( );
		char                 path[ 160 ]{ };
		describe_present_path( asked, has_mode && borderless, path, sizeof( path ) );

		// what the Vulkan presents use, through the client's layer.
		const VulkanLayer& layer        = vulkan_layer( );
		const bool         vsync        = m_mat_vsync && m_mat_vsync->GetInt( ) != 0;
		const bool         window_vsync = asked.m_windowed && vsync;
		char               presented[ 160 ]{ };

		if( layer.display_problem( ) && !layer.loaded( ) )
			std::snprintf( presented, sizeof( presented ), "%s", layer.problem( ) );
		else
			describe_presented_mode( layer.presented_mode( ), window_vsync, layer.window_vsync_possible( ), presented,
			                         sizeof( presented ) );

		return std::string{ "present: " } + path + "; " + presented;
	}

	// -- what the demos say --

	void GameDisplay::report( Report& report ) const {
		m_adjustments.report( report );
		shader_request( ).report( report );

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
}
