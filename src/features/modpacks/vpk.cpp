#include "vpk.h"

#include "text.h"

#include <cstring>
#include <map>

namespace p2sr::modpacks {
	namespace {
		constexpr std::uint32_t vpk_signature{ 0x55aa1234 };
		constexpr std::uint32_t header_v1_size{ 12 };
		constexpr std::uint32_t header_v2_size{ 28 };
		// ends every entry, after its CRC, preload bytes, archive index,
		// offset and length.
		constexpr std::uint16_t entry_terminator{ 0xffff };
		// a tree part that is empty (no folder, no extension) is a space.
		constexpr const char* empty_part{ " " };

		template < typename value_t >
		bool read_value( const std::string& bytes, std::size_t& at, value_t& value ) noexcept {
			if( bytes.size( ) < sizeof( value ) || at > bytes.size( ) - sizeof( value ) )
				return false;

			std::memcpy( &value, bytes.data( ) + at, sizeof( value ) );
			at += sizeof( value );

			return true;
		}

		// a zero-terminated string inside [at, end).
		bool read_string( const std::string& bytes, std::size_t& at, std::size_t end, std::string& out ) {
			const std::size_t terminator = bytes.find( '\0', at );
			if( terminator == std::string::npos || terminator >= end )
				return false;

			out.assign( bytes, at, terminator - at );
			at = terminator + 1;

			return true;
		}

		template < typename value_t >
		void write_value( std::string& out, value_t value ) {
			char bytes[ sizeof( value ) ];
			std::memcpy( bytes, &value, sizeof( value ) );
			out.append( bytes, sizeof( value ) );
		}

		void write_string( std::string& out, const std::string& text ) {
			out.append( text );
			out.push_back( '\0' );
		}

		std::string lowercase_text( std::string text ) {
			for( char& letter : text )
				letter = lowercase( letter );

			return text;
		}
	}

	bool read_vpk_header( const std::string& bytes, vpk_header_t& header ) {
		std::size_t   at{ };
		std::uint32_t signature{ };
		if( !read_value( bytes, at, signature ) || !read_value( bytes, at, header.m_version ) ||
		    !read_value( bytes, at, header.m_tree_size ) || signature != vpk_signature )
			return false;
		if( header.m_version != 1 && header.m_version != 2 )
			return false;

		header.m_size = header.m_version == 1 ? header_v1_size : header_v2_size;
		return true;
	}

	bool read_vpk_directory( const std::string& bytes, std::vector< vpk_file_t >& files ) {
		files.clear( );
		vpk_header_t header;
		if( !read_vpk_header( bytes, header ) )
			return false;

		std::size_t       at  = header.m_size;
		const std::size_t end = at + header.m_tree_size;
		if( end > bytes.size( ) )
			return false;

		// each level ends with an empty string.
		std::string extension;
		std::string folder;
		std::string name;

		for( ;; ) {
			if( !read_string( bytes, at, end, extension ) )
				return false;
			if( extension.empty( ) )
				return true;

			for( ;; ) {
				if( !read_string( bytes, at, end, folder ) )
					return false;
				if( folder.empty( ) )
					break;

				for( ;; ) {
					if( !read_string( bytes, at, end, name ) )
						return false;
					if( name.empty( ) )
						break;

					vpk_file_t    file{ };
					std::uint16_t preload{ };
					std::uint16_t archive{ };
					std::uint32_t length{ };
					std::uint16_t terminator{ };

					if( !read_value( bytes, at, file.m_crc ) || !read_value( bytes, at, preload ) ||
					    !read_value( bytes, at, archive ) || !read_value( bytes, at, file.m_offset ) ||
					    !read_value( bytes, at, length ) || !read_value( bytes, at, terminator ) ||
					    terminator != entry_terminator || preload > end - at )
						return false;

					at += preload;
					file.m_size = length + preload;
					file.m_path = folder == empty_part ? std::string{ } : folder + "/";
					file.m_path += name;

					if( extension != empty_part )
						file.m_path += "." + extension;

					file.m_path = lowercase_text( file.m_path );
					files.push_back( std::move( file ) );
				}
			}
		}
	}

	std::string write_vpk_directory( const std::vector< vpk_file_t >& files ) {
		// extension, then folder, then the files in it, each level sorted.
		std::map< std::string, std::map< std::string, std::vector< const vpk_file_t* > > > tree;
		for( const vpk_file_t& file : files ) {
			if( file.m_path.empty( ) || file.m_path.size( ) > 255 )
				return { };

			const std::size_t slash  = file.m_path.rfind( '/' );
			const std::string folder = slash == std::string::npos ? empty_part : file.m_path.substr( 0, slash );
			const std::string leaf   = slash == std::string::npos ? file.m_path : file.m_path.substr( slash + 1 );
			const std::size_t dot    = leaf.rfind( '.' );

			if( leaf.empty( ) || dot == 0 || folder.empty( ) )
				return { };

			tree[ dot == std::string::npos ? empty_part : leaf.substr( dot + 1 ) ][ folder ].push_back( &file );
		}

		std::string body;
		for( const auto& [ extension, folders ] : tree ) {
			write_string( body, extension );
			for( const auto& [ folder, entries ] : folders ) {
				write_string( body, folder );
				for( const vpk_file_t* file : entries ) {
					const std::size_t slash = file->m_path.rfind( '/' );
					const std::string leaf  = slash == std::string::npos ? file->m_path
					                                                     : file->m_path.substr( slash + 1 );
					const std::size_t dot   = leaf.rfind( '.' );
					write_string( body, dot == std::string::npos ? leaf : leaf.substr( 0, dot ) );
					write_value< std::uint32_t >( body, file->m_crc );
					write_value< std::uint16_t >( body, 0 );  // preload bytes
					write_value< std::uint16_t >( body, 0 );  // archive 0
					write_value< std::uint32_t >( body, file->m_offset );
					write_value< std::uint32_t >( body, file->m_size );
					write_value< std::uint16_t >( body, entry_terminator );
				}

				body.push_back( '\0' );
			}

			body.push_back( '\0' );
		}

		body.push_back( '\0' );

		std::string out;
		write_value< std::uint32_t >( out, vpk_signature );
		write_value< std::uint32_t >( out, 1 );
		write_value< std::uint32_t >( out, static_cast< std::uint32_t >( body.size( ) ) );
		out += body;

		return out;
	}
}
