#include "tests.h"

#include "abi.h"
#include "address.h"
#include "fake_image.h"
#include "hook.h"
#include "image.h"
#include "module.h"
#include "os.h"
#include "pattern.h"
#include "stack.h"
#include "vmt.h"
#include "x86.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		volatile int hook_marker = 0;

		// the game's method and our hook. never inlined: the test is about where they are.
		__noinline void original( ) {
			hook_marker = 1;
		}

		__noinline void replacement( ) {
			hook_marker = 2;
		}

		bool test_hook_chain( ) {
			void*   table[ 1 ] = { reinterpret_cast< void* >( &original ) };
			VmtHook hook;
			if( !hook.install( &table[ 0 ], reinterpret_cast< void* >( &replacement ) ) )
				return false;

			if( table[ 0 ] != reinterpret_cast< void* >( &replacement ) ||
			    hook.previous( ) != reinterpret_cast< void* >( &original ) )
				return false;

			// a later owner replaced our method: removing ours must not
			// overwrite it.
			table[ 0 ] = reinterpret_cast< void* >( &original );
			return !hook.remove( ) && table[ 0 ] == reinterpret_cast< void* >( &original );
		}

		bool test_address_and_stack_frame( ) {
			std::uintptr_t frame[ 5 ]{ };
			frame[ 0 ] = reinterpret_cast< std::uintptr_t >( &frame[ 3 ] );
			frame[ 1 ] = reinterpret_cast< std::uintptr_t >( &original );
			frame[ 2 ] = 0x12345678u;

			const Address address( frame );
			const Stack   stack( address );

			return address.add( sizeof( std::uintptr_t ) ).to< std::uintptr_t >( ) == frame[ 1 ] &&
			       stack.return_address( ).as< void* >( ) == reinterpret_cast< void* >( &original ) &&
			       stack.arg( 0 ).to< std::uintptr_t >( ) == frame[ 2 ] &&
			       stack.next( ).as< std::uintptr_t >( ) == frame[ 0 ];
		}

		bool test_relative_call_encoding( ) {
			std::uint8_t  instruction[ 5 ]{ };
			const Address call( instruction );

			const auto encoded = x86::relative_call( call, call.add( 0x105 ) );
			if( encoded.size( ) != 5 || encoded[ 0 ] != x86::call_rel32 )
				return false;

			std::int32_t displacement = 0;
			std::memcpy( &displacement, encoded.data( ) + 1, sizeof( displacement ) );
			std::memcpy( instruction, encoded.data( ), encoded.size( ) );

			if( displacement != 0x100 || call.call_target( ) != call.add( 0x105 ) )
				return false;

			// a target further away than a signed 32-bit distance, as between a
			// Linux library and the executable, is reached by wrapping around.
			const auto far = x86::relative_call( Address{ std::uintptr_t{ 0xf7000000u } },
			                                     Address{ std::uintptr_t{ 0x56000000u } } );
			if( far.size( ) != 5 )
				return false;

			std::int32_t wrapped{ };
			std::memcpy( &wrapped, far.data( ) + 1, sizeof( wrapped ) );
			if( static_cast< std::uint32_t >( wrapped ) != 0x5efffffbu )
				return false;

			// any other instruction at the site yields no target.
			instruction[ 0 ] = x86::jmp_rel32;
			return !call.call_target( );
		}

		// a minimal mapped ELF image with two PT_LOAD segments and a gap
		// between them, as ld.so leaves one between a code and a data segment.
		std::vector< std::uint8_t > make_elf_image( ) {
			std::vector< std::uint8_t > image( 512 );
			image::elf_header_t         header{ };
			std::memcpy( header.m_ident, image::elf_magic, sizeof( image::elf_magic ) );
			header.m_ident[ 4 ]           = image::elf_class32;
			header.m_program_headers      = sizeof( image::elf_header_t );
			header.m_program_header_size  = sizeof( image::elf_program_header_t );
			header.m_program_header_count = 3;
			std::memcpy( image.data( ), &header, sizeof( header ) );

			image::elf_program_header_t segments[ 3 ]{ };
			segments[ 0 ].m_type            = image::elf_load;
			segments[ 0 ].m_virtual_address = 0;
			segments[ 0 ].m_memory_size     = 256;
			segments[ 0 ].m_flags           = image::elf_read | image::elf_execute;
			segments[ 1 ].m_type            = 6;  // PT_PHDR: not loaded on its own
			segments[ 1 ].m_virtual_address = 52;
			segments[ 1 ].m_memory_size     = sizeof( segments );
			segments[ 2 ].m_type            = image::elf_load;
			segments[ 2 ].m_virtual_address = 384;
			segments[ 2 ].m_memory_size     = 128;
			segments[ 2 ].m_flags           = image::elf_read | image::elf_write;
			std::memcpy( image.data( ) + header.m_program_headers, segments, sizeof( segments ) );

			return image;
		}

		// wildcards at a signature's start need their bytes in the range too.
		bool leading_wildcards_found( ) {
			const std::uint8_t bytes[]{ 0x48, 0x10, 0x20, 0x48, 0x90 };
			const auto         signature = pattern::parse( "? ? 48" );

			return pattern::find( Address( bytes ), sizeof( bytes ), signature ).as< const std::uint8_t* >( ) == bytes + 1 &&
			       !pattern::find( Address( bytes ), 3, signature );
		}

		// the search looks at 16 places at once, so it has to find a signature wherever it stands: before, across and after
		// such a step, and up to the range's very end. the same bytes stand everywhere else too, but never all of them.
		bool found_at_every_place( ) {
			constexpr std::size_t       length{ 80 };
			constexpr std::uint8_t      code[]{ 0x55, 0x8B, 0x10, 0xEC };
			const pattern::bytes_t      signature = pattern::parse( "? 55 8B ? EC ?" );
			constexpr std::size_t       size{ 6 };
			std::vector< std::uint8_t > bytes( length );

			for( std::size_t place = 0; place + size <= length; ++place ) {
				for( std::size_t index = 0; index < length; ++index )
					bytes[ index ] = index % 2 ? 0x55 : 0xEC;

				std::copy( std::begin( code ), std::end( code ), bytes.begin( ) + place + 1 );

				const Address start( bytes.data( ) );
				if( pattern::find( start, length, signature ) != start.add( place ) )
					return false;

				// one byte less, and it no longer fits.
				if( pattern::find( start, place + size - 1, signature ) )
					return false;
			}

			return true;
		}

		bool test_pattern_scanner( ) {
			const std::uint8_t bytes[]{ 0x10, 0x48, 0x8b, 0x42, 0x20, 0x90 };
			const auto         signature = pattern::parse( "48 8B ? 20" );
			const auto         match     = pattern::find( Address( bytes ), sizeof( bytes ), signature );

			// malformed tokens must fail closed instead of weakening a signature.
			if( match.as< const std::uint8_t* >( ) != bytes + 1 || !pattern::parse( "48 nope 20" ).empty( ) )
				return false;

			if( !leading_wildcards_found( ) || !found_at_every_place( ) )
				return false;

			// construct a minimal mapped PE image to exercise uniqueness checks.
			std::vector< std::uint8_t > image = make_pe_image( 512 );
			const std::uint8_t          unique_bytes[]{ 0xde, 0xad, 0x11, 0xef };
			std::memcpy( image.data( ) + 256, unique_bytes, sizeof( unique_bytes ) );

			const Address base{ image.data( ) };
			if( pattern::find_unique( base, "DE AD ? EF" ) != base.add( 256 ) )
				return false;

			// the same signature appearing twice must be rejected as ambiguous.
			std::memcpy( image.data( ) + 384, unique_bytes, sizeof( unique_bytes ) );
			return !pattern::find_unique( base, "DE AD ? EF" );
		}

		// an ELF image is scanned per loaded segment, never in the gaps between
		// them, and a match in each of two segments is still ambiguous.
		bool test_elf_pattern_scanner( ) {
			std::vector< std::uint8_t > image = make_elf_image( );
			const Address               base{ image.data( ) };
			if( pattern::image_size( base ) != 512 || image::format( base ) != image::format_t::elf )
				return false;

			const std::uint8_t unique_bytes[]{ 0xde, 0xad, 0x11, 0xef };
			// the gap isn't mapped in a real image.
			std::memcpy( image.data( ) + 300, unique_bytes, sizeof( unique_bytes ) );
			if( pattern::find_unique( base, "DE AD ? EF" ) )
				return false;

			std::memcpy( image.data( ) + 200, unique_bytes, sizeof( unique_bytes ) );
			if( pattern::find_unique( base, "DE AD ? EF" ) != base.add( 200 ) )
				return false;

			std::memcpy( image.data( ) + 400, unique_bytes, sizeof( unique_bytes ) );
			return !pattern::find_unique( base, "DE AD ? EF" );
		}

		// sections come from the image's own headers in both formats.
		bool test_image_sections( ) {
			std::vector< std::uint8_t > pe = make_pe_image( 512 );
			image::sections_t           sections{ };
			if( !image::sections( Address{ pe.data( ) }, sections ) || sections.m_count != 1 )
				return false;

			const image::section_t& text = sections.m_sections[ 0 ];
			if( std::strcmp( text.m_name, ".text" ) != 0 || text.m_base != Address{ pe.data( ) + 0x100 } ||
			    text.m_size != 0x80 || text.m_protection != os::protection_t::read_execute )
				return false;

			std::vector< std::uint8_t > elf = make_elf_image( );
			if( !image::sections( Address{ elf.data( ) }, sections ) || sections.m_count != 2 )
				return false;

			const image::section_t& code = sections.m_sections[ 0 ];
			const image::section_t& data = sections.m_sections[ 1 ];
			if( code.m_base != Address{ elf.data( ) } || code.m_size != 256 ||
			    code.m_protection != os::protection_t::read_execute || data.m_base != Address{ elf.data( ) + 384 } ||
			    data.m_size != 128 || data.m_protection != os::protection_t::read_write )
				return false;

			// anything else is no image at all.
			const std::uint8_t junk[ 64 ]{ };
			return image::format( Address{ junk } ) == image::format_t::none && !image::size( Address{ junk } ) &&
			       !image::sections( Address{ junk }, sections );
		}

		// an import's slot is found by its name in any library's list, and
		// an ordinal import or a missing name finds none.
		bool test_pe_import( ) {
			std::vector< std::uint8_t > pe    = make_pe_image( 1024 );
			auto*                       nt    = reinterpret_cast< image::pe_nt_headers_t* >( pe.data( ) + sizeof( image::pe_dos_header_t ) );
			nt->m_file.m_optional_header_size = image::pe_import_directory + 8;

			const auto put = [ & ]( std::size_t at, const void* data, std::size_t size ) {
				std::memcpy( pe.data( ) + at, data, size );
			};

			const std::uint32_t directory = 0x200;
			put( reinterpret_cast< std::uint8_t* >( &nt->m_optional ) - pe.data( ) + image::pe_import_directory,
			     &directory, sizeof( directory ) );

			const image::pe_import_descriptor_t library{ 0x240, 0, 0, 0x280, 0x260 };
			put( 0x200, &library, sizeof( library ) );
			const std::uint32_t names[ 4 ]{ image::pe_import_ordinal | 5, 0x2a0, 0x2c0, 0 };
			put( 0x240, names, sizeof( names ) );
			put( 0x280, "KERNEL32.dll", 13 );
			put( 0x2a2, "LoadLibraryA", 13 );
			put( 0x2c2, "GetProcAddress", 15 );

			const Address base{ pe.data( ) };
			return image::pe_import( base, "GetProcAddress" ) == base.add( 0x268 ).as< void** >( ) &&
			       image::pe_import( base, "LoadLibraryA" ) == base.add( 0x264 ).as< void** >( ) &&
			       !image::pe_import( base, "FreeLibrary" ) &&
			       !image::pe_import( Address{ make_elf_image( ).data( ) }, "GetProcAddress" );
		}

		struct module_search_t {
			std::uintptr_t m_base;
			std::size_t    m_size;
			bool           m_found;
		};

		bool find_by_base( const os::module_info_t& module, void* data ) {
			auto& search = *static_cast< module_search_t* >( data );
			if( module.m_base != search.m_base )
				return true;

			search.m_size  = module.m_size;
			search.m_found = true;

			return false;
		}

		// Module reads the running executable the same way the OS reports it:
		// a PE image on Windows, an ELF image on Linux.
		bool test_module_self( ) {
			const Module self = Module::containing( reinterpret_cast< const void* >( &test_module_self ) );
			if( !self || !self.contains( Address{ reinterpret_cast< const void* >( &test_module_self ) } ) )
				return false;

			module_search_t listed{ self.base( ).as< std::uintptr_t >( ), 0, false };
			os::for_each_module( &find_by_base, &listed );

			if( !listed.m_found || listed.m_size != self.size( ) )
				return false;

			// the code of this test sits in exactly one executable section.
			const image::sections_t sections = self.sections( );
			std::size_t             holding{ };
			for( std::size_t index = 0; index < sections.m_count; ++index ) {
				const image::section_t& section = sections.m_sections[ index ];
				const auto              address = reinterpret_cast< std::uintptr_t >( &test_module_self );
				if( address >= section.m_base.as< std::uintptr_t >( ) &&
				    address - section.m_base.as< std::uintptr_t >( ) < section.m_size )
					holding += os::executable( section.m_protection ) ? 1 : 100;
			}

			if( holding != 1 )
				return false;

			// the path is the executable's, with '/' separators on every OS.
			const std::string path = self.path( );
			return !path.empty( ) && path == os::executable_path( ) && path.find( '\\' ) == std::string::npos &&
			       Module{ path.c_str( ) }.base( ) == self.base( );
		}

		bool test_call_site_patch( ) {
			auto* memory =
			    static_cast< unsigned char* >( os::allocate_pages( 64, os::protection_t::read_write_execute ) );
			if( !memory )
				return false;

			const std::vector< std::uint8_t > expected{ x86::operand_group, x86::call_absolute, 1, 2, 3, 4 };
			std::memcpy( memory, expected.data( ), expected.size( ) );
			CallSitePatch patch;
			const bool    installed = patch.install( memory, expected, reinterpret_cast< void* >( &replacement ) );
			const bool    encoded   = installed && memory[ 0 ] == x86::call_rel32 && memory[ 5 ] == x86::nop;
			const bool    removed   = patch.remove( ) && std::memcmp( memory, expected.data( ), expected.size( ) ) == 0;
			os::free_pages( memory, 64 );

			return installed && encoded && removed;
		}

		bool test_call_site_chain( ) {
			auto* memory =
			    static_cast< unsigned char* >( os::allocate_pages( 64, os::protection_t::read_write_execute ) );
			if( !memory )
				return false;

			const std::vector< std::uint8_t > expected{ x86::operand_group, x86::call_absolute, 1, 2, 3, 4 };
			const std::uint8_t                later_owner[]{ x86::jmp_rel32, 5, 6, 7, 8, x86::nop };
			std::memcpy( memory, expected.data( ), expected.size( ) );
			CallSitePatch patch;
			const bool    installed = patch.install( memory, expected, reinterpret_cast< void* >( &replacement ) );

			// a later owner must survive p2sr removal byte-for-byte.
			std::memcpy( memory, later_owner, sizeof( later_owner ) );
			const bool preserved = !patch.remove( ) && std::memcmp( memory, later_owner, sizeof( later_owner ) ) == 0;
			os::free_pages( memory, 64 );

			return installed && preserved;
		}

		// a patch on a read-only code page leaves the page as it found it.
		bool test_byte_patch_protection( ) {
			const std::size_t page   = os::page_size( );
			auto*             memory = static_cast< unsigned char* >( os::allocate_pages( page, os::protection_t::read_write ) );
			if( !memory )
				return false;

			const std::vector< std::uint8_t > expected{ x86::je_rel8, 16 };
			const std::vector< std::uint8_t > patched{ x86::jmp_rel8, 16 };
			std::memcpy( memory, expected.data( ), expected.size( ) );

			os::protection_t old_protection{ };
			os::region_t     region{ };
			bool             passed = os::protect( memory, page, os::protection_t::read_execute, &old_protection ) &&
			              old_protection == os::protection_t::read_write;

			BytePatch patch;
			passed = passed && patch.install( memory, expected, patched ) && memory[ 0 ] == x86::jmp_rel8 &&
			         os::query( memory, region ) && region.m_protection == os::protection_t::read_execute;
			passed = passed && patch.remove( ) && memory[ 0 ] == x86::je_rel8 && os::query( memory, region ) &&
			         region.m_protection == os::protection_t::read_execute;

			os::free_pages( memory, page );
			return passed;
		}

		// hooks and unhooks one method over and over for a moment; false once the entry isn't what it should be. by
		// time, not rounds, as one is far slower on Linux.
		bool hook_again( void** method ) {
			const auto end = std::chrono::steady_clock::now( ) + std::chrono::milliseconds{ 300 };

			while( std::chrono::steady_clock::now( ) < end ) {
				VmtHook hook;
				if( !hook.install( method, reinterpret_cast< void* >( &replacement ) ) || !hook.remove( ) )
					return false;
			}

			return *method == reinterpret_cast< void* >( &original );
		}

		// two threads hook methods on the same read-only page: neither writes while the other protects it again.
		bool test_hooks_on_one_page( ) {
			const std::size_t page  = os::page_size( );
			auto* const       table = static_cast< void** >( os::allocate_pages( page, os::protection_t::read_write ) );
			if( !table )
				return false;

			table[ 0 ] = reinterpret_cast< void* >( &original );
			table[ 1 ] = reinterpret_cast< void* >( &original );

			os::protection_t ignored{ };
			bool             passed = os::protect( table, page, os::protection_t::read, &ignored );
			bool             other{ };

			std::thread thread( [ & ] { other = hook_again( &table[ 1 ] ); } );
			passed = hook_again( &table[ 0 ] ) && passed;
			thread.join( );

			// and the page is read-only again.
			os::region_t region{ };
			passed = passed && other && os::query( table, region ) && region.m_protection == os::protection_t::read;

			os::free_pages( table, page );
			return passed;
		}

		// two slots inside this image's data. unique_slot walks every readable
		// page of the image, so this also covers the unmapped and read-only
		// parts between an ELF image's segments.
		volatile std::uintptr_t g_first_slot{ };
		volatile std::uintptr_t g_second_slot{ };

		bool test_unique_slot( ) {
			const Module self = Module::containing( reinterpret_cast< const void* >( &test_unique_slot ) );

			// a value made at runtime, so no constant in the image repeats it.
			const std::uintptr_t value = reinterpret_cast< std::uintptr_t >( &self ) ^ 0x5a17c0deu;
			g_first_slot               = value;
			g_second_slot              = 0;
			void** const found         = self.unique_slot( Address{ value } );

			// the same value in a second slot makes the slot ambiguous.
			g_second_slot          = value;
			void** const ambiguous = self.unique_slot( Address{ value } );
			g_first_slot           = 0;
			g_second_slot          = 0;

			return found == reinterpret_cast< void** >( const_cast< std::uintptr_t* >( &g_first_slot ) ) && !ambiguous;
		}

		// an object laid out like an engine one: a vtable pointer first, then the
		// virtual methods in declaration order from slot 0.
		class fake_engine_t {
		public:
			virtual int add( int value ) {
				return m_base + value;
			}

			virtual bool flag( bool enabled ) {
				return enabled && m_base == 10;
			}

			virtual void size( int& width, int& height ) {
				width  = m_base;
				height = m_base * 2;
			}

			virtual const char* label( ) {
				return "label";
			}

			int m_base{ 10 };
		};

		// call_virtual passes the object itself and the typed arguments, returns
		// the typed result and takes any integer type for the slot.
		bool test_call_virtual( ) {
			fake_engine_t engine;
			void* const   object = &engine;
			if( call_virtual< int >( object, 0, 5 ) != 15 ||
			    call_virtual< int >( object, static_cast< short >( 0 ), 7 ) != 17 ||
			    call_virtual< int >( object, static_cast< std::ptrdiff_t >( 0 ), 1 ) != 11 )
				return false;

			if( !call_virtual< bool, bool >( object, std::size_t{ 1 }, 1 ) ||
			    call_virtual< bool, bool >( object, 1, 0 ) )
				return false;

			int width = 0, height = 0;
			call_virtual< void, int&, int& >( object, 2, width, height );
			if( width != 10 || height != 20 )
				return false;

			return std::strcmp( call_virtual< const char* >( object, 3 ), "label" ) == 0;
		}

		// a hook and a patch in a module the game unloaded before the client
		// shuts down, as it does at process exit: removing them writes
		// nothing into the gone image and leaves them removed.
		bool test_remove_after_unload( ) {
			void* const library = os::load_library( P2SR_TEST_MOD_LIBRARY );
			auto* const code    = static_cast< std::uint8_t* >( os::library_symbol( library, "p2sr_mod_init" ) );
			if( !code ) {
				os::free_library( library );
				return false;
			}

			VmtHook   hook;
			BytePatch patch;

			if( !( hook.install( reinterpret_cast< void** >( code ), reinterpret_cast< void* >( &replacement ) ) &&
			       patch.install( code + 8, { code[ 8 ] }, { static_cast< std::uint8_t >( code[ 8 ] ^ 0xff ) } ) ) )
				return false;

			os::free_library( library );
			if( os::module_containing( code ) )
				return false;

			return hook.remove( ) && !hook.installed( ) && patch.remove( ) && !patch.installed( );
		}

		constexpr test_t tests[]{
		    { "address", test_address_and_stack_frame },
		    { "relative_call", test_relative_call_encoding },
		    { "pattern", test_pattern_scanner },
		    { "elf_pattern", test_elf_pattern_scanner },
		    { "image_sections", test_image_sections },
		    { "pe_import", test_pe_import },
		    { "module_self", test_module_self },
		    { "hook", test_hook_chain },
		    { "callsite", test_call_site_patch },
		    { "callsite_chain", test_call_site_chain },
		    { "byte_patch_protection", test_byte_patch_protection },
		    { "hooks_on_one_page", test_hooks_on_one_page },
		    { "unique_slot", test_unique_slot },
		    { "call_virtual", test_call_virtual },
		    { "remove_after_unload", test_remove_after_unload },
		};
	}

	const add_tests_t add{ tests };
}
