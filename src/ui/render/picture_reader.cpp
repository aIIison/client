#include "picture_reader.h"

#include "ui_images.h"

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
				return read->m_state == state_t::ready;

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
			if( !read || read->m_state != state_t::asked )
				return;
		}

		image_t    picture;
		const bool readable = find_ui_image( file.c_str( ), picture ) || read_picture_file( file, picture );

		const std::lock_guard lock{ m_mutex };
		read_t*               read = find( file );
		if( !read )
			return;

		read->m_state   = readable ? state_t::read : state_t::ready;
		read->m_picture = std::move( picture );
		m_waiting.store( true, std::memory_order_release );
	}

	bool PictureReader::next( std::string& file, image_t& picture ) {
		if( !m_waiting.load( std::memory_order_acquire ) )
			return false;

		const std::lock_guard lock{ m_mutex };

		for( read_t& read : m_reads ) {
			if( read.m_picture.m_pixels.empty( ) )
				continue;

			file           = read.m_file;
			picture        = std::move( read.m_picture );
			read.m_picture = { };
			return true;
		}

		m_waiting.store( false, std::memory_order_release );
		return false;
	}

	void PictureReader::sent( const std::string& file ) {
		const std::lock_guard lock{ m_mutex };
		if( read_t* read = find( file ) )
			read->m_state = state_t::ready;
	}

	void PictureReader::forget( const std::string& file ) {
		const std::lock_guard lock{ m_mutex };
		if( read_t* read = find( file ) )
			*read = { };
	}

	void PictureReader::forget_all( ) {
		const std::lock_guard lock{ m_mutex };
		m_reads = { };
	}

	void PictureReader::stop( ) {
		m_worker.stop( );
	}
}
