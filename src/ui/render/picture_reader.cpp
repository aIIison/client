#include "picture_reader.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace p2sr {
	bool read_picture_file( const std::string& file, image_t& picture ) {
		Rml::FileInterface*   files  = Rml::GetFileInterface( );
		const Rml::FileHandle opened = files ? files->Open( file ) : 0;
		if( !opened )
			return false;

		std::vector< std::uint8_t > bytes( files->Length( opened ) );
		const std::size_t           read = bytes.empty( ) ? 0 : files->Read( bytes.data( ), bytes.size( ), opened );
		files->Close( opened );

		return read == bytes.size( ) && decode_image( bytes.data( ), bytes.size( ), picture );
	}

	PictureReader::read_t* PictureReader::find( const std::string& file ) noexcept {
		for( read_t& read : m_reads ) {
			if( read.m_file == file )
				return &read;
		}

		return nullptr;
	}

	bool PictureReader::ready( const std::string& file ) {
		{
			const std::lock_guard lock{ m_mutex };
			if( const read_t* read = find( file ) )
				return read->m_ready;

			m_reads[ 1 ] = std::move( m_reads[ 0 ] );
			m_reads[ 0 ] = { file };
		}

		// without the thread the renderer reads it itself.
		m_worker.start( );
		return !m_worker.post( [ this, file ] { read( file ); } );
	}

	void PictureReader::read( const std::string& file ) {
		// dropped meanwhile, or asked for twice.
		{
			const std::lock_guard lock{ m_mutex };
			const read_t*         read = find( file );
			if( !read || read->m_ready )
				return;
		}

		image_t picture;
		read_picture_file( file, picture );

		const std::lock_guard lock{ m_mutex };
		if( read_t* read = find( file ) )
			*read = { file, true, std::move( picture ) };
	}

	bool PictureReader::take( const std::string& file, image_t& picture ) {
		const std::lock_guard lock{ m_mutex };
		read_t*               read = find( file );
		if( !read || read->m_picture.m_pixels.empty( ) )
			return false;

		// the next time it is wanted, it is read again.
		picture = std::move( read->m_picture );
		*read   = { };

		return true;
	}

	void PictureReader::stop( ) {
		m_worker.stop( );
	}
}
