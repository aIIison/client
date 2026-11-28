#include "render_hook.h"

#include "clock.h"
#include "engine_signatures.h"
#include "game_profile.h"
#include "platform_signatures.h"
#include "portal2_context.h"
#include "ui_backend.h"
#include "user_data.h"
#include "vmt.h"

#include <chrono>
#include <cstdio>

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
			m_watcher = std::thread{ [ this ] {
				watch( );
			} };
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
		if( current == render_state_t::wrong_renderer || current == render_state_t::no_device || current == render_state_t::hook_failed )
			return render_state_text( current );
		if( m_attach_failed.load( std::memory_order_relaxed ) )
			return "UI off: RmlUi couldn't start on the device";

		return nullptr;
	}

	void RenderHook::set_state( render_state_t state ) {
		m_state.store( state, std::memory_order_release );
		log( render_state_text( state ) );
	}

	void RenderHook::log( const char* text ) {
		if( m_log_file.empty( ) )
			return;

		// the path is UTF-8; a user name may have any letter in it.
		const std::string     line = std::to_string( unix_time( ) ) + " [p2sr] render: " + ( text ? text : "" ) + "\n";
		const std::lock_guard lock{ m_log_mutex };
		os::append_file( m_log_file, line.data( ), line.size( ) );
	}

	void RenderHook::watch( ) {
		const game::platform_signatures_t& names = game::portal2_platform_signatures( );
		const auto                         start = std::chrono::steady_clock::now( );
		portal2_modules_t                  modules;

		// without the renderer's module names for this OS there is nothing to
		// wait for. On Linux they arrive with the engine's Linux signatures
		// (#8); the values are in docs/re/renderer.md.
		if( !game::portal2_engine_signatures( ).shader_api_module ) {
			set_state( render_state_t::no_device );
			return;
		}

		while( !m_stop.load( std::memory_order_relaxed ) ) {
			if( std::chrono::steady_clock::now( ) - start > std::chrono::milliseconds{ give_up_after_ms } ) {
				set_state( state( ) == render_state_t::waiting_for_modules ? render_state_t::wrong_renderer : render_state_t::no_device );
				return;
			}

			modules.refresh( );
			const render_state_t current = state( );
			if( current == render_state_t::waiting_for_modules ) {
				// materialsystem picks the shader API; once it is loaded the
				// choice is made, and anything but shaderapivk over DXVK is not
				// a renderer we draw on.
				if( !modules.m_material_system || !modules.m_shader_api ) {
					if( modules.m_material_system && names.other_shader_api_module && Module{ names.other_shader_api_module } ) {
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

			// the game profile needs client.dll, which loads after the shader
			// API; until then, and until the shader device initialises (its
			// global is null before), keep looking. the time limit above ends it.
			if( !game::active( ) && !game::detect( modules ) ) {
				std::this_thread::sleep_for( std::chrono::milliseconds{ poll_interval_ms } );
				continue;
			}
			if( !game::active( )->engine->dxvk_device ) {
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
		if( SUCCEEDED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) && SUCCEEDED( back_buffer->GetDesc( &description ) ) ) {
			m_width.store( static_cast< std::int32_t >( description.Width ), std::memory_order_relaxed );
			m_height.store( static_cast< std::int32_t >( description.Height ), std::memory_order_relaxed );
		}
	}

	HRESULT P2SR_STDCALL RenderHook::Present( IDirect3DDevice9* device, const RECT* source, const RECT* destination, HWND window, const RGNDATA* dirty ) {
		RenderHook* instance = m_instance;
		if( instance && device == instance->m_device.load( std::memory_order_acquire ) ) {
			const auto begin   = std::chrono::steady_clock::now( );
			UiBackend& backend = UiBackend::instance( );

			// RmlUi starts on the presenting thread, the one that draws.
			if( !instance->m_attached.load( std::memory_order_relaxed ) && !instance->m_attach_failed.load( std::memory_order_relaxed ) ) {
				if( backend.attach( device, instance->m_window, instance->m_ui_folder.c_str( ) ) )
					instance->m_attached.store( true, std::memory_order_relaxed );
				else
					instance->m_attach_failed.store( true, std::memory_order_relaxed );
			}
			if( instance->m_attached.load( std::memory_order_relaxed ) )
				backend.frame( instance->m_width.load( std::memory_order_relaxed ), instance->m_height.load( std::memory_order_relaxed ) );

			const auto elapsed = std::chrono::duration_cast< std::chrono::microseconds >( std::chrono::steady_clock::now( ) - begin ).count( );
			instance->m_frame_cost_us.store( static_cast< std::uint32_t >( elapsed ), std::memory_order_relaxed );
		}

		// a device we don't draw on, or after remove: straight through.
		return m_original_present.load( std::memory_order_acquire )( device, source, destination, window, dirty );
	}

	HRESULT P2SR_STDCALL RenderHook::Reset( IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters ) {
		RenderHook* instance = m_instance;
		const bool  ours     = instance && device == instance->m_device.load( std::memory_order_acquire );
		if( ours )
			UiBackend::instance( ).device_lost( );

		const HRESULT result = m_original_reset.load( std::memory_order_acquire )( device, parameters );
		if( ours ) {
			// a reset is rare (video mode changes), so it is logged.
			char text[ 96 ];
			if( SUCCEEDED( result ) ) {
				instance->read_back_buffer( device );
				std::snprintf( text, sizeof( text ), "device reset, back buffer %dx%d", instance->m_width.load( std::memory_order_relaxed ), instance->m_height.load( std::memory_order_relaxed ) );
			} else {
				std::snprintf( text, sizeof( text ), "device reset failed (0x%08lx)", static_cast< unsigned long >( result ) );
			}
			instance->log( text );
		}

		return result;
	}
}
