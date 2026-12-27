#pragma once

#include "windows_headers.h"

#include <d3d11.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <cstdint>
#include <future>
#include <string>
#include <vector>

// the film's file, decoded by Windows (Media Foundation): on the graphics card where it can, so the loading game keeps
// the processor.
namespace p2sr::splash {
	class VideoReader {
	public:
		// starts opening the file, on a thread of its own.
		void open_file( const std::wstring& path );

		// waits for the file, and makes its decoder. size: of its pictures, as the file holds them, pictures_per_second
		// of them.
		bool open( IMFDXGIDeviceManager* manager, UINT width, UINT height );

		// a picture into the texture's top left; false when there is none. the first one is read first. quick for the one
		// after the last one read, and where a stretch of the film starts.
		bool read( std::int32_t picture, ID3D11DeviceContext* context, ID3D11Texture2D* into );

		// whether the last picture came from the graphics card.
		bool on_graphics_card( ) const noexcept {
			return m_on_graphics_card;
		}

	private:
		bool copy( ID3D11DeviceContext* context, ID3D11Texture2D* into, IMFMediaBuffer* buffer );
		bool copy_from_memory( ID3D11DeviceContext* context, ID3D11Texture2D* into, IMFMediaBuffer* buffer );

		void go_to( std::int32_t picture );

		std::future< com_ptr< IMFMediaSource > > m_source;  // the file, as it opens

		com_ptr< IMFSourceReader > m_reader;
		std::int32_t               m_next{ };           // the picture that comes next
		std::int64_t               m_first_time{ -1 };  // of the first picture: a file's time needn't start at 0
		UINT                       m_width{ };
		UINT                       m_height{ };
		std::vector< BYTE >        m_plane;  // a picture's brightness or colours, without the decoder's padding
		bool                       m_on_graphics_card{ };
	};

	// the whole sound: 48 kHz, two channels, 16 bits. empty when it can't be read.
	std::vector< std::int16_t > read_sound( const std::wstring& path );
}
