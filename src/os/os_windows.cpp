#include "os.h"

#include "text_windows.h"

#include <Windows.h>
#include <Psapi.h>

#include <iterator>
#include <string>
#include <vector>

namespace p2sr::os {
	namespace {

		// the loader's paths can be longer than MAX_PATH.
		constexpr DWORD max_path_length{ 32768 };

		std::string file_name( HMODULE module ) {
			std::wstring value( max_path_length, L'\0' );
			const DWORD  length = GetModuleFileNameW( module, value.data( ), static_cast< DWORD >( value.size( ) ) );
			if( !length || length >= value.size( ) )
				return { };

			return to_utf8_path( value.data( ), length );
		}

		DWORD to_native( protection_t protection ) noexcept {
			switch( protection ) {
			case protection_t::read:
				return PAGE_READONLY;
			case protection_t::read_write:
				return PAGE_READWRITE;
			case protection_t::execute:
				return PAGE_EXECUTE;
			case protection_t::read_execute:
				return PAGE_EXECUTE_READ;
			case protection_t::read_write_execute:
				return PAGE_EXECUTE_READWRITE;
			case protection_t::none:
				break;
			}

			return PAGE_NOACCESS;
		}

		protection_t from_native( DWORD protection ) noexcept {
			if( protection & ( PAGE_GUARD | PAGE_NOACCESS ) )
				return protection_t::none;

			// the low byte is the access; the rest are caching modifiers.
			switch( protection & 0xff ) {
			case PAGE_READONLY:
				return protection_t::read;
			case PAGE_READWRITE:
			case PAGE_WRITECOPY:
				return protection_t::read_write;
			case PAGE_EXECUTE:
				return protection_t::execute;
			case PAGE_EXECUTE_READ:
				return protection_t::read_execute;
			case PAGE_EXECUTE_READWRITE:
			case PAGE_EXECUTE_WRITECOPY:
				return protection_t::read_write_execute;
			default:
				return protection_t::none;
			}
		}

		std::size_t image_size( HMODULE module ) noexcept {
			MODULEINFO information{ };
			if( !GetModuleInformation( GetCurrentProcess( ), module, &information, sizeof( information ) ) )
				return 0;

			return information.SizeOfImage;
		}

	}

	bool query( const void* address, region_t& region ) noexcept {
		MEMORY_BASIC_INFORMATION information{ };
		if( !VirtualQuery( address, &information, sizeof( information ) ) )
			return false;

		region.m_base       = reinterpret_cast< std::uintptr_t >( information.BaseAddress );
		region.m_size       = information.RegionSize;
		region.m_protection = information.State == MEM_COMMIT ? from_native( information.Protect ) : protection_t::none;

		return true;
	}

	bool protect( void* address, std::size_t size, protection_t protection, protection_t* old_protection ) noexcept {
		if( !address || !size )
			return false;

		DWORD previous{ };
		if( !VirtualProtect( address, size, to_native( protection ), &previous ) )
			return false;

		if( old_protection )
			*old_protection = from_native( previous );

		return true;
	}

	void flush_instruction_cache( const void* address, std::size_t size ) noexcept {
		FlushInstructionCache( GetCurrentProcess( ), address, size );
	}

	std::size_t page_size( ) noexcept {
		SYSTEM_INFO information{ };
		GetSystemInfo( &information );

		return information.dwPageSize;
	}

	void* allocate_pages( std::size_t size, protection_t protection ) noexcept {
		if( !size )
			return nullptr;

		return VirtualAlloc( nullptr, size, MEM_COMMIT | MEM_RESERVE, to_native( protection ) );
	}

	void free_pages( void* address, std::size_t ) noexcept {
		if( address )
			VirtualFree( address, 0, MEM_RELEASE );
	}

	void for_each_module( module_fn_t callback, void* context ) {
		if( !callback )
			return;

		// the list can grow between the two calls; ask until it fits.
		std::vector< HMODULE > modules( 256 );

		for( ;; ) {
			DWORD       needed{ };
			const DWORD capacity = static_cast< DWORD >( modules.size( ) * sizeof( HMODULE ) );
			if( !EnumProcessModules( GetCurrentProcess( ), modules.data( ), capacity, &needed ) )
				return;

			if( needed <= capacity ) {
				modules.resize( needed / sizeof( HMODULE ) );
				break;
			}

			modules.resize( needed / sizeof( HMODULE ) + 16 );
		}

		for( HMODULE module : modules ) {
			// Windows unloads libraries of its own from other threads: held, this one can't go before the callback is done.
			HMODULE held{ };
			if( !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast< LPCWSTR >( module ),
			                         &held ) )
				continue;

			const std::string   path = file_name( held );
			const module_info_t information{ reinterpret_cast< std::uintptr_t >( held ), image_size( held ),
			                                 path.c_str( ) };
			const bool          goes_on = callback( information, context );
			FreeLibrary( held );

			if( !goes_on )
				return;
		}
	}

	std::uintptr_t find_module( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return 0;

		const std::wstring wide = to_wide_path( name );
		return wide.empty( ) ? 0 : reinterpret_cast< std::uintptr_t >( GetModuleHandleW( wide.c_str( ) ) );
	}

	std::uintptr_t module_containing( const void* address ) noexcept {
		HMODULE module{ };

		if( !address ||
		    !GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		                         static_cast< const wchar_t* >( address ), &module ) )
			return 0;

		return reinterpret_cast< std::uintptr_t >( module );
	}

	std::string module_path( std::uintptr_t base ) {
		if( !base )
			return { };

		return file_name( reinterpret_cast< HMODULE >( base ) );
	}

	void* module_export( std::uintptr_t base, const char* name ) noexcept {
		if( !base || !name )
			return nullptr;

		return reinterpret_cast< void* >( GetProcAddress( reinterpret_cast< HMODULE >( base ), name ) );
	}

	void* load_library( const char* path ) noexcept {
		if( !path )
			return nullptr;

		const std::wstring wide = to_wide_path( path );
		return wide.empty( ) ? nullptr : LoadLibraryW( wide.c_str( ) );
	}

	void free_library( void* library ) noexcept {
		if( library )
			FreeLibrary( static_cast< HMODULE >( library ) );
	}

	void* library_symbol( void* library, const char* name ) noexcept {
		if( !library || !name )
			return nullptr;

		return reinterpret_cast< void* >( GetProcAddress( static_cast< HMODULE >( library ), name ) );
	}

	std::string executable_path( ) {
		return file_name( nullptr );
	}

	std::uint32_t current_thread_id( ) noexcept {
		return GetCurrentThreadId( );
	}

	void debug_print( const char* text ) noexcept {
		if( !text )
			return;

		// console lines fit the stack buffer; anything longer goes out as is.
		wchar_t buffer[ 4096 ];

		if( MultiByteToWideChar( CP_UTF8, 0, text, -1, buffer, static_cast< int >( std::size( buffer ) ) ) > 0 )
			OutputDebugStringW( buffer );
		else
			OutputDebugStringA( text );
	}

}
