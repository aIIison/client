#include "tests.h"

// the seeded memory/ code builds on Windows only until #17 ports it; see
// src/memory/sources.cmake, which defines P2SR_MEMORY_TESTS.
#if defined( P2SR_MEMORY_TESTS )

#include "address.h"
#include "hook.h"
#include "pattern.h"
#include "stack.h"
#include "x86.h"

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		volatile int                hook_marker = 0;
		__declspec( noinline ) void original( ) {
			hook_marker = 1;
		}
		__declspec( noinline ) void replacement( ) {
			hook_marker = 2;
		}

		bool test_hook_chain( ) {
			void*   table[ 1 ] = { reinterpret_cast< void* >( &original ) };
			VmtHook hook;
			if( !hook.install( &table[ 0 ], reinterpret_cast< void* >( &replacement ) ) )
				return false;
			if( table[ 0 ] != reinterpret_cast< void* >( &replacement ) || hook.previous( ) != reinterpret_cast< void* >( &original ) )
				return false;
			table[ 0 ] = reinterpret_cast< void* >( &original );  // simulate a later owner replacing our method.
			if( hook.remove( ) )
				return false;  // must not overwrite the later owner.
			return table[ 0 ] == reinterpret_cast< void* >( &original );
		}

		bool test_address_and_stack_frame( ) {
			std::uintptr_t frame[ 5 ]{ };
			frame[ 0 ] = reinterpret_cast< std::uintptr_t >( &frame[ 3 ] );
			frame[ 1 ] = reinterpret_cast< std::uintptr_t >( &original );
			frame[ 2 ] = 0x12345678u;

			const Address address( frame );
			const Stack   stack( address );
			return address.add( sizeof( std::uintptr_t ) ).to< std::uintptr_t >( ) == frame[ 1 ] &&
			       stack.ReturnAddress( ).as< void* >( ) == reinterpret_cast< void* >( &original ) &&
			       stack.arg( 0 ).to< std::uintptr_t >( ) == frame[ 2 ] && stack.next( ).as< std::uintptr_t >( ) == frame[ 0 ];
		}

		bool test_relative_call_encoding( ) {
			std::uint8_t  instruction[ 5 ]{ };
			const Address call( instruction );
			const auto    encoded = x86::relative_call( call, call.add( 0x105 ) );
			if( encoded.size( ) != 5 || encoded[ 0 ] != 0xe8 )
				return false;
			std::int32_t displacement = 0;
			std::memcpy( &displacement, encoded.data( ) + 1, sizeof( displacement ) );
			std::memcpy( instruction, encoded.data( ), encoded.size( ) );
			if( displacement != 0x100 || call.call_target( ) != call.add( 0x105 ) )
				return false;

			// any other instruction at the site yields no target.
			instruction[ 0 ] = 0xe9;
			return !call.call_target( );
		}

		bool test_pattern_scanner( ) {
			const std::uint8_t bytes[]{ 0x10, 0x48, 0x8b, 0x42, 0x20, 0x90 };
			const auto         signature = pattern::parse( "48 8B ? 20" );
			const auto         match     = pattern::find( Address( bytes ), sizeof( bytes ), signature );

			// malformed tokens must fail closed instead of weakening a signature.
			if( match.as< const std::uint8_t* >( ) != bytes + 1 || !pattern::parse( "48 nope 20" ).empty( ) )
				return false;

			// construct a minimal mapped PE image to exercise uniqueness checks.
			std::vector< std::uint8_t > image( 512 );
			auto*                       dos = reinterpret_cast< IMAGE_DOS_HEADER* >( image.data( ) );
			dos->e_magic                    = IMAGE_DOS_SIGNATURE;
			dos->e_lfanew                   = sizeof( IMAGE_DOS_HEADER );
			auto* nt                        = reinterpret_cast< IMAGE_NT_HEADERS32* >( image.data( ) + dos->e_lfanew );
			nt->Signature                   = IMAGE_NT_SIGNATURE;
			nt->OptionalHeader.Magic        = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
			nt->OptionalHeader.SizeOfImage  = static_cast< DWORD >( image.size( ) );

			const std::uint8_t unique_bytes[]{ 0xde, 0xad, 0x11, 0xef };
			std::memcpy( image.data( ) + 256, unique_bytes, sizeof( unique_bytes ) );
			const Address base{ image.data( ) };
			if( pattern::find_unique( base, "DE AD ? EF" ) != base.add( 256 ) )
				return false;

			// the same signature appearing twice must be rejected as ambiguous.
			std::memcpy( image.data( ) + 384, unique_bytes, sizeof( unique_bytes ) );
			return !pattern::find_unique( base, "DE AD ? EF" );
		}

		bool test_call_site_patch( ) {
			auto* memory = static_cast< unsigned char* >( VirtualAlloc( nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE ) );
			if( !memory )
				return false;
			const std::vector< std::uint8_t > expected{ 0xff, 0x15, 1, 2, 3, 4 };
			std::memcpy( memory, expected.data( ), expected.size( ) );
			CallSitePatch patch;
			const bool    installed = patch.install( memory, expected, reinterpret_cast< void* >( &replacement ) );
			const bool    encoded   = installed && memory[ 0 ] == 0xe8 && memory[ 5 ] == 0x90;
			const bool    removed   = patch.remove( ) && std::memcmp( memory, expected.data( ), expected.size( ) ) == 0;
			VirtualFree( memory, 0, MEM_RELEASE );
			return installed && encoded && removed;
		}

		bool test_call_site_chain( ) {
			auto* memory = static_cast< unsigned char* >( VirtualAlloc( nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE ) );
			if( !memory )
				return false;
			const std::vector< std::uint8_t > expected{ 0xff, 0x15, 1, 2, 3, 4 };
			const std::uint8_t                later_owner[]{ 0xe9, 5, 6, 7, 8, 0x90 };
			std::memcpy( memory, expected.data( ), expected.size( ) );
			CallSitePatch patch;
			const bool    installed = patch.install( memory, expected, reinterpret_cast< void* >( &replacement ) );

			// a later owner must survive p2sr removal byte-for-byte.
			std::memcpy( memory, later_owner, sizeof( later_owner ) );
			const bool preserved = !patch.remove( ) && std::memcmp( memory, later_owner, sizeof( later_owner ) ) == 0;
			VirtualFree( memory, 0, MEM_RELEASE );
			return installed && preserved;
		}

		constexpr test_t tests[]{
		    { "address", test_address_and_stack_frame },
		    { "relative_call", test_relative_call_encoding },
		    { "pattern", test_pattern_scanner },
		    { "hook", test_hook_chain },
		    { "callsite", test_call_site_patch },
		    { "callsite_chain", test_call_site_chain },
		};
	}

	test_table_t memory_tests( ) noexcept {
		return make_table( tests );
	}
}

#else

namespace p2sr::tests {
	// memory tests go here, in this file only.
	test_table_t memory_tests( ) noexcept {
		return { };
	}
}

#endif
