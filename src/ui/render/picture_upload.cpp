#include "picture_upload.h"

#include "picture_reader.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

namespace p2sr {
	void PictureUpload::send_piece( IDirect3DDevice9* device, PictureReader& reader ) {
		const bool under_way = !m_upload.m_file.empty( );
		if( !under_way && !reader.next( m_upload.m_file, m_picture ) )
			return;

		const bool sent = ( under_way || start( device ) ) && send_rows( device );
		if( sent && m_rows < m_picture.m_height )
			return;

		// all there. without a texture the renderer makes one itself.
		reader.sent( m_upload.m_file );

		if( sent ) {
			m_done[ 1 ] = std::move( m_done[ 0 ] );
			m_done[ 0 ] = std::move( m_upload );
		}

		m_upload  = { };
		m_picture = { };
		m_piece.reset( );
	}

	bool PictureUpload::start( IDirect3DDevice9* device ) {
		m_rows = 0;

		const auto width  = static_cast< UINT >( m_picture.m_width );
		const auto height = static_cast< UINT >( m_picture.m_height );
		const auto rows   = static_cast< UINT >( std::max( piece_size / ( m_picture.m_width * 4 ), 1 ) );

		return SUCCEEDED( device->CreateTexture( width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
		                                         m_upload.m_texture.put( ), nullptr ) ) &&
		       SUCCEEDED( device->CreateOffscreenPlainSurface( width, std::min( rows, height ), D3DFMT_A8R8G8B8,
		                                                       D3DPOOL_SYSTEMMEM, m_piece.put( ), nullptr ) );
	}

	bool PictureUpload::send_rows( IDirect3DDevice9* device ) {
		D3DSURFACE_DESC piece{ };
		m_piece->GetDesc( &piece );

		const std::int32_t rows = std::min( static_cast< std::int32_t >( piece.Height ), m_picture.m_height - m_rows );
		const auto*        from = m_picture.m_pixels.data( ) + static_cast< std::size_t >( m_rows ) * m_picture.m_width * 4;

		D3DLOCKED_RECT locked{ };
		if( FAILED( m_piece->LockRect( &locked, nullptr, 0 ) ) )
			return false;

		copy_rows( from, m_picture.m_width, rows, locked );
		m_piece->UnlockRect( );

		// to its place in the texture.
		ComPtr< IDirect3DSurface9 > whole;
		if( FAILED( m_upload.m_texture->GetSurfaceLevel( 0, whole.put( ) ) ) )
			return false;

		const RECT  filled{ 0, 0, m_picture.m_width, rows };
		const POINT place{ 0, m_rows };
		m_rows += rows;

		return SUCCEEDED( device->UpdateSurface( m_piece.get( ), &filled, whole.get( ), &place ) );
	}

	bool PictureUpload::take( const std::string& file, ComPtr< IDirect3DTexture9 >& texture ) {
		for( upload_t& done : m_done ) {
			if( done.m_file != file )
				continue;

			texture = std::move( done.m_texture );
			done    = { };
			return true;
		}

		return false;
	}

	void PictureUpload::release( ) noexcept {
		m_upload  = { };
		m_picture = { };
		m_done    = { };
		m_piece.reset( );
	}

	void copy_rows( const std::uint8_t* rgba, std::int32_t width, std::int32_t rows, const D3DLOCKED_RECT& target ) noexcept {
		// a whole pixel at a time: the compiler does several of those at once.
		for( std::int32_t y = 0; y < rows; ++y ) {
			const std::uint8_t* from = rgba + static_cast< std::size_t >( y ) * width * 4;
			auto*               to   = static_cast< std::uint8_t* >( target.pBits ) + static_cast< std::size_t >( y ) * target.Pitch;

			for( std::int32_t x = 0; x < width; ++x ) {
				std::uint32_t pixel;
				std::memcpy( &pixel, from + x * 4, sizeof( pixel ) );

				pixel = ( pixel & 0xFF00FF00u ) | ( pixel >> 16 & 0xFFu ) | ( pixel & 0xFFu ) << 16;
				std::memcpy( to + x * 4, &pixel, sizeof( pixel ) );
			}
		}
	}
}
