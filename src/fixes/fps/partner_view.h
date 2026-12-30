#pragma once

#include "client/view.h"
#include "d3d9_util.h"
#include "display_hooks.h"
#include "events.h"
#include "feature.h"
#include "refresh_pace.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {
	namespace sdk {
		class IMaterialSystem;
		struct ConVar;
	}

	// partner_view_fps: renders the co-op partner's view (+remote_view, or the other half of a local split screen) N
	// times per second and redraws the last picture in between (docs/performance.md, "Partner view cap"). stock runs a
	// complete RenderView for it every frame. the controlled view always renders.
	class PartnerView : public Feature< PartnerView > {
	public:
		PartnerView( );
		~PartnerView( ) override;

		void install( ) override;
		void remove( ) override;

		// how often the partner's view renders for real.
		void follow( ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		void on_frame( const frame_event_t& event );

		// a new map has new textures and panels.
		void on_map_loaded( const map_loaded_event_t& event );

		// whether the partner's view is redrawn in the next frame and not in this one.
		bool redraws_next( ) const noexcept;

		// forgets the last picture, so the next partner frame renders for real.
		void invalidate( ) noexcept {
			m_picture_rect_valid = false;
		}

		// saves or redraws the picture; run in render-thread order by a queued device call.
		void run_device_call( bool save, const RECT& rect );

	private:
		// false when the client's split-screen state, its RenderView, the device or the display hooks aren't there.
		bool hook( );

		static void RenderView( sdk::CViewRender* render, const sdk::CViewSetup* view, const void* hud_view,
		                        int clear_flags, int what_to_draw );

		// which split-screen slot this view is, whether a remote player fills a slot, and the partner's slot; -1: none.
		int  view_slot( const sdk::CViewRender* render, const sdk::CViewSetup* view ) const noexcept;
		bool slot_is_remote( int slot ) const noexcept;
		int  partner_slot( ) const noexcept;

		bool queue_device_call( bool save, const RECT& rect );

		// the picture, on the render thread.
		bool save_picture( IDirect3DDevice9* device, const RECT& rect, D3DFORMAT format );
		bool ensure_picture( IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format );
		void draw_picture( IDirect3DDevice9* device, const RECT& rect );
		void release_device_resources( ) noexcept;

		static PartnerView* m_instance;

		static inline Hook< void( sdk::CViewRender*, const sdk::CViewSetup*, const void*, int, int ) > m_RenderView;

		IDirect3DDevice9*     m_device{ };
		DisplayHooks*         m_display{ };
		sdk::IMaterialSystem* m_material_system{ };

		// in_forceuser: which local player the input goes to.
		sdk::ConVar* m_force_user{ };

		// the client's split-screen state: a bit per slot with a local player, and each slot's remote player.
		const std::uint32_t* m_local_slot_mask{ };
		const std::uint32_t* m_remote_players{ };

		std::atomic_int m_max_fps{ };  // 0: every frame

		// the main thread's picture schedule.
		RefreshPace m_pace;
		Qpc::tick_t m_last_render{ };  // the start of that frame
		RECT        m_picture_rect{ };
		bool        m_picture_rect_valid{ };

		// the render thread's resources; released before a device Reset.
		ComPtr< IDirect3DTexture9 >    m_picture;
		ComPtr< IDirect3DStateBlock9 > m_state_block;
		UINT                           m_picture_width{ };
		UINT                           m_picture_height{ };
		D3DFORMAT                      m_picture_format{ D3DFMT_UNKNOWN };
		std::atomic_bool               m_picture_ready{ };

		// device calls queued and not destroyed yet.
		std::atomic_int m_pending_calls{ };

		std::atomic< std::uint64_t > m_rendered{ };
		std::atomic< std::uint64_t > m_reused{ };
	};

}
