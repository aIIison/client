#pragma once

#include "client.h"
#include "game_display.h"
#include "screen_lines.h"

#include "../private_member.h"

#include <atomic>
#include <cstdint>
#include <memory>

namespace p2sr::tests {
	// -- what the picture's hook keeps to itself --

	using present_fn_t = decltype( sdk::d3d9::Present )::function_fn_t;

	inline bool RenderHook::* g_hook_installed{ };
	inline std::atomic_bool RenderHook::* g_hook_attached{ };
	inline std::atomic< render_state_t > RenderHook::* g_hook_state{ };
	inline std::atomic< IDirect3DDevice9* > RenderHook::* g_hook_device{ };
	inline std::atomic< std::uint32_t > RenderHook::* g_hook_pictures{ };
	inline std::atomic< present_fn_t >*               g_hook_present{ };
	inline std::unique_ptr< ScreenLines > GameDisplay::* g_lines{ };

	template struct private_member_t< g_hook_installed, &RenderHook::m_installed >;
	template struct private_member_t< g_hook_attached, &RenderHook::m_attached >;
	template struct private_member_t< g_hook_state, &RenderHook::m_state >;
	template struct private_member_t< g_hook_device, &RenderHook::m_device >;
	template struct private_member_t< g_hook_pictures, &RenderHook::m_pictures >;
	template struct private_member_t< g_hook_present, &RenderHook::m_original_present >;
	template struct private_member_t< g_lines, &GameDisplay::m_lines >;

	// a client's picture, for programs without the game's. while it is there the client's screens go in, and what it draws
	// into the world has its lines.
	class FakeDisplay {
	public:
		~FakeDisplay( ) {
			m_render.*g_hook_installed = false;
		}

		explicit FakeDisplay( const Client& client ) : m_render{ client.get< GameDisplay >( ).render( ) } {
			m_render.*g_hook_installed            = true;
			client.get< GameDisplay >( ).*g_lines = std::make_unique< ScreenLines >( );
		}

		FakeDisplay( const FakeDisplay& )            = delete;
		FakeDisplay& operator=( const FakeDisplay& ) = delete;

		// a device that shows nothing: what presents by itself does so (RenderHook::load_presents counts it), and the
		// game's pictures count.
		void add_device( ) {
			*g_hook_present           = &present;
			m_render.*g_hook_device   = reinterpret_cast< IDirect3DDevice9* >( this );
			m_render.*g_hook_attached = true;
			m_render.*g_hook_state    = render_state_t::drawing;
		}

		// the game shows that many pictures.
		void show_pictures( std::uint32_t count ) {
			m_render.*g_hook_pictures += count;
		}

	private:
		static HRESULT __stdcall present( IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA* ) {
			return 0;
		}

		RenderHook& m_render;
	};
}
