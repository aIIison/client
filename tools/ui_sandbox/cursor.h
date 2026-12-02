#pragma once

#include <d3d9.h>

#include <cstdint>

// ui_sandbox --record with a --timeline that moves the pointer: the window
// system's cursor isn't in the back buffer, so an arrow is drawn there
// instead, over the UI, where the timeline's pointer is. Its picture is made
// once from the arrow's outline (white, a dark rim and a soft shadow, smooth
// edges at any size); a press shrinks it a little.
namespace p2sr::sandbox {
	class Cursor {
	public:
		~Cursor( );
		Cursor( )                          = default;
		Cursor( const Cursor& )            = delete;
		Cursor& operator=( const Cursor& ) = delete;

		// draw it with its tip at x, y on a back buffer height pixels tall.
		void draw( IDirect3DDevice9* device, float x, float y, bool down, std::int32_t height );

	private:
		bool make( IDirect3DDevice9* device, std::int32_t height );

		IDirect3DTexture9* m_texture{ };
		IDirect3DDevice9*  m_device{ };
		std::int32_t       m_height{ };  // the back buffer height it was made for
		float              m_size{ };    // the texture's side in pixels
		float              m_origin{ };  // the tip's offset into the texture
	};
}
