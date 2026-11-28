#include "boot_hooks.h"
#include "boot_launch.h"
#include "boot_text.h"

#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <iterator>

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

				bool        truncated{ };
				const DWORD result = copy_module_path( g_identity.m_executable_wide.c_str( ), g_identity.m_executable_wide.size( ), buffer, size, truncated );
				if( truncated )
					SetLastError( ERROR_INSUFFICIENT_BUFFER );

				return result;
			}

			// kernelbase's GetModuleFileNameA can't be entered past a patch (it
			// opens with an SEH prologue), so other modules' paths go through
			// the original GetModuleFileNameW and are converted, as the real
			// function does.
			static DWORD WINAPI GetModuleFileNameA( HMODULE module, LPSTR buffer, DWORD size ) {
				bool truncated{ };
				if( main_module( module ) ) {
					const DWORD result = copy_module_path( g_identity.m_executable_ansi.c_str( ), g_identity.m_executable_ansi.size( ), buffer, size, truncated );
					if( truncated )
						SetLastError( ERROR_INSUFFICIENT_BUFFER );

					return result;
				}

				wchar_t        small[ 1024 ]{ };
				std::wstring   large;
				DWORD          length = g_get_module_file_name_w( module, small, static_cast< DWORD >( std::size( small ) ) );
				const wchar_t* wide   = small;
				if( length >= std::size( small ) ) {
					// longer than any game path, but long paths exist.
					large.resize( 32768 );
					length = g_get_module_file_name_w( module, large.data( ), static_cast< DWORD >( large.size( ) ) );
					wide   = large.c_str( );
				}
				if( length == 0 )
					return 0;

				const std::string ansi   = to_ansi( std::wstring( wide, length ) );
				const DWORD       result = copy_module_path( ansi.c_str( ), ansi.size( ), buffer, size, truncated );
				if( truncated )
					SetLastError( ERROR_INSUFFICIENT_BUFFER );

				return result;
			}
		};

		// a function to redirect and how. a hot-patchable function (mov edi, edi
		// at its entry with five bytes of padding in front) gets a short jump
		// to a jump in the padding, and stays callable two bytes in. any other
		// function gets its first five bytes overwritten and can't be called
		// again, which is fine for the ones we fully replace.
		struct patch_t {
			const char*   m_name;
			const void*   m_detour;
			bool          m_needs_original;
			std::uint8_t* m_target;
			bool          m_hot_patch;
		};

		bool hot_patchable( const std::uint8_t* target ) noexcept {
			if( target[ 0 ] != 0x8B || target[ 1 ] != 0xFF )
				return false;

			for( int offset = -5; offset < 0; ++offset )
				if( target[ offset ] != 0xCC && target[ offset ] != 0x90 )
					return false;

			return true;
		}

		void encode_jump( std::uint8_t* code, const std::uint8_t* from, const void* to ) noexcept {
			const auto relative = static_cast< std::int32_t >( reinterpret_cast< std::uintptr_t >( to ) - ( reinterpret_cast< std::uintptr_t >( from ) + 5 ) );
			code[ 0 ]           = 0xE9;
			std::memcpy( code + 1, &relative, sizeof( relative ) );
		}

		// a callable entry two bytes into a hot-patched function. Control Flow
		// Guard only lets p2sr.exe call function starts, so the call goes to a
		// jump in memory of our own: executable memory from VirtualAlloc is a
		// valid call target.
		void* make_original( std::uint8_t* target ) {
			void* const stub = VirtualAlloc( nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE );
			if( !stub )
				return nullptr;

			encode_jump( static_cast< std::uint8_t* >( stub ), static_cast< std::uint8_t* >( stub ), target + 2 );
			DWORD old_protection{ };
			if( !VirtualProtect( stub, 16, PAGE_EXECUTE_READ, &old_protection ) ) {
				VirtualFree( stub, 0, MEM_RELEASE );
				return nullptr;
			}
			FlushInstructionCache( GetCurrentProcess( ), stub, 16 );

			return stub;
		}

		bool apply( const patch_t& patch ) {
			std::uint8_t* const begin = patch.m_hot_patch ? patch.m_target - 5 : patch.m_target;
			const std::size_t   size  = patch.m_hot_patch ? 7 : 5;

			DWORD old_protection{ };
			if( !VirtualProtect( begin, size, PAGE_EXECUTE_READWRITE, &old_protection ) )
				return false;

			if( patch.m_hot_patch ) {
				// the long jump goes into the padding first, then one two-byte
				// store (jmp short -7) switches the entry over, so a thread
				// entering the function never sees half a patch.
				encode_jump( begin, begin, patch.m_detour );
				*reinterpret_cast< volatile std::uint16_t* >( patch.m_target ) = 0xF9EB;
			} else {
				std::uint8_t code[ 5 ]{ };
				encode_jump( code, patch.m_target, patch.m_detour );
				std::memcpy( patch.m_target, code, sizeof( code ) );
			}

			DWORD unused{ };
			VirtualProtect( begin, size, old_protection, &unused );
			FlushInstructionCache( GetCurrentProcess( ), begin, size );

			return true;
		}
	}

	bool install_game_identity( const std::string& game_executable, const std::string& command_line, std::string& error ) {
		if( g_get_module_file_name_w ) {
			error = "the game identity hooks are already installed";
			return false;
		}

		g_identity.m_executable_wide   = to_wide( game_executable );
		g_identity.m_executable_ansi   = to_ansi( g_identity.m_executable_wide );
		g_identity.m_command_line_wide = to_wide( command_line );
		g_identity.m_command_line_ansi = to_ansi( g_identity.m_command_line_wide );
		g_identity.m_main_module       = GetModuleHandleW( nullptr );
		if( g_identity.m_executable_wide.empty( ) || g_identity.m_command_line_wide.empty( ) ) {
			error = "the game's path or command line isn't valid text";
			return false;
		}

		// kernel32's exports forward to kernelbase, so patching kernelbase
		// covers every module, whichever of the two it imports from.
		HMODULE module = GetModuleHandleW( L"kernelbase.dll" );
		if( !module )
			module = GetModuleHandleW( L"kernel32.dll" );
		if( !module ) {
			error = "kernelbase.dll isn't loaded";
			return false;
		}

		patch_t patches[]{
		    { "GetModuleFileNameW", reinterpret_cast< const void* >( &IdentityHooks::GetModuleFileNameW ), true, nullptr, false },
		    { "GetModuleFileNameA", reinterpret_cast< const void* >( &IdentityHooks::GetModuleFileNameA ), false, nullptr, false },
		    { "GetCommandLineW", reinterpret_cast< const void* >( &IdentityHooks::GetCommandLineW ), false, nullptr, false },
		    { "GetCommandLineA", reinterpret_cast< const void* >( &IdentityHooks::GetCommandLineA ), false, nullptr, false },
		};

		// check every target before writing anything, so a refusal leaves the
		// process untouched.
		for( patch_t& patch : patches ) {
			patch.m_target = reinterpret_cast< std::uint8_t* >( GetProcAddress( module, patch.m_name ) );
			if( !patch.m_target ) {
				error = std::string{ "kernelbase.dll has no " } + patch.m_name;
				return false;
			}

			patch.m_hot_patch = hot_patchable( patch.m_target );
			if( patch.m_needs_original && !patch.m_hot_patch ) {
				error = std::string{ "kernelbase.dll's " } + patch.m_name + " can't be hooked safely on this Windows version (unexpected code at its entry; is another tool hooking it?)";
				return false;
			}
		}

		void* const original = make_original( patches[ 0 ].m_target );
		if( !original ) {
			error = std::string{ "couldn't make a stub for GetModuleFileNameW: " } + system_error_text( GetLastError( ) );
			return false;
		}
		g_get_module_file_name_w = reinterpret_cast< get_module_file_name_w_fn_t >( original );
		for( const patch_t& patch : patches ) {
			if( !apply( patch ) ) {
				error = std::string{ "couldn't patch " } + patch.m_name + ": " + system_error_text( GetLastError( ) );
				return false;
			}
		}

		return true;
	}
}
