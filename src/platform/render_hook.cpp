#include "render_hook.h"

#include "d3d9_util.h"
#include "frame_metrics.h"
#include "game_modules.h"
#include "linux_build.h"
#include "portal2_context.h"
#include "ui_backend.h"
#include "user_data.h"
#include "vulkan_layer.h"
#include "window.h"

#include <chrono>
#include <cstdarg>

namespace p2sr {
	RenderHook* RenderHook::m_instance{ };

	// they outlive remove( ): when another hook was installed on top of ours, our functions
	// stay in the chain and must keep forwarding.
	std::atomic< RenderHook::present_fn_t > RenderHook::m_original_present{ };
	std::atomic< RenderHook::reset_fn_t >   RenderHook::m_original_reset{ };

	namespace {
		// materialsystem picks the shader API; once that is loaded the choice is made, and
		// only shaderapivk over DXVK is a renderer we draw on.
		render_state_t check_renderer( const portal2_modules_t& modules ) {
			if( !modules.m_material_system )
				return render_state_t::waiting_for_modules;

			if( !modules.m_shader_api )
				return Module{ sdk::module_files::other_shader_api } ? render_state_t::wrong_renderer
				                                                     : render_state_t::waiting_for_modules;

			const bool dxvk = modules.m_dxvk_d3d9 && modules.m_dxvk_d3d9.export_function< void* >( "Direct3DCreate9" );
			return dxvk ? render_state_t::waiting_for_device : render_state_t::wrong_renderer;
		}
	}

	const char* render_state_text( render_state_t state ) noexcept {
		switch( state ) {
		case render_state_t::off:
			return "off";
		case render_state_t::waiting_for_modules:
			return "waiting for the renderer to load";
		case render_state_t::waiting_for_device:
			return "waiting for the D3D9 device";
		case render_state_t::drawing:
			return "drawing";
		case render_state_t::wrong_renderer:
			return "UI off: the game isn't on the -vulkan renderer (shaderapivk over DXVK)";
		case render_state_t::no_device:
			return "UI off: the D3D9 device couldn't be found on this OS or game version";
		case render_state_t::hook_failed:
			return "UI off: the device's Present couldn't be hooked";
		default:
			return "unknown";
		}
	}

	RenderHook::~RenderHook( ) {
		remove( );
	}

	bool RenderHook::install( const char* ui_folder, const char* log_file ) {
		if( m_installed )
			return true;

		if( m_instance || !ui_folder || !ui_folder[ 0 ] )
			return false;

		m_ui_folder = ui_folder;
		m_log_file  = log_file ? log_file : "";
		m_instance  = this;
		m_stop.store( false, std::memory_order_relaxed );
		set_state( render_state_t::waiting_for_modules );

		try {
			m_watcher = std::thread{ [ this ] { watch( ); } };
		} catch( ... ) {
			m_instance = nullptr;
			set_state( render_state_t::off );

			return false;
		}

		m_installed = true;
		return true;
	}

	void RenderHook::remove( ) {
		if( !m_installed )
			return;

		m_stop.store( true, std::memory_order_relaxed );
		if( m_watcher.joinable( ) )
			m_watcher.join( );

		m_Present.remove( );
		m_Reset.remove( );

		if( UiBackend::alive( ) )
			UiBackend::instance( ).detach( );

		if( m_instance == this )
			m_instance = nullptr;

		m_device.store( nullptr, std::memory_order_relaxed );
		m_scene_backdrop.set_device( nullptr );
		m_attached.store( false, std::memory_order_relaxed );
		set_state( render_state_t::off );
		m_installed = false;
	}

	void RenderHook::release_device( ) {
		// no device is looked for any more, and Present and Reset go straight through.
		m_stop.store( true, std::memory_order_relaxed );
		IDirect3DDevice9* const device = m_device.exchange( nullptr, std::memory_order_acq_rel );
		m_scene_backdrop.set_device( nullptr );

		// on Windows the device stays until the process ends, as after a level: the game's old DXVK crashes when it ends
		// a device whose pipelines are still being built (docs/re/renderer.md). the first attempt to attach has made
		// sure that DXVK stays loaded.
		const bool tried = m_attached.load( std::memory_order_relaxed ) || m_attach_failed.load( std::memory_order_relaxed );
		if( !os::linux_build && device && tried )
			device->AddRef( );

		if( UiBackend::alive( ) )
			UiBackend::instance( ).release_device( );
	}

	const char* RenderHook::problem( ) const noexcept {
		const render_state_t current = state( );
		if( current == render_state_t::wrong_renderer || current == render_state_t::no_device ||
		    current == render_state_t::hook_failed )
			return render_state_text( current );

		if( m_attach_failed.load( std::memory_order_relaxed ) )
			return "UI off: RmlUi couldn't start on the device";

		return nullptr;
	}

	void RenderHook::set_state( render_state_t state ) {
		m_state.store( state, std::memory_order_release );
		log( "%s", render_state_text( state ) );
	}

	void RenderHook::log( const char* format, ... ) {
		if( m_log_file.empty( ) )
			return;

		const std::string prefixed = std::string{ "[p2sr] render: " } + format;
		char              line[ 512 ]{ };
		std::va_list      arguments;
		va_start( arguments, format );
		const std::size_t length = os::format_log_line( line, sizeof( line ), prefixed.c_str( ), arguments );
		va_end( arguments );

		// the path is UTF-8; a user name may have any letter in it.
		const std::lock_guard lock{ m_log_mutex };
		os::append_file( m_log_file, line, length );
	}

	void RenderHook::watch( ) {
		using namespace std::chrono;

		const steady_clock::time_point give_up = steady_clock::now( ) + milliseconds{ module_give_up_ms };
		portal2_modules_t              modules;
		while( !m_stop.load( std::memory_order_relaxed ) ) {
			if( steady_clock::now( ) > give_up ) {
				set_state( state( ) == render_state_t::waiting_for_modules ? render_state_t::wrong_renderer
				                                                           : render_state_t::no_device );

				return;
			}

			modules.refresh( );
			const render_state_t found = look( modules );
			if( found != state( ) )
				set_state( found );

			if( found != render_state_t::waiting_for_modules && found != render_state_t::waiting_for_device )
				return;

			std::this_thread::sleep_for( milliseconds{ module_poll_ms } );
		}
	}

	// what the watcher finds now: a waiting state goes on, any other ends it.
	render_state_t RenderHook::look( const portal2_modules_t& modules ) {
		if( state( ) == render_state_t::waiting_for_modules ) {
			const render_state_t renderer = check_renderer( modules );
			if( renderer != render_state_t::waiting_for_device )
				return renderer;

			set_state( renderer );
		}

		// it is there as soon as the shader device initialises, long before
		// client.dll identifies the game, so the boot screen draws from the start.
		IDirect3DDevice9* device = find_dxvk_device( modules );
		if( !device )
			return render_state_t::waiting_for_device;

		return hook_device( device ) ? render_state_t::drawing : render_state_t::hook_failed;
	}

	bool RenderHook::hook_device( IDirect3DDevice9* device ) {
		D3DDEVICE_CREATION_PARAMETERS creation{ };
		if( SUCCEEDED( device->GetCreationParameters( &creation ) ) )
			m_window = reinterpret_cast< void* >( creation.hFocusWindow );

		read_back_buffer( device );

		// the parameters the game created the device with; every later
		// change comes through Reset.
		D3DPRESENT_PARAMETERS parameters{ };
		if( present_parameters( device, parameters ) )
			set_present_path( parameters );

		m_device.store( device, std::memory_order_release );
		m_scene_backdrop.set_device( device );

		// every device shares its class's vtable.
		void** reset   = sdk::d3d9::Reset.entry( device );
		void** present = sdk::d3d9::Present.entry( device );

		// the originals are published before the slots change, so a hooked
		// call can never find them unset.
		m_original_reset.store( reinterpret_cast< reset_fn_t >( *reset ), std::memory_order_release );
		m_original_present.store( reinterpret_cast< present_fn_t >( *present ), std::memory_order_release );

		if( !m_Reset.install( reset, reinterpret_cast< void* >( &Reset ) ) )
			return false;

		if( !m_Present.install( present, reinterpret_cast< void* >( &Present ) ) ) {
			m_Reset.remove( );
			return false;
		}

		return true;
	}

	void RenderHook::set_present_path( const D3DPRESENT_PARAMETERS& parameters ) noexcept {
		const present_path_t path = present_path_of( parameters );
		m_present_path.store( pack_present_path( path ), std::memory_order_relaxed );

		if( DisplayAdjustments* display = m_display.load( std::memory_order_acquire ) )
			display->set_windowed( path.m_windowed );
	}

	void RenderHook::read_back_buffer( IDirect3DDevice9* device ) noexcept {
		D3DSURFACE_DESC description{ };
		if( back_buffer_description( device, description ) ) {
			m_width.store( static_cast< std::int32_t >( description.Width ), std::memory_order_relaxed );
			m_height.store( static_cast< std::int32_t >( description.Height ), std::memory_order_relaxed );
		}
	}

	HRESULT __stdcall RenderHook::Present( IDirect3DDevice9* device, const RECT* source, const RECT* destination,
	                                       HWND window, const RGNDATA* dirty ) {
		RenderHook*        instance = m_instance;
		const present_fn_t original = m_original_present.load( std::memory_order_acquire );

		// a device we don't draw on, or after remove: straight through.
		if( !instance || device != instance->m_device.load( std::memory_order_acquire ) )
			return original( device, source, destination, window, dirty );

		// the frame trace: one relaxed load while it isn't recording.
		FrameMetrics* metrics = instance->m_metrics.load( std::memory_order_acquire );
		if( metrics && !metrics->collecting( ) )
			metrics = nullptr;

		const Qpc::tick_t         called   = metrics ? Qpc::now( ) : Qpc::tick_t{ };
		DisplayAdjustments* const display  = instance->m_display.load( std::memory_order_acquire );
		const bool                adjusted = instance->draw_over_frame( device, display );

		// Low latency's pacing: one relaxed load while it's off.
		PresentTimer timer;
		timer.begin( instance->m_timing.load( std::memory_order_acquire ) );

		// the frame this Present shows, for the frame trace and the vendor's path: the
		// Vulkan layer carries both to the Vulkan present DXVK makes later, on its own thread.
		const std::uint32_t traced = metrics ? metrics->present_frame( called ) : 0;
		const std::uint64_t frame  = vulkan_layer( ).present_begin( traced );
		const HRESULT       result = original( device, source, destination, window, dirty );
		vulkan_layer( ).present_end( frame );
		timer.end( );

		if( metrics )
			metrics->record_present( traced, called, Qpc::now( ) );

		if( adjusted )
			display->end_present( device );

		return result;
	}

	// what the client adds to a frame of the engine's. whether end_present
	// has to put the frame back after it was shown.
	bool RenderHook::draw_over_frame( IDirect3DDevice9* device, DisplayAdjustments* display ) {
		// a scaled view still pending is expanded under the UI.
		if( display )
			display->begin_present( device );

		// RmlUi starts on the presenting thread, the one that draws.
		if( attach( UiBackend::instance( ), m_input_ready.load( std::memory_order_acquire ) ) )
			draw_ui( display );

		if( m_load_presents.load( std::memory_order_relaxed ) )
			m_last_present_us.store( steady_us( ), std::memory_order_relaxed );

		// monitor gamma and p2sr_intensity, over the UI too.
		return display && display->draw_final_pass( device );
	}

	// RmlUi on the device, once; with with_input the window's input too, which the UI takes
	// only after the engine's own window handlers are in. on the presenting thread.
	bool RenderHook::attach( UiBackend& backend, bool with_input ) {
		const bool attached = m_attached.load( std::memory_order_relaxed );
		const bool complete = attached && ( !with_input || m_input_attached );
		if( complete || m_attach_failed.load( std::memory_order_relaxed ) )
			return attached;

		IDirect3DDevice9* device = m_device.load( std::memory_order_acquire );
		if( !backend.attach( device, with_input ? m_window : nullptr, m_ui_folder.c_str( ) ) ) {
			if( !attached )
				m_attach_failed.store( true, std::memory_order_relaxed );

			return attached;
		}

		m_input_attached = with_input;
		m_attached.store( true, std::memory_order_relaxed );

		return true;
	}

	void RenderHook::attach_input( ) noexcept {
		m_input_ready.store( true, std::memory_order_release );
	}

	// the UI's own viewports are never a game view the display adjustments
	// would scale.
	void RenderHook::draw_ui( DisplayAdjustments* display ) {
		if( display )
			display->set_ui_drawing( true );

		UiBackend::instance( ).frame( m_width.load( std::memory_order_relaxed ),
		                              m_height.load( std::memory_order_relaxed ) );

		if( display )
			display->set_ui_drawing( false );
	}

	void RenderHook::set_load_presents( bool enabled ) noexcept {
		m_last_present_us.store( steady_us( ), std::memory_order_relaxed );
		m_present_failed = false;

		if( enabled ) {
			m_ui_presents   = 0;
			m_ui_present_us = 0;
		}

		m_load_presents.store( enabled, std::memory_order_relaxed );
	}

	// the same work as a hooked Present. the engine presents from this very call
	// (UpdateProgressBar's repaint), so two threads never use the device at once.
	bool RenderHook::present_ui( std::int64_t min_interval_us ) {
		IDirect3DDevice9* device = m_device.load( std::memory_order_acquire );
		if( !m_load_presents.load( std::memory_order_relaxed ) || m_present_failed || !device )
			return false;

		// before the engine's first frame the UI may not be on the device yet.
		if( !attach( UiBackend::instance( ), false ) )
			return false;

		const std::int64_t now = steady_us( );
		if( now - m_last_present_us.load( std::memory_order_relaxed ) < min_interval_us )
			return false;

		DisplayAdjustments* display = m_display.load( std::memory_order_acquire );
		if( display )
			display->begin_present( device );

		draw_ui( display );
		const bool          adjusted = display && display->draw_final_pass( device );
		const present_fn_t  original = m_original_present.load( std::memory_order_acquire );
		const std::uint64_t frame    = vulkan_layer( ).present_begin( 0 );
		const HRESULT       result   = original( device, nullptr, nullptr, nullptr, nullptr );
		vulkan_layer( ).present_end( frame );
		const std::int64_t after = steady_us( );
		if( adjusted )
			display->end_present( device );

		m_last_present_us.store( after, std::memory_order_relaxed );
		++m_ui_presents;
		m_ui_present_us += after - now;

		// a lost device or anything else: the engine's own presents carry
		// the rest of this load, as before.
		if( FAILED( result ) ) {
			m_present_failed = true;
			log( "a loading screen present failed (0x%08lx); the engine's presents carry the rest of this load",
			     static_cast< unsigned long >( result ) );

			return false;
		}

		return true;
	}

	HRESULT __stdcall RenderHook::Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters ) {
		RenderHook*      instance = m_instance;
		const reset_fn_t original = m_original_reset.load( std::memory_order_acquire );
		if( !instance || device != instance->m_device.load( std::memory_order_acquire ) )
			return original( device, parameters );

		UiBackend::instance( ).device_lost( );
		instance->m_scene_backdrop.release( );

		if( DisplayAdjustments* display = instance->m_display.load( std::memory_order_acquire ) )
			display->before_reset( );

		// a switch into or out of exclusive fullscreen hooks or unhooks DXVK's own window
		// handler: the UI's input routing steps out for it and comes back first after.
		os::suspend_window_input( );
		const HRESULT result = original( device, parameters );
		os::resume_window_input( );
		instance->reset_done( result, parameters );

		return result;
	}

	// a reset is rare (video mode changes), so it is logged.
	void RenderHook::reset_done( HRESULT result, const D3DPRESENT_PARAMETERS* parameters ) {
		if( FAILED( result ) ) {
			log( "device reset failed (0x%08lx)", static_cast< unsigned long >( result ) );
			return;
		}

		read_back_buffer( m_device.load( std::memory_order_acquire ) );

		if( parameters )
			set_present_path( *parameters );

		log( "device reset, back buffer %dx%d", m_width.load( std::memory_order_relaxed ),
		     m_height.load( std::memory_order_relaxed ) );
	}
}
