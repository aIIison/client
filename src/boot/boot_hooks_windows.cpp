#include "boot_hooks.h"

#include "boot_launch.h"
#include "os.h"
#include "text_windows.h"
#include "x86.h"

#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

namespace p2sr::boot {
	namespace {
		// what every module in the process sees once the hooks are in. written
		// once before patching and never changed afterwards, so the hooks read
		// it from any thread without a lock.
		struct identity_t {
			std::wstring m_executable_wide;
			std::string  m_executable_ansi;
			std::wstring m_command_line_wide;
			std::string  m_command_line_ansi;
			HMODULE      m_main_module;
		};

		identity_t g_identity{ };

		using get_module_file_name_w_fn_t = DWORD( WINAPI* )( HMODULE module, LPWSTR buffer, DWORD size );

		// kernelbase's own GetModuleFileNameW, entered past our patch through
		// a stub (see make_original).
		get_module_file_name_w_fn_t g_get_module_file_name_w{ };

		bool main_module( HMODULE module ) noexcept {
			return !module || module == g_identity.m_main_module;
		}

		// a path as the API hands it out, with its error when the buffer is too small.
		template < typename char_t >
		DWORD answer( const std::basic_string< char_t >& path, char_t* buffer, DWORD size ) noexcept {
			bool        truncated{ };
			const DWORD result = copy_module_path( path.c_str( ), path.size( ), buffer, size, truncated );

			if( truncated )
				SetLastError( ERROR_INSUFFICIENT_BUFFER );

			return result;
		}

		// another module's path, from the real function; empty when it failed.
		std::wstring original_path( HMODULE module ) {
			// longer than any game path, but long paths exist.
			for( const std::size_t size : { std::size_t{ 1024 }, std::size_t{ 32768 } } ) {
				std::wstring path( size, L'\0' );
				const DWORD  length = g_get_module_file_name_w( module, path.data( ), static_cast< DWORD >( size ) );
				if( length < size ) {
					path.resize( length );
					return path;
				}
			}

			return { };
		}

		// the replacements. they keep the API's contract (truncation, last
		// error) so callers can't tell them from the real functions.
		class IdentityHooks {
		public:
			static LPSTR WINAPI GetCommandLineA( ) {
				return g_identity.m_command_line_ansi.data( );
			}

			static LPWSTR WINAPI GetCommandLineW( ) {
				return g_identity.m_command_line_wide.data( );
			}

			static DWORD WINAPI GetModuleFileNameW( HMODULE module, LPWSTR buffer, DWORD size ) {
				if( !main_module( module ) )
					return g_get_module_file_name_w( module, buffer, size );

				return answer( g_identity.m_executable_wide, buffer, size );
			}

			// kernelbase's own can't be entered past a patch (it opens with an SEH
			// prologue), so other modules' paths go through the original
			// GetModuleFileNameW and are converted, as the real function does.
			static DWORD WINAPI GetModuleFileNameA( HMODULE module, LPSTR buffer, DWORD size ) {
				if( main_module( module ) )
					return answer( g_identity.m_executable_ansi, buffer, size );

				const std::wstring path = original_path( module );
				return path.empty( ) ? 0 : answer( os::to_ansi( path ), buffer, size );
			}
		};

		// a function to redirect and how. a hot-patchable one gets a short jump to a jump
		// in its padding, and stays callable two bytes in. any other gets its first five
		// bytes overwritten and can't be called again.
		struct patch_t {
			const char*   m_name;
			const void*   m_detour;
			bool          m_needs_original;
			std::uint8_t* m_target;
			bool          m_hot_patch;
		};

		// mov edi, edi at its entry, with five bytes of padding in front.
		bool hot_patchable( const std::uint8_t* target ) noexcept {
			if( target[ 0 ] != x86::mov_r_rm || target[ 1 ] != x86::edi_edi )
				return false;

			for( int offset = -5; offset < 0; ++offset )
				if( target[ offset ] != x86::int3 && target[ offset ] != x86::nop )
					return false;

			return true;
		}

		// a callable entry two bytes into a hot-patched function. Control Flow Guard
		// only lets p2sr.exe call function starts, so the call goes to a jump in memory
		// of our own: executable memory we allocate is a valid call target.
		void* make_original( std::uint8_t* target ) {
			void* const stub = os::allocate_pages( 5, os::protection_t::read_write );
			if( !stub )
				return nullptr;

			const std::vector< std::uint8_t > code = x86::relative_jump( stub, target + 2 );
			std::memcpy( stub, code.data( ), code.size( ) );

			if( !os::protect( stub, code.size( ), os::protection_t::read_execute, nullptr ) ) {
				os::free_pages( stub, code.size( ) );
				return nullptr;
			}

			os::flush_instruction_cache( stub, code.size( ) );

			return stub;
		}

		bool apply( const patch_t& patch ) {
			std::uint8_t* const begin = patch.m_hot_patch ? patch.m_target - 5 : patch.m_target;
			const std::size_t   size  = patch.m_hot_patch ? 7 : 5;

			os::protection_t old_protection{ };
			if( !os::protect( begin, size, os::protection_t::read_write_execute, &old_protection ) )
				return false;

			// jmp short, from the end of its own two bytes back over them and the padding.
			constexpr std::uint16_t jump_back = x86::jmp_rel8 | static_cast< std::uint8_t >( -7 ) << 8;

			// a hot patch puts the long jump into the padding first, then one two-byte store switches the entry over,
			// so a thread entering the function never sees half a patch.
			const std::vector< std::uint8_t > jump = x86::relative_jump( begin, patch.m_detour );
			std::memcpy( begin, jump.data( ), jump.size( ) );

			if( patch.m_hot_patch )
				*reinterpret_cast< volatile std::uint16_t* >( patch.m_target ) = jump_back;

			os::protect( begin, size, old_protection, nullptr );
			os::flush_instruction_cache( begin, size );

			return true;
		}

		// finds the function in the module and how it can be patched. false when it isn't
		// there or can't be hooked.
		bool find_target( HMODULE module, patch_t& patch, std::string& error ) {
			patch.m_target = reinterpret_cast< std::uint8_t* >( GetProcAddress( module, patch.m_name ) );
			if( !patch.m_target ) {
				error = std::string{ "kernelbase.dll has no " } + patch.m_name;
				return false;
			}

			patch.m_hot_patch = hot_patchable( patch.m_target );
			if( patch.m_needs_original && !patch.m_hot_patch ) {
				error = std::string{ "kernelbase.dll's " } + patch.m_name +
				        " can't be hooked safely on this Windows version (unexpected code at its entry; is another "
				        "tool hooking it?)";

				return false;
			}

			return true;
		}

		template < typename function_t >
		patch_t replacement( const char* name, function_t* detour, bool needs_original = false ) noexcept {
			patch_t patch{ };
			patch.m_name           = name;
			patch.m_detour         = reinterpret_cast< const void* >( detour );
			patch.m_needs_original = needs_original;

			return patch;
		}
	}

	bool install_game_identity( const std::string& game_executable, const std::string& command_line,
	                            std::string& error ) {
		if( g_get_module_file_name_w ) {
			error = "the game identity hooks are already installed";
			return false;
		}

		g_identity.m_executable_wide   = os::to_wide( game_executable );
		g_identity.m_executable_ansi   = os::to_ansi( g_identity.m_executable_wide );
		g_identity.m_command_line_wide = os::to_wide( command_line );
		g_identity.m_command_line_ansi = os::to_ansi( g_identity.m_command_line_wide );
		g_identity.m_main_module       = GetModuleHandleW( nullptr );

		if( g_identity.m_executable_wide.empty( ) || g_identity.m_command_line_wide.empty( ) ) {
			error = "the game's path or command line isn't valid text";
			return false;
		}

		// kernel32's exports forward to kernelbase, so patching kernelbase
		// covers every module, whichever of the two it imports from.
		std::uintptr_t base = os::find_module( "kernelbase.dll" );
		if( !base )
			base = os::find_module( "kernel32.dll" );

		const auto module = reinterpret_cast< HMODULE >( base );
		if( !module ) {
			error = "kernelbase.dll isn't loaded";
			return false;
		}

		patch_t patches[]{
		    replacement( "GetModuleFileNameW", &IdentityHooks::GetModuleFileNameW, true ),
		    replacement( "GetModuleFileNameA", &IdentityHooks::GetModuleFileNameA ),
		    replacement( "GetCommandLineW", &IdentityHooks::GetCommandLineW ),
		    replacement( "GetCommandLineA", &IdentityHooks::GetCommandLineA ),
		};

		// check every target before writing anything, so a refusal leaves the
		// process untouched.
		for( patch_t& patch : patches )
			if( !find_target( module, patch, error ) )
				return false;

		void* const original = make_original( patches[ 0 ].m_target );
		if( !original ) {
			error = std::string{ "couldn't make a stub for GetModuleFileNameW: " } +
			        os::system_error_text( GetLastError( ) );

			return false;
		}

		g_get_module_file_name_w = reinterpret_cast< get_module_file_name_w_fn_t >( original );

		for( const patch_t& patch : patches ) {
			if( !apply( patch ) ) {
				error = std::string{ "couldn't patch " } + patch.m_name + ": " +
				        os::system_error_text( GetLastError( ) );

				return false;
			}
		}

		return true;
	}
}
