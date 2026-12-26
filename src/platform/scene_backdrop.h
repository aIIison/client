#pragma once

#include "model_backdrop.h"
#include "render/d3d9_api.h"

#include <atomic>

namespace p2sr {

	// draws models partly see-through on the game's device.
	class SceneBackdrop final : public ModelBackdrop {
	public:
		// null takes it away. with one the copy is let go too: only while the render thread draws nothing.
		void set_device( IDirect3DDevice9* device ) noexcept;

		// there is a device, and it didn't refuse a copy yet.
		bool ready( ) const noexcept override {
			return m_device.load( std::memory_order_acquire ) && !m_refused.load( std::memory_order_relaxed );
		}

		void keep( ) noexcept override;
		void cover( float amount ) noexcept override;

		// before the device is reset too.
		void release( ) noexcept override;

	private:
		bool make_copy( IDirect3DDevice9* device, const D3DSURFACE_DESC& target ) noexcept;
		void draw( IDirect3DDevice9* device, const D3DVIEWPORT9& area, float amount ) const noexcept;

		std::atomic< IDirect3DDevice9* > m_device{ };
		std::atomic_bool                 m_refused{ };

		// at least as large as every render target so far, in the format of the last one.
		com_ptr< IDirect3DTexture9 >    m_copy;
		com_ptr< IDirect3DSurface9 >    m_copy_surface;
		com_ptr< IDirect3DStateBlock9 > m_state;
		D3DFORMAT                       m_format{ D3DFMT_UNKNOWN };
		UINT                            m_width{ };
		UINT                            m_height{ };
		bool                            m_kept{ };
	};

}
