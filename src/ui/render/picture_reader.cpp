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

	bool PictureReader::ready( const std::string& file ) {
		{
			const std::lock_guard lock{ m_mutex };
			if( file == m_file )
				return m_ready;

			m_file    = file;
			m_ready   = false;
			m_picture = { };
		}

		// without the thread the renderer reads it itself.
		m_worker.start( );
		return !m_worker.post( [ this, file ] { read( file ); } );
	}

	void PictureReader::read( const std::string& file ) {
		const auto wanted = [ this, &file ] { return file == m_file; };

		{
			const std::lock_guard lock{ m_mutex };
			if( !wanted( ) )
				return;
		}

		image_t picture;
		read_picture_file( file, picture );

		const std::lock_guard lock{ m_mutex };
		if( !wanted( ) )
			return;

		m_picture = std::move( picture );
		m_ready   = true;
	}

	bool PictureReader::take( const std::string& file, image_t& picture ) {
		const std::lock_guard lock{ m_mutex };
		if( file != m_file || m_picture.m_pixels.empty( ) )
			return false;

		// the next time it is wanted, it is read again.
		picture   = std::move( m_picture );
		m_picture = { };
		m_file.clear( );
		m_ready = false;

		return true;
	}

	void PictureReader::stop( ) {
		m_worker.stop( );
	}
}
