#include "save_back_buffer.h"

#include "d3d9_api.h"
#include "files.h"
#include "text.h"
#include "ui_image.h"

#include <cstdint>
#include <cstring>
#include <string>

namespace p2sr {
	namespace {
		// the back buffer copied to memory the CPU reads; null when it can't be.
		com_ptr< IDirect3DSurface9 > read_back( IDirect3DDevice9* device, D3DSURFACE_DESC& description ) {
			com_ptr< IDirect3DSurface9 > back_buffer;

			if( FAILED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) ||
			    FAILED( back_buffer->GetDesc( &description ) ) )
				return { };

			// the encoders take these two.
			if( description.Format != D3DFMT_X8R8G8B8 && description.Format != D3DFMT_A8R8G8B8 )
				return { };

			// GetRenderTargetData can't read a multisampled surface (the game's
			// back buffer usually is), so it is resolved into a plain target first.
			IDirect3DSurface9*           source = back_buffer.get( );
			com_ptr< IDirect3DSurface9 > resolved;

			if( description.MultiSampleType != D3DMULTISAMPLE_NONE ) {
				if( FAILED( device->CreateRenderTarget( description.Width, description.Height, description.Format,
				                                        D3DMULTISAMPLE_NONE, 0, FALSE, resolved.put( ), nullptr ) ) ||
				    FAILED(
				        device->StretchRect( back_buffer.get( ), nullptr, resolved.get( ), nullptr, D3DTEXF_NONE ) ) )
					return { };

				source = resolved.get( );
			}

			com_ptr< IDirect3DSurface9 > copy;

			if( FAILED( device->CreateOffscreenPlainSurface( description.Width, description.Height, description.Format,
			                                                 D3DPOOL_SYSTEMMEM, copy.put( ), nullptr ) ) ||
			    FAILED( device->GetRenderTargetData( source, copy.get( ) ) ) )
				return { };

			return copy;
		}

		constexpr std::size_t bmp_header_size{ 54 };

		void put_le32( std::uint8_t* out, std::uint32_t value ) noexcept {
			for( int byte = 0; byte < 4; ++byte )
				out[ byte ] = static_cast< std::uint8_t >( value >> ( byte * 8 ) );
		}

		// a 32-bit BMP: 14-byte file header, 40-byte info header.
		std::string encode_bmp( const D3DLOCKED_RECT& locked, std::uint32_t width, std::uint32_t height ) {
			const std::uint32_t pixels = width * height * 4;

			// the file header: the file's size, and where the pixels start.
			std::uint8_t header[ bmp_header_size ]{ 'B', 'M' };
			put_le32( header + 2, bmp_header_size + pixels );
			put_le32( header + 10, bmp_header_size );

			// the info header. a negative height means the top row comes first.
			put_le32( header + 14, 40 );
			put_le32( header + 18, width );
			put_le32( header + 22, static_cast< std::uint32_t >( -static_cast< std::int32_t >( height ) ) );
			header[ 26 ] = 1;   // planes
			header[ 28 ] = 32;  // bits per pixel
			put_le32( header + 34, pixels );

			std::string image( reinterpret_cast< const char* >( header ), sizeof( header ) );
			image.reserve( sizeof( header ) + pixels );

			// the surface's rows may be further apart than the file's.
			for( std::uint32_t y = 0; y < height; ++y )
				image.append( static_cast< const char* >( locked.pBits ) +
				                  static_cast< std::size_t >( y ) * locked.Pitch,
				              static_cast< std::size_t >( width ) * 4 );

			return image;
		}
	}

	bool save_back_buffer( IDirect3DDevice9* device, const char* path ) {
		if( !device || !path )
			return false;

		// the frame, where the CPU can read it.
		D3DSURFACE_DESC description{ };
		D3DLOCKED_RECT  locked{ };

		const com_ptr< IDirect3DSurface9 > copy = read_back( device, description );
		if( !copy || FAILED( copy->LockRect( &locked, nullptr, D3DLOCK_READONLY ) ) )
			return false;

		// a name ending in .png gets a PNG; anything else a BMP.
		const std::size_t length = std::strlen( path );
		const bool        png    = length >= 4 && starts_without_case( path + length - 4, ".png" );
		const std::string image  = png ? encode_png( static_cast< const std::uint8_t* >( locked.pBits ),
		                                             static_cast< std::int32_t >( description.Width ),
		                                             static_cast< std::int32_t >( description.Height ),
		                                             static_cast< std::size_t >( locked.Pitch ) )
		                               : encode_bmp( locked, description.Width, description.Height );
		copy->UnlockRect( );

		return !image.empty( ) && write_file( path, image );
	}
}
