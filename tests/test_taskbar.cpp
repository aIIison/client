#include "tests.h"

#include "files.h"
#include "linux_build.h"
#include "taskbar.h"
#include "test_support.h"

#include <cstdint>
#include <string>

namespace p2sr::tests {
	namespace {
		// appends a number the way a shortcut's file has it, lowest byte first.
		void add_number( std::string& bytes, std::uint32_t value, int size ) {
			for( int index = 0; index < size; ++index )
				bytes += static_cast< char >( value >> ( index * 8 ) );
		}

		// one step of the way to a file, after its length.
		void add_step( std::string& way, const std::string& step ) {
			add_number( way, static_cast< std::uint32_t >( step.size( ) + 2 ), 2 );
			way += step;
		}

		// a folder or a file by its name, without its size and date; the name's end keeps the length even.
		std::string named_step( char kind, const std::string& name ) {
			return kind + std::string( 11, '\0' ) + name + std::string( 2 - name.size( ) % 2, '\0' );
		}

		// the smallest shortcut Windows reads, to C:\<folder>\<program> (the public Shell Link format, MS-SHLLINK): a
		// header, the way to the program and the arguments.
		std::string shortcut( const char* folder, const char* program, const std::string& arguments ) {
			constexpr std::uint32_t has_way{ 0x1 };
			constexpr std::uint32_t has_arguments{ 0x20 };
			constexpr std::uint32_t is_unicode{ 0x80 };
			constexpr std::size_t   header_size{ 0x4c };

			// the header, with the format's class ID.
			std::string bytes;
			add_number( bytes, header_size, 4 );
			bytes += std::string{ "\x01\x14\x02\0\0\0\0\0\xc0\0\0\0\0\0\0\x46", 16 };
			add_number( bytes, has_way | is_unicode | ( arguments.empty( ) ? 0 : has_arguments ), 4 );
			bytes.resize( header_size, '\0' );
			bytes[ 0x3c ] = 1;  // shown as a normal window

			// the way: This PC, the drive, the folder and the program.
			std::string way;
			add_step( way, "\x1f\x50\xe0\x4f\xd0\x20\xea\x3a\x69\x10\xa2\xd8\x08" + std::string{ "\0\x2b\x30\x30\x9d", 5 } );
			add_step( way, "/C:\\" + std::string( 19, '\0' ) );
			add_step( way, named_step( 0x31, folder ) );
			add_step( way, named_step( 0x32, program ) );
			add_number( way, 0, 2 );

			add_number( bytes, static_cast< std::uint32_t >( way.size( ) ), 2 );
			bytes += way;

			// the arguments, after their length.
			if( !arguments.empty( ) )
				add_number( bytes, static_cast< std::uint32_t >( arguments.size( ) ), 2 );

			for( const char letter : arguments )
				add_number( bytes, static_cast< std::uint8_t >( letter ), 2 );

			add_number( bytes, 0, 4 );
			return bytes;
		}

		struct pin_t {
			const char* m_name;
			std::string m_bytes;
		};

		// a pin of the client gets the app ID, once. one with arguments (the safe mode's), one of another client and one
		// of Portal 2 itself stay as they are, byte for byte.
		bool test_claim_pins( ) {
			const TempFolder  folder{ "pins" };
			const std::string program = "C:\\p2sr test\\p2sr.exe";
			const pin_t       own{ "own.lnk", shortcut( "p2sr test", "p2sr.exe", { } ) };

			const pin_t others[]{
			    { "safe_mode.lnk", shortcut( "p2sr test", "p2sr.exe", "-p2sr_safe" ) },
			    { "another_client.lnk", shortcut( "another", "p2sr.exe", { } ) },
			    { "portal2.lnk", shortcut( "p2sr test", "portal2.exe", { } ) },
			};

			if( !write_file( folder.file( own.m_name ), own.m_bytes ) )
				return false;

			for( const pin_t& other : others )
				if( !write_file( folder.file( other.m_name ), other.m_bytes ) )
					return false;

			// the second time it has one.
			const int pins = os::linux_build ? 0 : 1;
			if( os::claim_pins( folder.path( ), program ) != pins || os::claim_pins( folder.path( ), program ) != 0 )
				return false;

			const bool changed = read_text( folder.file( own.m_name ) ) != own.m_bytes;
			if( changed == os::linux_build )
				return false;

			for( const pin_t& other : others )
				if( read_text( folder.file( other.m_name ) ) != other.m_bytes )
					return false;

			return true;
		}

		// what isn't a window, or a folder, is refused.
		bool test_taskbar_refusals( ) {
			return !os::claim_window( nullptr, "C:\\p2sr.exe" ) && os::claim_pins( "", "C:\\p2sr.exe" ) == 0;
		}

		constexpr test_t tests[]{
		    { "claim_pins", test_claim_pins },
		    { "taskbar_refusals", test_taskbar_refusals },
		};
	}

	test_table_t taskbar_tests( ) noexcept {
		return make_table( tests );
	}
}
