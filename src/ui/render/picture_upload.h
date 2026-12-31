#pragma once

#include "d3d9_api.h"
#include "ui_image.h"

#include <array>
#include <cstdint>
#include <string>

// hands the pictures PictureReader read to the graphics card, a piece each frame: all at once, one as large as the screen
// holds a frame up for 9 ms. their textures are in the default pool, so they take none of the game's memory, and are lost
// with a Reset. every call is on the thread that presents.
namespace p2sr {
	class PictureReader;

	class PictureUpload {
	public:
		// how much of a picture goes in one frame, in bytes. a quarter of a millisecond.
		static constexpr std::int32_t piece_size{ 1024 * 1024 };

		// once a frame: the next piece, of the picture under way or of one that was read since. the reader hears when a
		// picture is all there.
		void send_piece( IDirect3DDevice9* device, PictureReader& reader );

		// the texture of the file's picture once it is all there, for the renderer to keep. false otherwise.
		bool take( const std::string& file, ComPtr< IDirect3DTexture9 >& texture );

		// before a Reset.
		void release( ) noexcept;

	private:
		struct upload_t {
			std::string                 m_file;  // empty for none
			ComPtr< IDirect3DTexture9 > m_texture;
		};

		// makes the texture and the surface a piece goes through. false when the device refuses.
		bool start( IDirect3DDevice9* device );

		// false when the device refuses.
		bool send_rows( IDirect3DDevice9* device );

		// the one under way.
		upload_t                    m_upload;
		image_t                     m_picture{ };
		ComPtr< IDirect3DSurface9 > m_piece;
		std::int32_t                m_rows{ };  // that are there

		// those that are all there and not taken yet, the newest first. the reader keeps two as well.
		std::array< upload_t, 2 > m_done;
	};

	// RGBA rows into a locked texture or surface, where red and blue are the other way round.
	void copy_rows( const std::uint8_t* rgba, std::int32_t width, std::int32_t rows, const D3DLOCKED_RECT& target ) noexcept;
}
