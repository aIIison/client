#pragma once

#include "render/d3d9_api.h"

#include <cstdint>

// the arrow of a scripted pointer (ui_sandbox --timeline, the game's p2sr_test_pointer), drawn over
// the UI: the window system's cursor isn't in the back buffer. its picture is made once from the
// arrow's outline (white, a dark rim and a soft shadow); a press shrinks it a little.
namespace p2sr {
	class PointerCursor {
	public:
		~PointerCursor( );
		PointerCursor( )                                 = default;
		PointerCursor( const PointerCursor& )            = delete;
		PointerCursor& operator=( const PointerCursor& ) = delete;

		// draw it with its tip at x, y on a back buffer height pixels tall.
		void draw( IDirect3DDevice9* device, float x, float y, bool down, std::int32_t height );

		// lets go of the picture; the next draw makes it again.
		void release( ) noexcept;

	private:
		bool make( IDirect3DDevice9* device, std::int32_t height );
		void set_state( IDirect3DDevice9* device, bool smooth ) const;

		IDirect3DTexture9* m_texture{ };
		IDirect3DDevice9*  m_device{ };
		std::int32_t       m_height{ };  // the back buffer height it was made for
		float              m_size{ };    // the texture's side in pixels
		float              m_origin{ };  // the tip's offset into the texture
	};
}
