#include "ui_images.h"

#include "text.h"
#include "ui_backend.h"

#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		constexpr const char* source_prefix{ "?p2sr/image/" };
		constexpr std::size_t max_name{ 32 };

		bool name_character( char value ) noexcept {
			return letter_or_digit( value ) || value == '-' || value == '_';
		}

		bool valid_name( const char* name ) noexcept {
			if( !name || !name[ 0 ] )
				return false;

			std::size_t length = 0;
			for( ; name[ length ]; ++length ) {
				if( !name_character( name[ length ] ) )
					return false;
			}

			return length <= max_name;
		}

		// the pictures by source. written on the game thread, read by the
		// renderer when a document first draws one.
		struct stored_t {
			image_t m_image;
			bool    m_nearest;
		};

		struct store_t {
			std::mutex                                        m_mutex;
			std::vector< std::pair< std::string, stored_t > > m_images;
		};

		store_t& store( ) {
			static store_t instance;
			return instance;
		}

		// a picture of the same name gives way.
		void keep( const char* source, stored_t picture ) {
			store_t&              images = store( );
			const std::lock_guard lock{ images.m_mutex };

			for( auto& [ kept, stored ] : images.m_images ) {
				if( kept == source ) {
					stored = std::move( picture );
					return;
				}
			}

			images.m_images.emplace_back( source, std::move( picture ) );
		}
	}

	bool ui_image_source( const char* name, char* buffer, std::size_t size ) noexcept {
		if( buffer && size )
			buffer[ 0 ] = '\0';

		if( !buffer || !valid_name( name ) )
			return false;

		if( std::strlen( source_prefix ) + std::strlen( name ) >= size )
			return false;

		std::strcpy( buffer, source_prefix );
		std::strcat( buffer, name );

		return true;
	}

	bool run_time_source( const char* source ) noexcept {
		return source && std::strncmp( source, source_prefix, std::strlen( source_prefix ) ) == 0;
	}

	bool add_ui_image( const char* name, std::int32_t width, std::int32_t height, const std::uint8_t* rgba,
	                   bool nearest ) {
		if( !rgba || width <= 0 || height <= 0 )
			return false;

		if( width > max_ui_image_side || height > max_ui_image_side )
			return false;

		// the name RmlUi will ask for.
		char source[ 64 ];

		if( !ui_image_source( name, source, sizeof( source ) ) )
			return false;

		// a premultiplied copy, as the renderer wants it.
		image_t image;
		image.m_width            = width;
		image.m_height           = height;
		const std::size_t pixels = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		image.m_pixels.assign( rgba, rgba + pixels * 4 );
		premultiply_alpha( image.m_pixels.data( ), pixels );

		keep( source, { std::move( image ), nearest } );
		return true;
	}

	bool add_ui_image( const char* name, image_t picture ) {
		char source[ 64 ];

		if( picture.m_pixels.empty( ) || !ui_image_source( name, source, sizeof( source ) ) )
			return false;

		keep( source, { std::move( picture ), false } );
		return true;
	}

	void remove_ui_image( const char* name ) {
		char source[ 64 ];

		if( !ui_image_source( name, source, sizeof( source ) ) )
			return;

		bool removed = false;
		{
			store_t&              images = store( );
			const std::lock_guard lock{ images.m_mutex };

			for( auto at = images.m_images.begin( ); at != images.m_images.end( ); ++at ) {
				if( at->first == source ) {
					images.m_images.erase( at );
					removed = true;
					break;
				}
			}
		}

		if( removed )
			release_ui_texture( source );
	}

	void release_ui_texture( const char* source ) {
		// at process exit the backend may be gone already.
		if( !UiBackend::alive( ) )
			return;

		// it goes on the presenting thread. RmlUi keeps a file's without the path's first slash.
		ui_command_t release{ };
		release.m_kind = ui_command_t::kind_t::release_image;
		release.m_text = source[ 0 ] == '/' ? source + 1 : source;
		UiBackend::instance( ).queue( std::move( release ) );
	}

	bool find_ui_image( const char* source, image_t& out, bool* nearest ) {
		if( !run_time_source( source ) )
			return false;

		// a copy, made under the lock.
		store_t&              images = store( );
		const std::lock_guard lock{ images.m_mutex };

		for( const auto& [ kept, picture ] : images.m_images ) {
			if( kept == source ) {
				out = picture.m_image;

				if( nearest )
					*nearest = picture.m_nearest;

				return true;
			}
		}

		return false;
	}

	std::size_t ui_image_count( ) {
		store_t&              images = store( );
		const std::lock_guard lock{ images.m_mutex };

		return images.m_images.size( );
	}
}
