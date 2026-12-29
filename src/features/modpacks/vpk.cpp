#include "vpk.h"

#include "files.h"
#include "text.h"
#include "vpklib/packedstore.h"

#include <cstring>
#include <map>

// a VPK's header and tree, read and written.
namespace p2sr::modpacks {
	namespace {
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

		// reads a directory's tree: extensions, their folders, the files in each. every level ends with an
		// empty string.
		struct tree_reader_t {
			const std::string&         m_bytes;
			std::size_t                m_at;
			std::size_t                m_end;
			std::vector< vpk_file_t >& m_files;

			bool read_tree( );
			bool read_folders( const std::string& extension );
			bool read_files( const std::string& extension, const std::string& folder );
			bool read_entry( vpk_file_t& file );
		};

		bool tree_reader_t::read_tree( ) {
			std::string extension;
			while( read_string( m_bytes, m_at, m_end, extension ) ) {
				if( extension.empty( ) )
					return true;

				if( !read_folders( extension ) )
					return false;
			}

			return false;
		}

		bool tree_reader_t::read_folders( const std::string& extension ) {
			std::string folder;
			while( read_string( m_bytes, m_at, m_end, folder ) ) {
				if( folder.empty( ) )
					return true;

				if( !read_files( extension, folder ) )
					return false;
			}

			return false;
		}

		bool tree_reader_t::read_files( const std::string& extension, const std::string& folder ) {
			std::string name;
			while( read_string( m_bytes, m_at, m_end, name ) ) {
				if( name.empty( ) )
					return true;

				vpk_file_t file{ };
				if( !read_entry( file ) )
					return false;

				std::string path = folder == empty_part ? std::string{ } : folder + "/";
				path += name;
				if( extension != empty_part )
					path += "." + extension;

				file.m_path = lowercase_text( path );
				m_files.push_back( std::move( file ) );
			}

			return false;
		}

		// what follows a file's name: its numbers, then its preload bytes.
		bool tree_reader_t::read_entry( vpk_file_t& file ) {
			std::uint16_t preload{ };
			std::uint32_t length{ };
			std::uint16_t terminator{ };

			bool whole = read_value( m_bytes, m_at, file.m_crc );
			whole      = whole && read_value( m_bytes, m_at, preload );
			whole      = whole && read_value( m_bytes, m_at, file.m_archive );
			whole      = whole && read_value( m_bytes, m_at, file.m_offset );
			whole      = whole && read_value( m_bytes, m_at, length );
			whole      = whole && read_value( m_bytes, m_at, terminator );
			if( !whole || terminator != sdk::vpk_entry_end || preload > m_end - m_at )
				return false;

			m_at += preload;
			file.m_size = length + preload;

			return true;
		}

		// a path as a tree keeps it.
		struct path_parts_t {
			std::string m_extension{ empty_part };
			std::string m_folder{ empty_part };
			std::string m_name;
		};

		// false for a path a tree can't hold.
		bool split_path( const std::string& path, path_parts_t& parts ) {
			if( path.empty( ) || path.size( ) > 255 )
				return false;

			const std::size_t slash = path.rfind( '/' );
			if( slash != std::string::npos )
				parts.m_folder = path.substr( 0, slash );

			const std::string leaf = slash == std::string::npos ? path : path.substr( slash + 1 );
			const std::size_t dot  = leaf.rfind( '.' );
			if( dot != std::string::npos )
				parts.m_extension = leaf.substr( dot + 1 );

			parts.m_name = leaf.substr( 0, dot );
			return !parts.m_name.empty( ) && !parts.m_folder.empty( );
		}

		// a file of a tree being written.
		struct tree_file_t {
			std::string       m_name;
			const vpk_file_t* m_file;
		};

		void write_entry( std::string& out, const tree_file_t& entry ) {
			const vpk_file_t& file = *entry.m_file;
			write_string( out, entry.m_name );
			write_value< std::uint32_t >( out, file.m_crc );
			write_value< std::uint16_t >( out, 0 );  // preload bytes
			write_value< std::uint16_t >( out, 0 );  // archive 0
			write_value< std::uint32_t >( out, file.m_offset );
			write_value< std::uint32_t >( out, file.m_size );
			write_value< std::uint16_t >( out, sdk::vpk_entry_end );
		}
	}

	bool read_vpk_header( const std::string& bytes, vpk_header_t& header ) {
		std::size_t   at{ };
		std::uint32_t signature{ };
		bool          read = read_value( bytes, at, signature );
		read               = read && read_value( bytes, at, header.m_version );
		read               = read && read_value( bytes, at, header.m_tree_size );
		if( !read || signature != sdk::vpk_mark )
			return false;

		if( header.m_version != 1 && header.m_version != 2 )
			return false;

		header.m_size = header.m_version == 1 ? sdk::vpk_header_v1_size : sdk::vpk_header_v2_size;
		return true;
	}

	bool read_vpk_directory( const std::string& bytes, std::vector< vpk_file_t >& files ) {
		files.clear( );
		vpk_header_t header;
		if( !read_vpk_header( bytes, header ) )
			return false;

		const std::size_t start = header.m_size;
		const std::size_t end   = start + header.m_tree_size;
		if( end > bytes.size( ) )
			return false;

		tree_reader_t reader{ bytes, start, end, files };
		return reader.read_tree( );
	}

	bool read_vpk_tree( const std::string& path, std::string& bytes, vpk_header_t& header ) {
		// a VPK's directory lists every file it holds: a big texture pack's is a few megabytes.
		constexpr std::size_t max_directory{ 64 * 1024 * 1024 };

		if( !read_file_part( path, 0, sdk::vpk_header_v2_size, bytes ) )
			return false;

		if( !read_vpk_header( bytes, header ) || header.m_tree_size > max_directory )
			return false;

		// the tree goes on past what was read with the header.
		const std::size_t length = header.m_size + header.m_tree_size;

		if( length <= bytes.size( ) )
			return true;

		return read_file_part( path, 0, length, bytes ) && bytes.size( ) == length;
	}

	std::string write_vpk_directory( const std::vector< vpk_file_t >& files ) {
		// extension, then folder, then the files in it, each level sorted.
		std::map< std::string, std::map< std::string, std::vector< tree_file_t > > > tree;
		for( const vpk_file_t& file : files ) {
			path_parts_t parts;
			if( !split_path( file.m_path, parts ) )
				return { };

			tree[ parts.m_extension ][ parts.m_folder ].push_back( { parts.m_name, &file } );
		}

		// each level ends with an empty string.
		std::string body;
		for( const auto& [ extension, folders ] : tree ) {
			write_string( body, extension );
			for( const auto& [ folder, entries ] : folders ) {
				write_string( body, folder );
				for( const tree_file_t& entry : entries )
					write_entry( body, entry );

				body.push_back( '\0' );
			}

			body.push_back( '\0' );
		}

		body.push_back( '\0' );

		// the header, then the tree.
		std::string out;
		write_value< std::uint32_t >( out, sdk::vpk_mark );
		write_value< std::uint32_t >( out, 1 );
		write_value< std::uint32_t >( out, static_cast< std::uint32_t >( body.size( ) ) );
		out += body;

		return out;
	}
}
