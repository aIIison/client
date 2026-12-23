#include "render_hook.h"

#include "engine_signatures.h"
#include "frame_metrics.h"
#include "game_profile.h"
#include "platform_signatures.h"
#include "portal2_context.h"
#include "ui_backend.h"
#include "user_data.h"
#include "vmt.h"
#include "vulkan_layer.h"
#include "window.h"

#include <chrono>
#include <cstdarg>

namespace p2sr {
	RenderHook* RenderHook::m_instance{ };

	// the hooked functions' originals. they outlive remove( ): if another
	// hook was installed on top of ours, our functions stay in the chain and
	// must keep forwarding.
	std::atomic< RenderHook::present_fn_t > RenderHook::m_original_present{ };
	std::atomic< RenderHook::reset_fn_t >   RenderHook::m_original_reset{ };

	namespace {
		// the D3D9 vtable slots (docs/re/renderer.md, the same on both OSes).
		constexpr std::size_t reset_slot{ 16 };
		constexpr std::size_t present_slot{ 17 };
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

		m_present.remove( );
		m_reset.remove( );

		if( UiBackend::alive( ) )
			UiBackend::instance( ).detach( );

		if( m_instance == this )
			m_instance = nullptr;

		m_device.store( nullptr, std::memory_order_relaxed );
		m_attached.store( false, std::memory_order_relaxed );
		set_state( render_state_t::off );
		m_installed = false;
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
		const game::platform_signatures_t& names = game::portal2_platform_signatures( );
		const auto                         start = std::chrono::steady_clock::now( );
		portal2_modules_t                  modules;

		// without the renderer's module names for this OS there is nothing to
		// wait for; the values are in docs/re/renderer.md.
		if( !game::portal2_engine_signatures( ).shader_api_module ) {
			set_state( render_state_t::no_device );
			return;
		}

		while( !m_stop.load( std::memory_order_relaxed ) ) {
			if( std::chrono::steady_clock::now( ) - start > std::chrono::milliseconds{ give_up_after_ms } ) {
				set_state( state( ) == render_state_t::waiting_for_modules ? render_state_t::wrong_renderer
				                                                           : render_state_t::no_device );

				return;
			}

			modules.refresh( );
			const render_state_t current = state( );
			if( current == render_state_t::waiting_for_modules ) {
				// materialsystem picks the shader API; once it is loaded the
				// choice is made, and anything but shaderapivk over DXVK is not
				// a renderer we draw on.
				if( !modules.m_material_system || !modules.m_shader_api ) {
					if( modules.m_material_system && names.other_shader_api_module &&
					    Module{ names.other_shader_api_module } ) {
						set_state( render_state_t::wrong_renderer );
						return;
					}

					std::this_thread::sleep_for( std::chrono::milliseconds{ poll_interval_ms } );
					continue;
				}

				if( !modules.m_dxvk_d3d9 || !modules.m_dxvk_d3d9.export_function< void* >( "Direct3DCreate9" ) ) {
					set_state( render_state_t::wrong_renderer );
					return;
				}

				set_state( render_state_t::waiting_for_device );
			}

			// the device is found as soon as the shader device initialises (its
			// global is null before), long before client.dll identifies the
			// game, so the boot screen draws from the engine's start-up.
			// the time limit above ends the wait.
			if( !game::portal2_engine_signatures( ).dxvk_device ) {
				set_state( render_state_t::no_device );
				return;
			}

			IDirect3DDevice9* device = find_dxvk_device( modules );
			if( !device ) {
				std::this_thread::sleep_for( std::chrono::milliseconds{ poll_interval_ms } );
				continue;
			}

			set_state( hook_device( device ) ? render_state_t::drawing : render_state_t::hook_failed );
			return;
		}
	}

	bool RenderHook::hook_device( IDirect3DDevice9* device ) {
		D3DDEVICE_CREATION_PARAMETERS creation{ };
		if( SUCCEEDED( device->GetCreationParameters( &creation ) ) )
			m_window = reinterpret_cast< void* >( creation.hFocusWindow );

		read_back_buffer( device );

		// the parameters the game created the device with; every later
		// change comes through Reset.
		com_ptr< IDirect3DSwapChain9 > swap_chain;
		D3DPRESENT_PARAMETERS          parameters{ };

		if( SUCCEEDED( device->GetSwapChain( 0, swap_chain.put( ) ) ) && swap_chain &&
		    SUCCEEDED( swap_chain->GetPresentParameters( &parameters ) ) )
			m_present_path.store( pack_present_path( present_path_of( parameters ) ), std::memory_order_relaxed );

		m_device.store( device, std::memory_order_release );

		// every device shares its class's vtable; Present and Reset are
		// slots 17 and 16 (docs/re/renderer.md).
		void** reset   = vmt_slot( device, reset_slot );
		void** present = vmt_slot( device, present_slot );

		// the originals are published before the slots change, so a hooked
		// call can never find them unset.
		m_original_reset.store( reinterpret_cast< reset_fn_t >( *reset ), std::memory_order_release );
		m_original_present.store( reinterpret_cast< present_fn_t >( *present ), std::memory_order_release );

		if( !m_reset.install( reset, reinterpret_cast< void* >( &Reset ) ) )
			return false;

		if( !m_present.install( present, reinterpret_cast< void* >( &Present ) ) ) {
			m_reset.remove( );
			return false;
		}

		return true;
	}

	void RenderHook::read_back_buffer( IDirect3DDevice9* device ) noexcept {
		com_ptr< IDirect3DSurface9 > back_buffer;
		D3DSURFACE_DESC              description{ };

		if( SUCCEEDED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) &&
		    SUCCEEDED( back_buffer->GetDesc( &description ) ) ) {
			m_width.store( static_cast< std::int32_t >( description.Width ), std::memory_order_relaxed );
			m_height.store( static_cast< std::int32_t >( description.Height ), std::memory_order_relaxed );
		}
	}

	HRESULT P2SR_STDCALL RenderHook::Present( IDirect3DDevice9* device, const RECT* source, const RECT* destination,
	                                          HWND window, const RGNDATA* dirty ) {
		RenderHook*         instance = m_instance;
		DisplayAdjustments* display  = nullptr;
		FrameMetrics*       metrics  = nullptr;
		Qpc::tick_t         called{ };
		PresentTimer        timer;
		bool                adjusted = false;

		const bool own = instance && device == instance->m_device.load( std::memory_order_acquire );
		if( own ) {
			// the frame trace: one relaxed load while it isn't recording.
			metrics = instance->m_metrics.load( std::memory_order_acquire );
			if( metrics && metrics->collecting( ) )
				called = Qpc::now( );
			else
				metrics = nullptr;

			UiBackend& backend = UiBackend::instance( );

			// a scaled view still pending is expanded under the UI.
			display = instance->m_display.load( std::memory_order_acquire );
			if( display )
				display->begin_present( device );

			// RmlUi starts on the presenting thread, the one that draws, and
			// takes the window's input at the first present once the engine
			// runs frames (attach_input).
			if( instance->attach( backend, instance->m_input_ready.load( std::memory_order_acquire ) ) )
				instance->draw_ui( display );

			if( instance->m_load_presents.load( std::memory_order_relaxed ) )
				instance->m_last_present_us.store( steady_us( ), std::memory_order_relaxed );

			// monitor gamma and r_intensity, over the UI too.
			adjusted = display && display->draw_final_pass( device );

			// Low latency's pacing: one relaxed load while it's off.
			timer.begin( instance->m_timing.load( std::memory_order_acquire ) );
		}

		// the frame this Present shows, for the frame trace and the vendor's
		// path: the client's Vulkan layer carries both to the
		// Vulkan present, which DXVK makes later on its own thread.
		const std::uint32_t traced = metrics ? metrics->present_frame( called ) : 0;
		const std::uint64_t frame  = own ? vulkan_layer( ).present_begin( traced ) : 0;

		// a device we don't draw on, or after remove: straight through.
		const HRESULT result = m_original_present.load( std::memory_order_acquire )( device, source, destination,
		                                                                             window, dirty );

		if( own )
			vulkan_layer( ).present_end( frame );

		timer.end( );

		if( metrics )
			metrics->record_present( traced, called, Qpc::now( ) );

		if( adjusted )
			display->end_present( device, adjusted );

		return result;
	}

	// RmlUi on the device, once; with with_input the window's input too,
	// which the UI takes only after the engine's own window handlers are in.
	// on the presenting thread.
	bool RenderHook::attach( UiBackend& backend, bool with_input ) {
		const bool attached = m_attached.load( std::memory_order_relaxed );
		if( m_attach_failed.load( std::memory_order_relaxed ) || ( attached && ( !with_input || m_input_attached ) ) )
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

	// the same work as a hooked Present, on the game thread inside the load:
	// the UI on the back buffer, then the device's own Present. the engine
	// presents from this very call (UpdateProgressBar's repaint), so the
	// device is never used by two threads at once (docs/re/loading_thread.md).
	bool RenderHook::present_ui( std::int64_t min_interval_us ) {
		IDirect3DDevice9* device = m_device.load( std::memory_order_acquire );
		if( !m_load_presents.load( std::memory_order_relaxed ) || m_present_failed || !device )
			return false;

		// before the engine's first frame the UI may not be on the device
		// yet; it starts here without the window's input.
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
		const std::uint64_t frame    = vulkan_layer( ).present_begin( 0 );
		const HRESULT result = m_original_present.load( std::memory_order_acquire )( device, nullptr, nullptr, nullptr,
		                                                                             nullptr );
		vulkan_layer( ).present_end( frame );
		const std::int64_t after = steady_us( );

		if( adjusted )
			display->end_present( device, adjusted );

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

	HRESULT P2SR_STDCALL RenderHook::Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters ) {
		RenderHook* instance = m_instance;
		const bool  ours     = instance && device == instance->m_device.load( std::memory_order_acquire );
		if( ours ) {
			UiBackend::instance( ).device_lost( );

			if( DisplayAdjustments* display = instance->m_display.load( std::memory_order_acquire ) )
				display->before_reset( parameters );

			// a switch into or out of exclusive fullscreen hooks or unhooks
			// DXVK's own window handler; the UI's input routing steps out
			// for it and comes back first after, whatever DXVK did.
			os::suspend_window_input( );
		}

		const HRESULT result = m_original_reset.load( std::memory_order_acquire )( device, parameters );

		if( ours ) {
			os::resume_window_input( );

			// a reset is rare (video mode changes), so it is logged.
			if( SUCCEEDED( result ) ) {
				instance->read_back_buffer( device );

				if( parameters )
					instance->m_present_path.store( pack_present_path( present_path_of( *parameters ) ),
					                                std::memory_order_relaxed );

				instance->log( "device reset, back buffer %dx%d", instance->m_width.load( std::memory_order_relaxed ),
				               instance->m_height.load( std::memory_order_relaxed ) );
			}
			else {
				instance->log( "device reset failed (0x%08lx)", static_cast< unsigned long >( result ) );
			}
		}

		return result;
	}
}
