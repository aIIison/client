#include "files.h"

#include "callback.h"
#include "clock.h"
#include "file_sync.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>

// reading and replacing whole files, and their CRC-32.

namespace p2sr {
	namespace fs = std::filesystem;

	namespace {
		// the CRC-32 of every byte value, with the polynomial's bits in reverse order.
		std::array< std::uint32_t, 256 > make_crc_table( ) noexcept {
			std::array< std::uint32_t, 256 > table{ };

			for( std::uint32_t index = 0; index < 256; ++index ) {
				std::uint32_t value = index;

				for( int bit = 0; bit < 8; ++bit )
					value = ( value & 1 ) ? ( value >> 1 ) ^ 0xedb88320u : value >> 1;

				table[ index ] = value;
			}

			return table;
		}
	}

	std::uint32_t crc32( const void* data, std::size_t size, std::uint32_t crc ) noexcept {
		static const std::array< std::uint32_t, 256 > table = make_crc_table( );
		const auto*                                   bytes = static_cast< const unsigned char* >( data );
		crc                                                 = ~crc;

		for( std::size_t index = 0; index < size; ++index )
			crc = table[ ( crc ^ bytes[ index ] ) & 0xff ] ^ ( crc >> 8 );

		return ~crc;
	}

	bool read_pieces( const std::string& path, take_piece_fn_t take, void* context, std::uint64_t size ) {
		std::ifstream file{ fs::u8path( path ), std::ios::binary };
		if( !file )
			return false;

		// piece by piece, until size bytes or the end.
		char buffer[ 64 * 1024 ];

		while( size > 0 ) {
			const auto wanted = static_cast< std::streamsize >( size < sizeof( buffer ) ? size : sizeof( buffer ) );
			file.read( buffer, wanted );

			const auto count = file.gcount( );
			if( count <= 0 )
				break;

			take( context, buffer, static_cast< std::size_t >( count ) );
			size -= static_cast< std::uint64_t >( count );
		}

		return !file.bad( );
	}

	namespace {
		struct running_crc_t {
			std::uint32_t m_crc{ };

			void add( const void* data, std::size_t size ) noexcept {
				m_crc = crc32( data, size, m_crc );
			}
		};
	}

	bool file_crc32( const std::string& path, std::uint32_t& crc, std::uint64_t size ) {
		running_crc_t running{ };
		const bool    read = read_pieces( path, member_callback< &running_crc_t::add >, &running, size );
		crc                = running.m_crc;

		return read;
	}

	namespace {
		// everything up to the end into out; false when it is more than max bytes, or a read fails.
		bool read_all( std::FILE* file, std::string& out, std::size_t max ) {
			char buffer[ 16 * 1024 ];

			while( const std::size_t count = std::fread( buffer, 1, sizeof( buffer ), file ) ) {
				if( count > max - out.size( ) )
					return false;

				out.append( buffer, count );
			}

			return std::ferror( file ) == 0;
		}
	}

	bool read_file( const std::string& path, std::string& out, std::size_t max ) {
		out.clear( );
		std::FILE* file = os::open_shared( path );
		if( !file )
			return false;

		const bool whole = read_all( file, out, max );
		std::fclose( file );

		if( !whole )
			out.clear( );

		return whole;
	}

	bool read_file_part( const std::string& path, std::size_t offset, std::size_t size, std::string& out ) {
		out.clear( );
		std::FILE* file = os::open_shared( path );
		if( !file )
			return false;

		out.resize( size );
		const bool there = std::fseek( file, static_cast< long >( offset ), SEEK_SET ) == 0;
		out.resize( there ? std::fread( out.data( ), 1, size, file ) : 0 );

		const bool read = there && std::ferror( file ) == 0;
		std::fclose( file );

		return read;
	}

	bool file_exists( const std::string& path ) {
		std::error_code error;
		return fs::is_regular_file( fs::u8path( path ), error );
	}

	bool remove_file( const std::string& path ) {
		std::error_code error;
		fs::remove( fs::u8path( path ), error );

		return !error;
	}

	own_file_t read_own_file( const std::string& path, std::string& out ) {
		constexpr int                       tries{ 10 };
		constexpr std::chrono::milliseconds pause{ 50 };

		for( int attempt = 0; attempt < tries; ++attempt ) {
			if( attempt > 0 )
				std::this_thread::sleep_for( pause );

			if( read_file( path, out ) )
				return own_file_t::read;

			std::error_code error;
			if( !fs::exists( fs::u8path( path ), error ) && !error )
				return own_file_t::missing;
		}

		return own_file_t::locked;
	}

	namespace {
		// over the file that has the name. Windows refuses that while an antivirus still reads that file from the save
		// before, for some milliseconds, so it is tried again for about a tenth of a second.
		bool rename_over( const fs::path& from, const fs::path& to ) {
			constexpr int                       tries{ 10 };
			constexpr std::chrono::milliseconds pause{ 10 };

			std::error_code error;
			fs::rename( from, to, error );

			for( int attempt = 1; attempt < tries && error == std::errc::permission_denied; ++attempt ) {
				std::this_thread::sleep_for( pause );
				fs::rename( from, to, error );
			}

			return !error;
		}

		enum class write_t : std::uint8_t {
			plain,
			durable,
			secret
		};

		bool write_replacing( const std::string& path, const std::string& text, write_t how ) {
			const fs::path target    = fs::u8path( path );
			fs::path       temporary = target;
			temporary += ".tmp";

			std::ofstream file{ temporary, std::ios::binary | std::ios::trunc };
			if( !file )
				return false;

			// a secret isn't written before nobody else can read it.
			if( how == write_t::secret ) {
				constexpr fs::perms owner_only = fs::perms::owner_read | fs::perms::owner_write;

				std::error_code error;
				fs::permissions( temporary, owner_only, error );
				if( error )
					return false;
			}

			// write the text beside the file. a full disk may show only as it is closed.
			file.write( text.data( ), static_cast< std::streamsize >( text.size( ) ) );
			file.close( );

			// for a durable write it has to be on the disk before it gets the file's name.
			const bool durable = how == write_t::durable;
			const bool written = file && ( !durable || os::sync_file( temporary.u8string( ) ) );

			// put it in the file's place. one that didn't get there doesn't stay.
			if( !written || !rename_over( temporary, target ) ) {
				std::error_code ignored;
				fs::remove( temporary, ignored );

				return false;
			}

			// the new name is in the folder, which has to reach the disk too.
			if( durable ) {
				const fs::path folder = target.parent_path( );
				os::sync_file( folder.empty( ) ? "." : folder.u8string( ) );
			}

			return true;
		}
	}

	bool write_file( const std::string& path, const std::string& text ) {
		return write_replacing( path, text, write_t::plain );
	}

	bool write_file_durable( const std::string& path, const std::string& text ) {
		return write_replacing( path, text, write_t::durable );
	}

	bool write_private_file( const std::string& path, const std::string& text ) {
		return write_replacing( path, text, write_t::secret );
	}

	std::string move_aside( const std::string& path ) {
		const fs::path file = fs::u8path( path );

		// the first name that is free; two in one second get a number.
		for( int number = 0; number <= 100; ++number ) {
			const std::string suffix = number ? "-" + std::to_string( number ) : std::string{ };
			fs::path          target = file;
			target += ".corrupt-" + std::to_string( unix_time( ) ) + suffix;

			std::error_code error;
			if( fs::exists( target, error ) )
				continue;

			fs::rename( file, target, error );
			return error ? std::string{ } : target.u8string( );
		}

		return { };
	}
}
