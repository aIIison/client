#include "tests.h"

#include "abi.h"
#include "display.h"
#include "files.h"
#include "folder_watch.h"
#include "hook.h"
#include "os.h"
#include "shell.h"
#include "test_support.h"
#include "user_data.h"
#include "vmt.h"
#include "window.h"

#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

namespace p2sr::tests {

	// the register thunk's dispatch has C linkage, so it lives outside the
	// anonymous namespace below; P2SR_REGISTER_THUNK declares it.
	P2SR_REGISTER_THUNK( os_test_register_thunk, os_test_register_dispatch )

	namespace {
		std::uintptr_t g_thunk_esp{ };
		std::uintptr_t g_thunk_return{ };
	}

	extern "C" void P2SR_CDECL os_test_register_dispatch( os::registers_t* registers ) {
		g_thunk_esp    = registers->m_esp;
		g_thunk_return = *reinterpret_cast< const std::uintptr_t* >( registers->m_esp );

		// the patched code sees this in eax once the thunk returns.
		registers->m_eax = 0x2a2a2a2a;
	}

	namespace {

		bool test_protection_flags( ) {
			static_assert( os::readable( os::protection_t::read_execute ) && !os::readable( os::protection_t::execute ) );
			static_assert( os::writable( os::protection_t::read_write ) && !os::writable( os::protection_t::read_execute ) );
			static_assert( os::executable( os::protection_t::read_write_execute ) && !os::executable( os::protection_t::read ) );
			return !os::readable( os::protection_t::none ) && !os::writable( os::protection_t::none ) && !os::executable( os::protection_t::none );
		}

		// the code and stack pages the test itself runs on.
		bool test_query( ) {
			os::region_t code{ };
			if( !os::query( reinterpret_cast< const void* >( &test_query ), code ) || !os::executable( code.m_protection ) ||
			    !os::readable( code.m_protection ) )
				return false;

			const int    local = 0;
			os::region_t stack{ };
			if( !os::query( &local, stack ) || !os::writable( stack.m_protection ) )
				return false;

			const auto address = reinterpret_cast< std::uintptr_t >( &local );
			return address >= stack.m_base && address - stack.m_base < stack.m_size;
		}

		// allocate, protect, query and free one page; the old protection
		// restores the page exactly.
		bool test_protect_round_trip( ) {
			const std::size_t page = os::page_size( );
			if( !page || ( page & ( page - 1 ) ) )
				return false;

			auto* memory = static_cast< std::uint8_t* >( os::allocate_pages( page, os::protection_t::read_write ) );
			if( !memory )
				return false;

			memory[ 0 ] = 0xc3;
			os::protection_t old_protection{ };
			os::protection_t restored{ };
			os::region_t     region{ };
			const bool       ok = os::protect( memory + 1, 1, os::protection_t::read, &old_protection ) &&
			                old_protection == os::protection_t::read_write && os::query( memory, region ) &&
			                region.m_protection == os::protection_t::read && region.m_base <= reinterpret_cast< std::uintptr_t >( memory ) &&
			                os::protect( memory, page, old_protection, &restored ) && restored == os::protection_t::read &&
			                os::query( memory + page - 1, region ) && region.m_protection == os::protection_t::read_write &&
			                memory[ 0 ] == 0xc3;

			os::flush_instruction_cache( memory, page );
			os::free_pages( memory, page );
			return ok && !os::protect( nullptr, 1, os::protection_t::read, nullptr ) && !os::allocate_pages( 0, os::protection_t::read );
		}

		// the running executable is found by name, by path and by address.
		bool test_module_lookup( ) {
			const std::string path = os::executable_path( );
			if( path.empty( ) || path.find( '\\' ) != std::string::npos )
				return false;

			const std::uintptr_t self = os::module_containing( reinterpret_cast< const void* >( &test_module_lookup ) );
			const std::string    name = path.substr( path.rfind( '/' ) + 1 );
			if( !self || os::find_module( name.c_str( ) ) != self || os::find_module( path.c_str( ) ) != self || os::module_path( self ) != path )
				return false;

			struct context_t {
				std::uintptr_t m_self;
				std::size_t    m_count;
				bool           m_found;
				bool           m_named;
			} context{ self, 0, false, true };
			os::for_each_module(
			    []( const os::module_info_t& module, void* data ) {
				    auto& state = *static_cast< context_t* >( data );
				    ++state.m_count;
				    state.m_found = state.m_found || ( module.m_base == state.m_self && module.m_size > 0 );
				    state.m_named = state.m_named && module.m_path;
				    return true;
			    },
			    &context );

			// returning false stops the walk.
			std::size_t first_only{ };
			os::for_each_module(
			    []( const os::module_info_t&, void* data ) {
				    ++*static_cast< std::size_t* >( data );
				    return false;
			    },
			    &first_only );

			return context.m_found && context.m_named && context.m_count > 1 && first_only == 1 && !os::find_module( "p2sr_no_such_module" ) &&
			       !os::find_module( nullptr ) && !os::module_containing( nullptr );
		}

		// exactly one of these system libraries is loaded on each OS; its
		// export resolves, and the executable doesn't answer for it. (a
		// Windows export may forward to another DLL, so where the symbol
		// lives isn't checked.)
		bool test_exports_and_libraries( ) {
			struct library_t {
				const char* m_name;
				const char* m_export;
			};
			constexpr library_t candidates[]{
			    { "kernel32.dll", "GetCurrentProcessId" },
			    { "libc.so.6", "getpid" },
			};

			std::size_t loaded{ };
			for( const library_t& candidate : candidates ) {
				const std::uintptr_t base = os::find_module( candidate.m_name );
				if( !base )
					continue;
				++loaded;

				void* const symbol = os::module_export( base, candidate.m_export );
				if( !symbol || os::module_export( base, "p2sr_no_such_export" ) )
					return false;

				// the executable doesn't export the library's function itself.
				const std::uintptr_t self = os::module_containing( reinterpret_cast< const void* >( &test_exports_and_libraries ) );
				if( os::module_export( self, candidate.m_export ) )
					return false;

				// loading a library that is already loaded returns the same image.
				void* const library = os::load_library( os::module_path( base ).c_str( ) );
				if( !library )
					return false;
				const bool same = os::library_symbol( library, candidate.m_export ) == symbol;
				os::free_library( library );
				if( !same )
					return false;
			}

			return loaded == 1 && !os::load_library( "p2sr_no_such_library" ) && !os::load_library( nullptr );
		}

		bool test_thread_id( ) {
			const std::uint32_t id = os::current_thread_id( );
			os::debug_print( "" );
			return id != 0 && id == os::current_thread_id( );
		}

		// a class the compiler lays out with the OS's member-call ABI: this in
		// ecx on MSVC, this as the first stack argument on GCC and Clang.
		class adder_t {
		public:
			virtual int add( int value ) {
				return m_base + value;
			}

			int m_base{ 10 };
		};

		using add_fn_t = int( P2SR_THISCALL* )( void*, int );

		VmtHook  g_add_hook;
		adder_t* g_add_self{ };

		int P2SR_THISCALL_HOOK add_hook( void* self P2SR_EDX, int value ) {
			g_add_self = static_cast< adder_t* >( self );
			return g_add_hook.previous< add_fn_t >( )( self, value ) + 100;
		}

		// a VMT hook on a real compiler-made vtable: the callback convention
		// from abi.h receives this and the argument on both OSes, and the
		// vtable page (read-only data) is restored after the write.
		bool test_member_hook_abi( ) {
			static adder_t adder;
			// read through a volatile pointer, so the compiler can't devirtualize.
			adder_t* volatile pointer = &adder;
			adder_t* const object     = pointer;

			void** const slot = vmt_slot( object, 0 );
			os::region_t before{ };
			if( !slot || !os::query( slot, before ) || object->add( 5 ) != 15 )
				return false;

			if( !g_add_hook.install( slot, reinterpret_cast< void* >( &add_hook ) ) )
				return false;

			const int    hooked  = object->add( 5 );
			const int    called  = call_virtual< int, int >( object, 0, 7 );
			const bool   self    = g_add_self == object;
			const bool   removed = g_add_hook.remove( );
			os::region_t after{ };
			return hooked == 115 && called == 117 && self && removed && object->add( 5 ) == 15 && os::query( slot, after ) &&
			       after.m_protection == before.m_protection;
		}

		// the per-compiler register thunk saves every register, passes them to
		// its dispatch function, and returns with the registers it changed.
		bool test_register_thunk( ) {
			using thunk_fn_t = int( P2SR_CDECL* )( );

			g_thunk_esp     = 0;
			g_thunk_return  = 0;
			const int  eax  = reinterpret_cast< thunk_fn_t >( &os_test_register_thunk )( );
			const auto self = os::module_containing( reinterpret_cast< const void* >( &test_register_thunk ) );
			return eax == 0x2a2a2a2a && g_thunk_esp && os::module_containing( reinterpret_cast< const void* >( g_thunk_return ) ) == self;
		}

		// a default is set once and never replaces a value already there.
		bool test_environment_default( ) {
			const char* const name = "P2SR_TEST_ENVIRONMENT_DEFAULT";
			os::set_environment_default( name, "first" );
			os::set_environment_default( name, "second" );
			return os::environment_variable( name ) == "first" && os::environment_variable( "P2SR_TEST_NOT_SET_ANYWHERE" ).empty( );
		}

		// only web pages reach the browser, and only folders the file manager.
		// nothing valid is opened here: a test never starts a desktop program.
		bool test_shell_refusals( ) {
			const bool urls = os::web_url( "https://board.portal2.sr/chamber/47458" ) && os::web_url( "http://example.com" ) &&
			                  os::web_url( "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" ) && !os::web_url( nullptr ) && !os::web_url( "" ) &&
			                  !os::web_url( "https://" ) && !os::web_url( "https:///path" ) && !os::web_url( "file:///etc/passwd" ) && !os::web_url( "javascript:alert(1)" ) &&
			                  !os::web_url( "https://a.com/ b" ) && !os::web_url( "https://a.com/\"b" ) && !os::web_url( "https://a.com/\nb" ) && !os::web_url( "C:/Windows" );
			if( !urls || os::open_url( "file:///etc/passwd" ) || os::open_url( "https://a.com/ --flag" ) || os::open_url( nullptr ) )
				return false;

			TempFolder        folder{ "shell" };
			const std::string file = folder.file( "demo.dem" );
			std::ofstream{ std::filesystem::u8path( file ) } << "HL2DEMO";

			return !os::open_folder( nullptr ) && !os::open_folder( "" ) && !os::open_folder( folder.file( "missing" ).c_str( ) ) && !os::open_folder( file.c_str( ) );
		}

		// a screen keeps presses, clicks, text and the wheel from the game, but
		// key releases and focus changes still reach it, so the engine lets go
		// of keys it saw pressed (#288).
		bool test_window_passes_releases( ) {
			using os::input_kind_t;
			return os::always_reaches_game( input_kind_t::key_up ) && os::always_reaches_game( input_kind_t::focus_lost ) &&
			       !os::always_reaches_game( input_kind_t::key_down ) && !os::always_reaches_game( input_kind_t::text ) &&
			       !os::always_reaches_game( input_kind_t::mouse_down ) && !os::always_reaches_game( input_kind_t::mouse_up ) &&
			       !os::always_reaches_game( input_kind_t::mouse_move ) && !os::always_reaches_game( input_kind_t::mouse_wheel );
		}

		// sizes join a list sorted by width, then height, once each.
		bool test_display_size_list( ) {
			os::display_size_t sizes[ 4 ];
			std::size_t        count{ };
			const bool         added = os::add_display_size( sizes, 4, count, 1920, 1080 ) && os::add_display_size( sizes, 4, count, 1280, 720 ) &&
			                   os::add_display_size( sizes, 4, count, 1920, 1200 ) && !os::add_display_size( sizes, 4, count, 1280, 720 ) &&
			                   !os::add_display_size( sizes, 4, count, 0, 720 ) && !os::add_display_size( nullptr, 4, count, 800, 600 );
			const bool full   = os::add_display_size( sizes, 4, count, 800, 600 ) && !os::add_display_size( sizes, 4, count, 640, 480 ) && count == 4;
			const bool sorted = sizes[ 0 ].m_width == 800 && sizes[ 1 ].m_width == 1280 && sizes[ 2 ].m_height == 1080 && sizes[ 3 ].m_height == 1200;

			return added && full && sorted;
		}

		// the display's sizes, when this machine can say (a display on
		// Windows; SDL2 loaded on Linux): sorted, unique and large enough.
		bool test_display_sizes( ) {
			os::display_size_t sizes[ os::max_display_sizes ];
			const std::size_t  count = os::display_sizes( sizes, os::max_display_sizes );
			for( std::size_t index = 0; index < count; ++index ) {
				if( sizes[ index ].m_width < os::min_display_width || sizes[ index ].m_height < os::min_display_height )
					return false;
				if( index > 0 && ( sizes[ index - 1 ].m_width > sizes[ index ].m_width ||
				                   ( sizes[ index - 1 ].m_width == sizes[ index ].m_width && sizes[ index - 1 ].m_height >= sizes[ index ].m_height ) ) )
					return false;
			}
			std::printf( "  (%zu display sizes) ", count );

			return count <= os::max_display_sizes && os::display_sizes( nullptr, 4 ) == 0 && os::display_sizes( sizes, 0 ) == 0;
		}

		// #417: waits up to two seconds for the watch to count past since.
		bool counted_past( const os::FolderWatch& watch, std::uint64_t since ) {
			for( int tries = 0; tries < 200; ++tries ) {
				if( watch.changes( ) > since )
					return true;
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}
			return false;
		}

		// a file written in a watched folder, and one in a folder made after
		// the watch started, count; nothing counts once it stopped, and a
		// folder that isn't there isn't watched.
		bool test_folder_watch( ) {
			const TempFolder folder{ "folder_watch" };
			os::FolderWatch  watch;
			if( watch.start( { folder.file( "missing" ) } ) || watch.watching( ) || !watch.start( { folder.path( ), folder.file( "missing" ) } ) )
				return false;

			if( !write_file( folder.file( "texture.vtf" ), "one" ) || !counted_past( watch, 0 ) )
				return false;

			// the OS may report the folder made below; what counts is that a
			// file written in it is seen too.
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "materials" ) ), error );
			std::this_thread::sleep_for( std::chrono::milliseconds{ 100 } );
			const std::uint64_t before = watch.changes( );
			if( error || !write_file( folder.file( "materials/wall.vmt" ), "two" ) || !counted_past( watch, before ) )
				return false;

			watch.stop( );
			return !watch.watching( ) && watch.changes( ) == 0 && write_file( folder.file( "texture.vtf" ), "three" );
		}

		constexpr test_t tests[]{
		    { "protection_flags", test_protection_flags },
		    { "query", test_query },
		    { "protect_round_trip", test_protect_round_trip },
		    { "module_lookup", test_module_lookup },
		    { "exports_and_libraries", test_exports_and_libraries },
		    { "thread_id", test_thread_id },
		    { "member_hook_abi", test_member_hook_abi },
		    { "register_thunk", test_register_thunk },
		    { "environment_default", test_environment_default },
		    { "shell_refusals", test_shell_refusals },
		    { "window_passes_releases", test_window_passes_releases },
		    { "display_size_list", test_display_size_list },
		    { "display_sizes", test_display_sizes },
		    { "folder_watch", test_folder_watch },
		};
	}

	test_table_t os_tests( ) noexcept {
		return make_table( tests );
	}
}
