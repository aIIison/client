#include "media_reader_windows.h"

#include "film.h"

#include <mfapi.h>
#include <mferror.h>

#include <cstring>

namespace p2sr::splash {
	namespace {
		constexpr DWORD video_stream = static_cast< DWORD >( MF_SOURCE_READER_FIRST_VIDEO_STREAM );
		constexpr DWORD audio_stream = static_cast< DWORD >( MF_SOURCE_READER_FIRST_AUDIO_STREAM );

		// Windows counts a film's time in these.
		constexpr LONGLONG time_units = 10'000'000;

		// the film's file, ready to be read; null when it can't be.
		com_ptr< IMFMediaSource > make_source( const std::wstring& path ) {
			com_ptr< IMFSourceResolver > resolver;
			com_ptr< IUnknown >          object;
			com_ptr< IMFMediaSource >    source;
			MF_OBJECT_TYPE               type{ };

			if( SUCCEEDED( MFCreateSourceResolver( &resolver ) ) &&
			    SUCCEEDED( resolver->CreateObjectFromURL( path.c_str( ), MF_RESOLUTION_MEDIASOURCE, nullptr, &type, &object ) ) )
				object.As( &source );

			return source;
		}

		// the next piece of a stream, and its time; null at its end or on an error.
		com_ptr< IMFSample > next_sample( IMFSourceReader* reader, DWORD stream, LONGLONG* time = nullptr ) {
			for( ;; ) {
				com_ptr< IMFSample > sample;
				DWORD                flags{ };

				if( FAILED( reader->ReadSample( stream, 0, nullptr, &flags, time, &sample ) ) )
					return nullptr;

				if( sample || ( flags & ( MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR ) ) )
					return sample;
			}
		}
	}

	void VideoReader::open_file( const std::wstring& path ) {
		m_source = std::async( std::launch::async, &make_source, path );
	}

	bool VideoReader::open( IMFDXGIDeviceManager* manager, UINT width, UINT height ) {
		m_width  = width;
		m_height = height;

		// the decoder of the graphics card, or else Windows' own.
		com_ptr< IMFAttributes > attributes;
		if( FAILED( MFCreateAttributes( &attributes, 2 ) ) )
			return false;

		attributes->SetUINT32( MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE );
		attributes->SetUnknown( MF_SOURCE_READER_D3D_MANAGER, manager );

		const com_ptr< IMFMediaSource > source = m_source.get( );
		if( !source || FAILED( MFCreateSourceReaderFromMediaSource( source.Get( ), attributes.Get( ), &m_reader ) ) )
			return false;

		// pictures as decoders make them.
		com_ptr< IMFMediaType > type;
		if( FAILED( MFCreateMediaType( &type ) ) )
			return false;

		type->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Video );
		type->SetGUID( MF_MT_SUBTYPE, MFVideoFormat_NV12 );

		return SUCCEEDED( m_reader->SetCurrentMediaType( video_stream, nullptr, type.Get( ) ) );
	}

	bool VideoReader::read( std::int32_t picture, ID3D11DeviceContext* context, ID3D11Texture2D* into ) {
		if( !m_reader )
			return false;

		if( picture != m_next )
			go_to( picture );

		// after a jump the first ones may still lie before it.
		com_ptr< IMFSample > sample;
		std::int32_t         read = -1;
		while( read < picture ) {
			LONGLONG time{ };
			sample = next_sample( m_reader.Get( ), video_stream, &time );
			if( !sample )
				return false;

			if( m_first_time < 0 )
				m_first_time = time;

			read = static_cast< std::int32_t >( ( ( time - m_first_time ) * pictures_per_second + time_units / 2 ) /
			                                    time_units );
		}

		m_next = picture + 1;

		com_ptr< IMFMediaBuffer > buffer;
		return SUCCEEDED( sample->GetBufferByIndex( 0, &buffer ) ) && copy( context, into, buffer.Get( ) );
	}

	// a quarter into the picture, so that rounding never ends up before it.
	void VideoReader::go_to( std::int32_t picture ) {
		PROPVARIANT start{ };
		start.vt            = VT_I8;
		start.hVal.QuadPart = m_first_time + ( 4LL * picture + 1 ) * time_units / ( 4 * pictures_per_second );
		m_reader->SetCurrentPosition( GUID_NULL, start );
	}

	bool VideoReader::copy( ID3D11DeviceContext* context, ID3D11Texture2D* into, IMFMediaBuffer* buffer ) {
		com_ptr< IMFDXGIBuffer > texture_buffer;
		m_on_graphics_card = SUCCEEDED( buffer->QueryInterface( IID_PPV_ARGS( &texture_buffer ) ) );
		if( !m_on_graphics_card )
			return copy_from_memory( context, into, buffer );

		// one of the decoder's own textures, which are larger than the picture.
		com_ptr< ID3D11Texture2D > texture;
		UINT                       index{ };

		if( FAILED( texture_buffer->GetResource( IID_PPV_ARGS( &texture ) ) ) ||
		    FAILED( texture_buffer->GetSubresourceIndex( &index ) ) )
			return false;

		const D3D11_BOX picture{ 0, 0, 0, m_width, m_height, 1 };
		context->CopySubresourceRegion( into, 0, 0, 0, 0, texture.Get( ), index, &picture );

		return true;
	}

	bool VideoReader::copy_from_memory( ID3D11DeviceContext* context, ID3D11Texture2D* into, IMFMediaBuffer* buffer ) {
		com_ptr< IMF2DBuffer2 > planes;
		BYTE*                   first{ };
		BYTE*                   start{ };
		LONG                    pitch{ };
		DWORD                   size{ };

		if( FAILED( buffer->QueryInterface( IID_PPV_ARGS( &planes ) ) ) ||
		    FAILED( planes->Lock2DSize( MF2DBuffer_LockFlags_Read, &first, &pitch, &start, &size ) ) )
			return false;

		// brightness, then colours at half the height: the decoder pads both to its own height.
		const UINT stored_height = static_cast< UINT >( size / static_cast< DWORD >( pitch ) ) * 2 / 3;
		const UINT rows          = m_height + m_height / 2;
		m_plane.resize( static_cast< std::size_t >( m_width ) * rows );

		for( UINT row = 0; row < rows; ++row ) {
			const UINT stored_row = row < m_height ? row : stored_height + row - m_height;
			std::memcpy( m_plane.data( ) + static_cast< std::size_t >( row ) * m_width,
			             first + static_cast< std::size_t >( stored_row ) * static_cast< std::size_t >( pitch ),
			             m_width );
		}

		planes->Unlock2D( );

		const D3D11_BOX picture{ 0, 0, 0, m_width, m_height, 1 };
		context->UpdateSubresource( into, 0, &picture, m_plane.data( ), m_width, 0 );

		return true;
	}

	std::vector< std::int16_t > read_sound( const std::wstring& path ) {
		com_ptr< IMFSourceReader > reader;
		com_ptr< IMFMediaType >    type;

		if( FAILED( MFCreateSourceReaderFromURL( path.c_str( ), nullptr, &reader ) ) || FAILED( MFCreateMediaType( &type ) ) )
			return { };

		type->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Audio );
		type->SetGUID( MF_MT_SUBTYPE, MFAudioFormat_PCM );
		type->SetUINT32( MF_MT_AUDIO_BITS_PER_SAMPLE, 16 );
		type->SetUINT32( MF_MT_AUDIO_NUM_CHANNELS, 2 );
		type->SetUINT32( MF_MT_AUDIO_SAMPLES_PER_SECOND, samples_per_second );
		if( FAILED( reader->SetCurrentMediaType( audio_stream, nullptr, type.Get( ) ) ) )
			return { };

		// all of it, piece by piece.
		std::vector< std::int16_t > sound;

		while( const com_ptr< IMFSample > sample = next_sample( reader.Get( ), audio_stream ) ) {
			com_ptr< IMFMediaBuffer > buffer;
			BYTE*                     bytes{ };
			DWORD                     size{ };

			if( FAILED( sample->ConvertToContiguousBuffer( &buffer ) ) || FAILED( buffer->Lock( &bytes, nullptr, &size ) ) )
				return { };

			const std::size_t held = sound.size( );
			sound.resize( held + size / sizeof( std::int16_t ) );
			std::memcpy( sound.data( ) + held, bytes, ( sound.size( ) - held ) * sizeof( std::int16_t ) );
			buffer->Unlock( );
		}

		return sound;
	}
}
