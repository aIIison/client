#include "tests.h"

#include "abi.h"
#include "display.h"
#include "file_sync.h"
#include "files.h"
#include "folder_watch.h"
#include "hook.h"
#include "linux_build.h"
#include "memory_page.h"
#include "os.h"
#include "raw_input.h"
#include "relaunch.h"
#include "shell.h"
#include "snapshot_memory.h"
#include "test_support.h"
#include "user_data.h"
#include "vmt.h"
#include "window.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {

	// the register thunk's dispatch has C linkage, so it lives outside the
	// anonymous namespace below; __register_thunk declares it.
	__register_thunk( os_test_register_thunk, os_test_register_dispatch )

	namespace {
		std::uintptr_t g_thunk_esp{ };
		std::uintptr_t g_thunk_return{ };
	}

	extern "C" void os_test_register_dispatch( os::registers_t* registers ) {
		g_thunk_esp    = registers->m_esp;
		g_thunk_return = *reinterpret_cast< const std::uintptr_t* >( registers->m_esp );

		// the patched code sees this in eax once the thunk returns.
		registers->m_eax = 0x2a2a2a2a;
	}

	// a class the compiler lays out with the OS's member-call ABI: this in ecx on MSVC, this as the
	// first stack argument on GCC and Clang. outside the unnamed namespace, where GCC would call add
	// directly and miss the hook.
	class adder_t {
	public:
		virtual int add( int value ) {
			return m_base + value;
		}

		int m_base{ 10 };
	};

	namespace {

		bool test_protection_flags( ) {
			static_assert( os::readable( os::protection_t::read_execute ) &&
			               !os::readable( os::protection_t::execute ) );
			static_assert( os::writable( os::protection_t::read_write ) &&
			               !os::writable( os::protection_t::read_execute ) );
			static_assert( os::executable( os::protection_t::read_write_execute ) &&
			               !os::executable( os::protection_t::read ) );

			return !os::readable( os::protection_t::none ) && !os::writable( os::protection_t::none ) &&
			       !os::executable( os::protection_t::none );
		}

		// the code and stack pages the test itself runs on.
		bool test_query( ) {
			os::region_t code{ };
			if( !os::query( reinterpret_cast< const void* >( &test_query ), code ) ||
			    !os::executable( code.m_protection ) || !os::readable( code.m_protection ) )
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

			// this byte has to be there at the end too.
			constexpr std::uint8_t kept{ 42 };
			memory[ 0 ] = kept;

			os::protection_t old_protection{ };
			os::protection_t restored{ };
			os::region_t     region{ };
			const bool       passed = os::protect( memory + 1, 1, os::protection_t::read, &old_protection ) &&
			                    old_protection == os::protection_t::read_write && os::query( memory, region ) &&
			                    region.m_protection == os::protection_t::read &&
			                    region.m_base <= reinterpret_cast< std::uintptr_t >( memory ) &&
			                    os::protect( memory, page, old_protection, &restored ) &&
			                    restored == os::protection_t::read && os::query( memory + page - 1, region ) &&
			                    region.m_protection == os::protection_t::read_write && memory[ 0 ] == kept;

			os::flush_instruction_cache( memory, page );
			os::free_pages( memory, page );

			return passed && !os::protect( nullptr, 1, os::protection_t::read, nullptr ) &&
			       !os::allocate_pages( 0, os::protection_t::read );
		}

		struct module_walk_t {
			std::uintptr_t m_self;
			std::size_t    m_count;
			bool           m_found;
			bool           m_named;
		};

		bool note_module( const os::module_info_t& module, void* data ) {
			auto& walk = *static_cast< module_walk_t* >( data );
			++walk.m_count;
			walk.m_found = walk.m_found || ( module.m_base == walk.m_self && module.m_size > 0 );
			walk.m_named = walk.m_named && module.m_path;

			return true;
		}

		bool stop_at_first( const os::module_info_t&, void* count ) {
			++*static_cast< std::size_t* >( count );
			return false;
		}

		// a library of the test's own, which the walk's callback lets go of.
		struct unloaded_t {
			void*          m_library;
			std::uintptr_t m_base;
			bool           m_stayed;
		};

		bool unload_meanwhile( const os::module_info_t& module, void* data ) {
			auto& unloaded = *static_cast< unloaded_t* >( data );
			if( module.m_base != unloaded.m_base )
				return true;

			os::free_library( unloaded.m_library );
			unloaded.m_stayed = os::module_containing( reinterpret_cast< const void* >( module.m_base ) ) == module.m_base;

			return false;
		}

		// a library that goes while the walk is at it stays until the callback is done, and no longer.
		bool test_module_walk_holds( ) {
			void* const library = os::load_library( P2SR_TEST_MOD_LIBRARY );
			unloaded_t  unloaded{ library, os::module_containing( os::library_symbol( library, "p2sr_mod_init" ) ), false };
			if( !unloaded.m_base )
				return false;

			os::for_each_module( &unload_meanwhile, &unloaded );

			return unloaded.m_stayed && !os::module_containing( reinterpret_cast< const void* >( unloaded.m_base ) );
		}

		// the running executable is found by name, by path and by address.
		bool test_module_lookup( ) {
			const std::string path = os::executable_path( );
			if( path.empty( ) || path.find( '\\' ) != std::string::npos )
				return false;

			const std::uintptr_t self = os::module_containing( reinterpret_cast< const void* >( &test_module_lookup ) );
			const std::string    name = path.substr( path.rfind( '/' ) + 1 );
			if( !self || os::find_module( name.c_str( ) ) != self || os::find_module( path.c_str( ) ) != self ||
			    os::module_path( self ) != path )
				return false;

			module_walk_t walk{ self, 0, false, true };
			os::for_each_module( &note_module, &walk );

			// returning false stops the walk.
			std::size_t first_only{ };
			os::for_each_module( &stop_at_first, &first_only );

			return walk.m_found && walk.m_named && walk.m_count > 1 && first_only == 1 &&
			       !os::find_module( "p2sr_no_such_module" ) && !os::find_module( nullptr ) &&
			       !os::module_containing( nullptr );
		}

		// exactly one of these system libraries is loaded on each OS; its export resolves, and the executable doesn't
		// answer for it. (a Windows export may forward to another DLL, so where the symbol lives isn't checked.)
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
				const std::uintptr_t self =
				    os::module_containing( reinterpret_cast< const void* >( &test_exports_and_libraries ) );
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

		using add_fn_t = int( __thiscall* )( void*, int );

		VmtHook  g_add_hook;
		adder_t* g_add_self{ };

		int __fastcall add_hook( void* self, __edx, int value ) {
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

			return hooked == 115 && called == 117 && self && removed && object->add( 5 ) == 15 &&
			       os::query( slot, after ) && after.m_protection == before.m_protection;
		}

		// the per-compiler register thunk saves every register, passes them to
		// its dispatch function, and returns with the registers it changed.
		bool test_register_thunk( ) {
			using thunk_fn_t = int ( * )( );

			g_thunk_esp     = 0;
			g_thunk_return  = 0;
			const int  eax  = reinterpret_cast< thunk_fn_t >( &os_test_register_thunk )( );
			const auto self = os::module_containing( reinterpret_cast< const void* >( &test_register_thunk ) );

			return eax == 0x2a2a2a2a && g_thunk_esp &&
			       os::module_containing( reinterpret_cast< const void* >( g_thunk_return ) ) == self;
		}

		// a default is set once and never replaces a value already there.
		bool test_environment_default( ) {
			const char* const name = "P2SR_TEST_ENVIRONMENT_DEFAULT";
			os::set_environment_default( name, "first" );
			os::set_environment_default( name, "second" );

			return os::environment_variable( name ) == "first" &&
			       os::environment_variable( "P2SR_TEST_NOT_SET_ANYWHERE" ).empty( );
		}

		// what remember_boot keeps for a restart doesn't stay for the other tests.
		void forget_boot( ) {
			for( const char* name : { "P2SR_BOOT_PATH", "P2SR_BOOT_ARGUMENTS", "P2SR_BOOT_COMMAND_LINE" } )
				os::set_environment_variable( name, "" );
		}

		// whether a process ("self" for this one) has the file open, as Linux tells it.
		bool file_open_in( const std::string& process, const std::filesystem::path& file ) {
			std::error_code error;
			const auto      open = std::filesystem::u8path( "/proc/" + process + "/fd" );

			for( const std::string& name : names_in( open ) )
				if( std::filesystem::read_symlink( open / name, error ) == file )
					return true;

			return false;
		}

		// the program a restart starts has none of the game's files open. on Windows no program gets them unasked.
		bool test_restart_files( ) {
			if( !os::linux_build )
				return true;

			TempFolder        folder{ "restart_files" };
			const std::string name = folder.file( "game.vpk" );
			std::ofstream     game{ name };

			// a program that stays for a moment, in p2sr's place.
			os::remember_boot( "/bin/sleep", "2" );
			std::uint32_t     started{ };
			std::string       problem;
			const bool        starts  = os::relaunch_after_exit( started, problem );
			const std::string process = std::to_string( started );

			// both have what they print to.
			const std::filesystem::path file  = std::filesystem::canonical( name );
			const bool                  here  = file_open_in( "self", file );
			const bool                  there = file_open_in( process, file );
			const bool                  runs  = std::filesystem::exists( "/proc/" + process + "/fd/1" );

			game.close( );
			forget_boot( );

			return starts && runs && here && !there;
		}

		// a restart is inside a container when the first start saw its files through another mount namespace. only
		// Linux has them.
		bool test_restart_in_container( ) {
			const char* const first = "P2SR_BOOT_MOUNTS";

			// the first start, and a restart where it ran.
			os::remember_boot( "p2sr", "" );
			const bool at_start = os::restarted_in_container( );

			// a restart in another namespace, which keeps the first start's.
			os::set_environment_variable( first, "mnt:[1]" );
			os::remember_boot( "p2sr", "" );
			const bool inside = os::restarted_in_container( );

			// a first start that couldn't tell.
			os::set_environment_variable( first, "" );
			const bool unknown = os::restarted_in_container( );

			forget_boot( );

			return !at_start && inside == os::linux_build && !unknown;
		}

		// a list variable gains an item once, after what was there (the
		// Vulkan layer's path and name).
		bool test_environment_list( ) {
			const char* const name = "P2SR_TEST_ENVIRONMENT_LIST";
			os::add_environment_list( name, "one" );
			os::add_environment_list( name, "two" );
			os::add_environment_list( name, "one" );
			const char        separator = os::environment_variable( name ).find( ';' ) != std::string::npos ? ';' : ':';
			const std::string expected  = std::string{ "one" } + separator + "two";

			return os::environment_variable( name ) == expected && os::join_environment_list( "", "a", ';' ) == "a" &&
			       os::join_environment_list( "x;a", "a", ';' ) == "x;a" &&
			       os::join_environment_list( "ab", "a", ';' ) == "ab;a" &&
			       os::join_environment_list( "a;b", "b", ';' ) == "a;b" &&
			       os::join_environment_list( "x", "a", ':' ) == "x:a";
		}

		// only web pages reach the browser, and only folders the file manager.
		// nothing valid is opened here: a test never starts a desktop program.
		bool test_shell_refusals( ) {
			const bool urls = os::web_url( "https://board.portal2.sr/chamber/47458" ) &&
			                  os::web_url( "http://example.com" ) &&
			                  os::web_url( "https://www.youtube.com/watch?v=F_VBWvTGH2M&t=23s" ) &&
			                  !os::web_url( nullptr ) && !os::web_url( "" ) && !os::web_url( "https://" ) &&
			                  !os::web_url( "https:///path" ) && !os::web_url( "file:///etc/passwd" ) &&
			                  !os::web_url( "javascript:alert(1)" ) && !os::web_url( "https://a.com/ b" ) &&
			                  !os::web_url( "https://a.com/\"b" ) && !os::web_url( "https://a.com/\nb" ) &&
			                  !os::web_url( "C:/Windows" );
			if( !urls || os::open_url( "file:///etc/passwd" ) || os::open_url( "https://a.com/ --flag" ) ||
			    os::open_url( nullptr ) )
				return false;

			TempFolder        folder{ "shell" };
			const std::string file = folder.file( "demo.dem" );
			write_file( file, "HL2DEMO" );

			return !os::open_folder( nullptr ) && !os::open_folder( "" ) &&
			       !os::open_folder( folder.file( "missing" ).c_str( ) ) && !os::open_folder( file.c_str( ) );
		}

		// a screen keeps presses, clicks, text and the wheel from the game, but
		// key releases and focus changes still reach it, so the engine lets go
		// of keys it saw pressed.
		bool test_window_passes_releases( ) {
			using os::input_kind_t;
			return os::always_reaches_game( input_kind_t::key_up ) &&
			       os::always_reaches_game( input_kind_t::focus_lost ) &&
			       !os::always_reaches_game( input_kind_t::key_down ) &&
			       !os::always_reaches_game( input_kind_t::text ) &&
			       !os::always_reaches_game( input_kind_t::mouse_down ) &&
			       !os::always_reaches_game( input_kind_t::mouse_up ) &&
			       !os::always_reaches_game( input_kind_t::mouse_move ) &&
			       !os::always_reaches_game( input_kind_t::mouse_wheel );
		}

		// sizes join a list sorted by width, then height, once each.
		bool test_display_size_list( ) {
			os::display_size_t sizes[ 4 ];
			std::size_t        count{ };
			const bool         added = os::add_display_size( sizes, 4, count, 1920, 1080 ) &&
			                   os::add_display_size( sizes, 4, count, 1280, 720 ) &&
			                   os::add_display_size( sizes, 4, count, 1920, 1200 ) &&
			                   !os::add_display_size( sizes, 4, count, 1280, 720 ) &&
			                   !os::add_display_size( sizes, 4, count, 0, 720 ) &&
			                   !os::add_display_size( nullptr, 4, count, 800, 600 );
			const bool full = os::add_display_size( sizes, 4, count, 800, 600 ) &&
			                  !os::add_display_size( sizes, 4, count, 640, 480 ) && count == 4;
			const bool sorted = sizes[ 0 ].m_width == 800 && sizes[ 1 ].m_width == 1280 &&
			                    sizes[ 2 ].m_height == 1080 && sizes[ 3 ].m_height == 1200;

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
				                   ( sizes[ index - 1 ].m_width == sizes[ index ].m_width &&
				                     sizes[ index - 1 ].m_height >= sizes[ index ].m_height ) ) )
					return false;
			}

			std::printf( "  (%zu display sizes) ", count );

			return count <= os::max_display_sizes && os::display_sizes( nullptr, 4 ) == 0 &&
			       os::display_sizes( sizes, 0 ) == 0;
		}

		// waits up to two seconds for the watch to count past since.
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

			if( watch.start( { folder.file( "missing" ) } ) || watch.watching( ) ||
			    !watch.start( { folder.path( ), folder.file( "missing" ) } ) )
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

		// one GetRawInputBuffer read: records of the given header size,
		// each padded to the layout's alignment, as Windows lays them out.
		struct raw_buffer_t {
			std::uint32_t               m_header_size;
			std::vector< std::uint8_t > m_bytes;
			std::uint32_t               m_count{ };

			void put( std::size_t at, const void* value, std::size_t size ) {
				std::memcpy( m_bytes.data( ) + at, value, size );
			}

			void add( std::uint32_t type, std::uint32_t body_size, std::uint16_t button_flags, std::int16_t button_data,
			          std::int32_t x, std::int32_t y ) {
				const std::size_t   align = m_header_size == os::raw_input::header_size_wow64 ? 8 : 4;
				const std::size_t   start = m_bytes.size( );
				const std::uint32_t size  = m_header_size + body_size;
				m_bytes.resize( start + ( ( size + align - 1 ) & ~( align - 1 ) ), 0xcd );
				put( start, &type, 4 );
				put( start + 4, &size, 4 );

				if( type == os::raw_input::type_mouse ) {
					const std::size_t   mouse = start + m_header_size;
					const std::uint16_t flags{ 0 };
					put( mouse, &flags, 2 );
					put( mouse + 4, &button_flags, 2 );
					put( mouse + 6, &button_data, 2 );
					put( mouse + 12, &x, 4 );
					put( mouse + 16, &y, 4 );
				}

				++m_count;
			}

			void mouse( std::int32_t x, std::int32_t y, std::uint16_t button_flags = 0, std::int16_t button_data = 0 ) {
				add( os::raw_input::type_mouse, os::raw_input::mouse_size, button_flags, button_data, x, y );
			}
		};

		// both layouts: a keyboard record (16 bytes of body, so a native
		// record ends off the 8 boundary) between mice is stepped over, every
		// mouse report is read whole, and a record that doesn't fit stops it.
		bool test_raw_input_records( ) {
			for( const std::uint32_t header : { os::raw_input::header_size, os::raw_input::header_size_wow64 } ) {
				raw_buffer_t buffer{ header, { }, 0 };
				buffer.mouse( 3, -4 );
				buffer.add( 1, 16, 0, 0, 0, 0 );
				buffer.mouse( -2147483647 - 1, 2147483647, os::raw_input::left_down | os::raw_input::wheel, -120 );
				buffer.add( 1, 14, 0, 0, 0, 0 );
				buffer.mouse( 7, 0, os::raw_input::x2_up );

				std::vector< os::raw_mouse_record_t > seen;
				const std::uint32_t                   walked = os::for_each_raw_mouse(
                    buffer.m_bytes.data( ), buffer.m_bytes.size( ), buffer.m_count, header,
                    [ & ]( const os::raw_mouse_record_t& record ) { seen.push_back( record ); } );
				if( walked != 5 || seen.size( ) != 3 || seen[ 0 ].m_x != 3 || seen[ 0 ].m_y != -4 ||
				    seen[ 0 ].m_button_flags != 0 || seen[ 1 ].m_x != -2147483647 - 1 || seen[ 1 ].m_y != 2147483647 ||
				    seen[ 1 ].m_button_flags != ( os::raw_input::left_down | os::raw_input::wheel ) ||
				    seen[ 1 ].m_button_data != -120 || seen[ 2 ].m_x != 7 ||
				    seen[ 2 ].m_button_flags != os::raw_input::x2_up )
					return false;

				// a count past the buffer, a cut record and a size that lies stop
				// at the last whole record.
				std::size_t mice{ };
				const auto  count = [ & ]( const os::raw_mouse_record_t& ) { ++mice; };

				if( os::for_each_raw_mouse( buffer.m_bytes.data( ), buffer.m_bytes.size( ), buffer.m_count + 3, header,
				                            count ) != 5 ||
				    mice != 3 )
					return false;

				mice = 0;

				if( os::for_each_raw_mouse( buffer.m_bytes.data( ), buffer.m_bytes.size( ) - 4, buffer.m_count, header,
				                            count ) != 4 ||
				    mice != 2 )
					return false;

				raw_buffer_t        liar{ header, { }, 0 };
				const std::uint32_t short_size{ 8 };
				liar.mouse( 1, 1 );
				liar.put( 4, &short_size, 4 );

				mice = 0;

				if( os::for_each_raw_mouse( liar.m_bytes.data( ), liar.m_bytes.size( ), 1, header, count ) != 0 ||
				    mice != 0 || os::for_each_raw_mouse( nullptr, 0, 1, header, count ) != 0 )
					return false;
			}

			return true;
		}

		bool moves( std::uint8_t mask, const double* values, std::int32_t x, std::int32_t y ) {
			const std::uint8_t     bits[ 2 ]{ mask, 0 };
			const os::raw_motion_t moved = os::read_raw_motion( bits, sizeof( bits ), values );

			return moved.m_x == x && moved.m_y == y;
		}

		// XInput 2's reports hold a value only for the axes in their mask, in order; the first two are the mouse's
		// movement, whole counts as SDL reads them, and the others are the wheel's.
		bool test_raw_motion( ) {
			const double both[]{ 3.0, -4.0 };
			const double one[]{ -7.0 };
			const double parts[]{ 2.9, -2.9 };
			const double wheel[]{ 120.0, 15.0 };
			const double all[]{ 5.0, 6.0, 120.0 };

			return moves( 0b0011, both, 3, -4 ) && moves( 0b0001, one, -7, 0 ) && moves( 0b0010, one, 0, -7 ) &&
			       moves( 0b0011, parts, 2, -2 ) && moves( 0b1100, wheel, 0, 0 ) && moves( 0b0111, all, 5, 6 ) &&
			       moves( 0, nullptr, 0, 0 ) && os::read_raw_motion( nullptr, 0, nullptr ).m_x == 0;
		}

		void add_deltas( os::RawMouseDeltas& deltas, int times ) {
			for( int index = 0; index < times; ++index )
				deltas.add( 3, -2 );
		}

		// the packed sums: both halves at once, wrapping as the game's ints
		// do, and zero after a take; adds from another thread all arrive.
		bool test_raw_mouse_deltas( ) {
			os::RawMouseDeltas deltas;
			std::int32_t       x{ 1 };
			std::int32_t       y{ 1 };
			deltas.take( x, y );

			if( x != 0 || y != 0 )
				return false;

			deltas.add( 2147483647, -2147483647 - 1 );
			deltas.add( 1, -1 );
			deltas.add( -5, 9 );
			deltas.take( x, y );

			if( x != static_cast< std::int32_t >( 2147483648u - 5u ) ||
			    y != static_cast< std::int32_t >( 2147483648u + 8u ) )
				return false;

			deltas.take( x, y );

			if( x != 0 || y != 0 )
				return false;

			constexpr int adds{ 20000 };
			std::thread   adder{ &add_deltas, std::ref( deltas ), adds };
			std::int64_t  sum_x{ };
			std::int64_t  sum_y{ };
			while( sum_x < adds * 3 ) {
				deltas.take( x, y );
				sum_x += x;
				sum_y += y;

				if( sum_x * -2 != sum_y * 3 )
					break;
			}

			adder.join( );
			deltas.take( x, y );
			sum_x += x;
			sum_y += y;

			return sum_x == adds * 3 && sum_y == -adds * 2;
		}

		constexpr os::legacy_mouse_rules_t double_click_rules{ 500, 4, 4, true, false };

		bool legacy_is( const os::legacy_mouse_message_t* messages, std::size_t count,
		                std::initializer_list< os::legacy_mouse_message_t > expected ) {
			if( count != expected.size( ) )
				return false;

			std::size_t index{ };

			for( const os::legacy_mouse_message_t& message : expected ) {
				if( messages[ index ].m_message != message.m_message || messages[ index ].m_wparam != message.m_wparam )
					return false;

				++index;
			}

			return true;
		}

		// the button and wheel messages Windows makes: the held buttons in
		// a mouse whose reports become legacy messages, the last report's in m_out.
		struct test_mouse_t {
			os::LegacyMouse            m_mouse;
			os::legacy_mouse_rules_t   m_rules{ double_click_rules };
			os::legacy_mouse_message_t m_out[ os::legacy_mouse::max_per_report ]{ };

			// one report of these button flags, and the wheel's delta; returns how many
			// messages it made.
			std::size_t report( int flags, std::int16_t wheel = 0, std::uint32_t modifiers = 0 ) {
				os::mouse_moment_t moment{ };
				moment.m_time_ms   = 1000;
				moment.m_modifiers = modifiers;

				return m_mouse.translate( { 0, 0, static_cast< std::uint16_t >( flags ), wheel }, moment, m_rules,
				                          m_out );
			}

			// a button pressed and released; returns the press's message.
			std::uint32_t press( std::uint16_t down, std::uint32_t time, std::int32_t x = 0, std::int32_t y = 0 ) {
				os::mouse_moment_t moment{ };
				moment.m_time_ms = time;
				moment.m_x       = x;
				moment.m_y       = y;
				m_mouse.translate( { 0, 0, down, 0 }, moment, m_rules, m_out );
				const std::uint32_t message = m_out[ 0 ].m_message;

				// each button's flag for up is the one after its flag for down.
				const auto up = static_cast< std::uint16_t >( down << 1 );
				m_mouse.translate( { 0, 0, up, 0 }, moment, m_rules, m_out );

				return message;
			}
		};

		// every wParam, the X buttons' number in its high word, the wheel's
		// delta there, press before release, and the modifiers passed on.
		bool test_legacy_mouse_messages( ) {
			namespace legacy = os::legacy_mouse;
			namespace raw    = os::raw_input;

			test_mouse_t mouse;
			mouse.m_mouse.reset( legacy::mk_middle | legacy::mk_shift );

			if( mouse.m_mouse.buttons( ) != legacy::mk_middle )
				return false;

			std::size_t count = mouse.report( raw::left_down, 0, legacy::mk_shift );
			if( !legacy_is( mouse.m_out, count,
			                { { legacy::left_down, legacy::mk_left | legacy::mk_middle | legacy::mk_shift } } ) )
				return false;

			count = mouse.report( raw::x1_down | raw::middle_up );
			if( !legacy_is( mouse.m_out, count,
			                { { legacy::middle_up, legacy::mk_left },
			                  { legacy::x_down, ( 1u << 16 ) | legacy::mk_left | legacy::mk_x1 } } ) )
				return false;

			// one button's release, another's press and release, and the wheel at once.
			constexpr std::uint32_t held  = legacy::mk_left | legacy::mk_control;
			constexpr std::uint32_t turn  = static_cast< std::uint16_t >( -240 );
			constexpr int           flags = raw::x1_up | raw::x2_down | raw::x2_up | raw::wheel;

			count = mouse.report( flags, -240, legacy::mk_control );
			if( !legacy_is( mouse.m_out, count,
			                { { legacy::x_up, ( 1u << 16 ) | held },
			                  { legacy::x_down, ( 2u << 16 ) | held | legacy::mk_x2 },
			                  { legacy::x_up, ( 2u << 16 ) | held },
			                  { legacy::wheel, ( turn << 16 ) | held } } ) )
				return false;

			count = mouse.report( raw::left_up | raw::hwheel, 120 );
			if( !legacy_is( mouse.m_out, count, { { legacy::left_up, 0 }, { legacy::hwheel, 120u << 16 } } ) ||
			    mouse.m_mouse.buttons( ) != 0 )
				return false;

			// movement alone makes nothing (WM_MOUSEMOVE isn't posted).
			if( mouse.report( 0 ) != 0 )
				return false;

			// swapped buttons: the left button's reports make right-button
			// messages, the right one's left-button ones.
			mouse.m_rules.m_swapped = true;
			count                   = mouse.report( raw::left_down | raw::right_down );

			return legacy_is( mouse.m_out, count,
			                  { { legacy::right_down, legacy::mk_right },
			                    { legacy::left_down, legacy::mk_left | legacy::mk_right } } );
		}

		// Windows' double click: the same button again within the time and a box centred
		// on the first press; the press after a double click starts over.
		bool test_legacy_mouse_double_clicks( ) {
			namespace legacy = os::legacy_mouse;
			namespace raw    = os::raw_input;

			test_mouse_t mouse;

			if( mouse.press( raw::left_down, 100, 50, 50 ) != legacy::left_down ||
			    mouse.press( raw::left_down, 599, 51, 48 ) != legacy::left_double ||
			    mouse.press( raw::left_down, 700, 51, 48 ) != legacy::left_down )
				return false;

			// too late: the time is a strict bound.
			test_mouse_t late;

			if( late.press( raw::right_down, 100 ) != legacy::right_down ||
			    late.press( raw::right_down, 600 ) != legacy::right_down )
				return false;

			// too far.
			test_mouse_t far_off;

			if( far_off.press( raw::middle_down, 100, 10, 10 ) != legacy::middle_down ||
			    far_off.press( raw::middle_down, 200, 12, 10 ) != legacy::middle_down ||
			    far_off.press( raw::middle_down, 300, 10, 8 ) != legacy::middle_double )
				return false;

			// another button.
			test_mouse_t other;
			return other.press( raw::x1_down, 100 ) == legacy::x_down &&
			       other.press( raw::x2_down, 150 ) == legacy::x_down &&
			       other.press( raw::x2_down, 200 ) == legacy::x_double;
		}

		// a window class without CS_DBLCLKS has none, reset forgets the last press, and
		// the clock may wrap in between.
		bool test_legacy_mouse_double_click_state( ) {
			namespace legacy = os::legacy_mouse;
			namespace raw    = os::raw_input;

			test_mouse_t single;
			single.m_rules.m_double_clicks = false;

			if( single.press( raw::left_down, 100 ) != legacy::left_down ||
			    single.press( raw::left_down, 101 ) != legacy::left_down )
				return false;

			test_mouse_t forgot;
			forgot.press( raw::left_down, 100 );
			forgot.m_mouse.reset( 0 );

			if( forgot.press( raw::left_down, 101 ) != legacy::left_down )
				return false;

			test_mouse_t wraps;
			return wraps.press( raw::left_down, 0xffffff00u ) == legacy::left_down &&
			       wraps.press( raw::left_down, 0x10u ) == legacy::left_double;
		}

		// the thread that owns the mouse refuses without a window, and
		// reports nothing while stopped.
		bool test_raw_input_thread_refusals( ) {
			os::RawInputThread thread;
			os::RawMouseDeltas deltas;

			if( thread.start( nullptr, &deltas ) || thread.running( ) || !thread.problem( ) || thread.reports( ) != 0 ||
			    thread.legacy_off( ) )
				return false;

			thread.set_game_capture( true );
			thread.reclaim( );
			thread.stop( );

			return !thread.running( ) && !thread.legacy_off( );
		}

		// a written file and its folder flush; a missing path doesn't.
		bool test_sync_file( ) {
			const TempFolder  folder{ "sync_file" };
			const std::string path = folder.file( "a.txt" );

			return write_file( path, "x" ) && os::sync_file( path ) && os::sync_file( folder.path( ) ) &&
			       !os::sync_file( folder.file( "missing.txt" ) );
		}

		// a file open for reading can be renamed and deleted, and is read on.
		bool test_open_shared( ) {
			const TempFolder  folder{ "open_shared" };
			const std::string path    = folder.file( "a.txt" );
			const std::string renamed = folder.file( "b.txt" );

			if( os::open_shared( path ) || !write_file( path, "xy" ) )
				return false;

			std::FILE* file = os::open_shared( path );
			if( !file )
				return false;

			std::error_code refused_rename;
			std::error_code refused_delete;
			const bool      first = std::fgetc( file ) == 'x';
			std::filesystem::rename( std::filesystem::u8path( path ), std::filesystem::u8path( renamed ),
			                         refused_rename );
			std::filesystem::remove( std::filesystem::u8path( renamed ), refused_delete );
			const bool rest = std::fgetc( file ) == 'y' && std::fgetc( file ) == EOF;
			std::fclose( file );

			std::error_code error;
			const bool      gone = !std::filesystem::exists( std::filesystem::u8path( renamed ), error );

			return first && rest && gone && !refused_rename && !refused_delete;
		}

		// a process can have more runs of pages than any list starts with room for: the
		// last ones are told as well as the first.
		bool test_query_many_runs( ) {
			constexpr std::size_t page{ os::page_bytes };
			constexpr std::size_t count{ 20'000 };

			auto* const memory = static_cast< std::uint8_t* >( os::reserve_watched( count * page ) );
			if( !memory )
				return false;

			// every other page, so each is a run of its own.
			for( std::size_t index = 1; index < count; index += 2 )
				if( !os::commit_pages( memory + index * page, page ) )
					return false;

			// an answer may be a moment old.
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );

			os::pages_t held{ };
			os::pages_t reserved{ };
			if( !os::query_pages( memory + ( count - 1 ) * page, held ) ||
			    !os::query_pages( memory + ( count - 2 ) * page, reserved ) )
				return false;

			return held.m_writable && !reserved.m_writable && reserved.m_state == os::page_state_t::reserved;
		}

		constexpr test_t tests[]{
		    { "protection_flags", test_protection_flags },
		    { "query", test_query },
		    { "protect_round_trip", test_protect_round_trip },
		    { "module_lookup", test_module_lookup },
		    { "module walk holds a library", test_module_walk_holds },
		    { "exports_and_libraries", test_exports_and_libraries },
		    { "thread_id", test_thread_id },
		    { "member_hook_abi", test_member_hook_abi },
		    { "register_thunk", test_register_thunk },
		    { "environment_default", test_environment_default },
		    { "environment_list", test_environment_list },
		    { "restart_in_container", test_restart_in_container },
		    { "restart_files", test_restart_files },
		    { "sync_file", test_sync_file },
		    { "open_shared", test_open_shared },
		    { "shell_refusals", test_shell_refusals },
		    { "window_passes_releases", test_window_passes_releases },
		    { "display_size_list", test_display_size_list },
		    { "display_sizes", test_display_sizes },
		    { "folder_watch", test_folder_watch },
		    { "raw_input_records", test_raw_input_records },
		    { "raw_motion", test_raw_motion },
		    { "raw_mouse_deltas", test_raw_mouse_deltas },
		    { "legacy_mouse_messages", test_legacy_mouse_messages },
		    { "legacy_mouse_double_clicks", test_legacy_mouse_double_clicks },
		    { "legacy_mouse_double_click_state", test_legacy_mouse_double_click_state },
		    { "raw_input_thread_refusals", test_raw_input_thread_refusals },
		    { "query_many_runs", test_query_many_runs },
		};
	}

	test_table_t os_tests( ) noexcept {
		return make_table( tests );
	}
}
