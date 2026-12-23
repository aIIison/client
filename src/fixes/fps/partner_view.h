#pragma once

#include "console_commands.h"
#include "d3d9_util.h"
#include "display_hooks.h"
#include "abi.h"
#include "hook.h"
#include "interfaces/view.h"
#include "portal2_context.h"
#include "qpc.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// partner_view_fps: renders the co-op partner's view at most N times per second and redraws the last picture in
	// between (docs/performance.md, "Partner view cap").
	//
	// the view may be a held +remote_view or the other half of a local split screen; the engine runs a complete second
	// RenderView for it every frame. the view being controlled always renders.
	class PartnerView {
	public:
		~PartnerView( );

		PartnerView( )                               = default;
		PartnerView( const PartnerView& )            = delete;
		PartnerView& operator=( const PartnerView& ) = delete;

		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces,
		              const ConsoleCommandRegistry& commands, IDirect3DDevice9* device, DisplayHooks* display );
		void remove( );

		bool available( ) const noexcept {
			return m_render_view.installed( );
		}

		// picture reuse also needs the call queue and the device copy path.
		bool reuse_available( ) const noexcept {
			return available( ) && m_device && m_reuse_supported;
		}

		// how often the partner's view renders for real; 0 renders it every frame.
		void set_max_fps( int fps ) noexcept;

		// forgets the last picture, so the next partner frame renders for real.
		void invalidate( ) noexcept {
			m_picture_rect_valid = false;
		}

		std::uint64_t rendered_count( ) const noexcept {
			return m_rendered.load( std::memory_order_relaxed );
		}

		std::uint64_t reused_count( ) const noexcept {
			return m_reused.load( std::memory_order_relaxed );
		}

		// saves or redraws the picture; run in render-thread order by a queued device call.
		void run_device_call( bool save, const RECT& rect );

	private:
		using render_view_fn_t = void( P2SR_THISCALL* )( sdk::CViewRender*, const sdk::CViewSetup*, const void*, int,
		                                                 int );

		static void P2SR_THISCALL_HOOK RenderView( sdk::CViewRender* self P2SR_EDX, const sdk::CViewSetup* view,
		                                           const void* hud_view, int clear_flags, int what_to_draw );

		// which split-screen slot this view is, whether a remote player fills a slot, and the partner's slot; -1: none.
		int  view_slot( const sdk::CViewRender* self, const sdk::CViewSetup* view ) const noexcept;
		bool slot_is_remote( int slot ) const noexcept;
		int  partner_slot( ) const noexcept;

		bool queue_device_call( bool save, const RECT& rect );

		// the picture, on the render thread.
		bool save_picture( IDirect3DDevice9* device, const RECT& rect, D3DFORMAT format );
		bool ensure_picture( IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format );
		void draw_picture( IDirect3DDevice9* device, const RECT& rect );
		void release_device_resources( ) noexcept;

		static PartnerView* m_instance;

		VmtHook               m_render_view;
		IDirect3DDevice9*     m_device{ };
		DisplayHooks*         m_display{ };
		sdk::IMaterialSystem* m_material_system{ };
		bool                  m_reuse_supported{ };

		// in_forceuser: which local player the input goes to.
		ConVar* m_force_user{ };

		// the client's split-screen state: a bit per slot with a local player, and each slot's remote player.
		const std::uint32_t* m_local_slot_mask{ };
		const std::uint32_t* m_remote_players{ };

		std::atomic_int m_max_fps{ };

		// the main thread's picture schedule.
		Qpc::tick_t m_last_render{ };
		RECT        m_picture_rect{ };
		bool        m_picture_rect_valid{ };

		// the render thread's resources; released before a device Reset.
		com_ptr< IDirect3DTexture9 >    m_picture;
		com_ptr< IDirect3DStateBlock9 > m_state_block;
		UINT                            m_picture_width{ };
		UINT                            m_picture_height{ };
		D3DFORMAT                       m_picture_format{ D3DFMT_UNKNOWN };
		std::atomic_bool                m_picture_ready{ };

		// device calls queued and not destroyed yet.
		std::atomic_int m_pending_calls{ };

		std::atomic< std::uint64_t > m_rendered{ };
		std::atomic< std::uint64_t > m_reused{ };
	};

}
