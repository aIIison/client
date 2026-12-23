// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "file_hooks.h"

#include "abi.h"
#include "call_site.h"
#include "os.h"
#include "patches.h"

namespace p2sr::savestates::guards::files {

	namespace {

		// ntdll's exports, NTAPI: NtCreateFile( handle*, access, attributes,
		// status block, allocation size, file attributes, share, disposition,
		// options, ea, ea length ), NtOpenFile( handle*, access, attributes,
		// status block, share, options ), NtClose( handle ).
		using create_fn_t = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status,
		                                           void* allocation, unsigned long file_attributes, unsigned long share,
		                                           unsigned long disposition, unsigned long options, void* ea,
		                                           unsigned long ea_length );
		using open_fn_t   = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status,
                                                 unsigned long share, unsigned long options );
		using close_fn_t  = long( P2SR_STDCALL* )( void* file );

		// FILE_WRITE_DATA, FILE_APPEND_DATA, GENERIC_ALL, GENERIC_WRITE.
		constexpr unsigned long write_access{ 0x2 | 0x4 | 0x10000000 | 0x40000000 };

		Detour g_create;
		Detour g_open;
		Detour g_close;

		void track( long result, void** file, unsigned long access ) {
			if( result >= 0 && file && *file && call_site::game_caller( ) )
				opened( reinterpret_cast< std::uintptr_t >( *file ), ( access & write_access ) != 0 );
		}

		long P2SR_STDCALL create( void** file, unsigned long access, void* attributes, void* status, void* allocation,
		                          unsigned long file_attributes, unsigned long share, unsigned long disposition,
		                          unsigned long options, void* ea, unsigned long ea_length ) {
			const long result = reinterpret_cast< create_fn_t >( g_create.trampoline( ) )(
			    file, access, attributes, status, allocation, file_attributes, share, disposition, options, ea,
			    ea_length );
			track( result, file, access );

			return result;
		}

		long P2SR_STDCALL open( void** file, unsigned long access, void* attributes, void* status, unsigned long share,
		                        unsigned long options ) {
			const long result = reinterpret_cast< open_fn_t >( g_open.trampoline( ) )( file, access, attributes, status,
			                                                                           share, options );
			track( result, file, access );

			return result;
		}

		long P2SR_STDCALL close( void* file ) {
			return closing( reinterpret_cast< std::uintptr_t >( file ) )
			           ? reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( file )
			           : 0;
		}

	}

	bool install_hooks( ) {
		const std::uintptr_t ntdll           = os::find_module( "ntdll.dll" );
		void* const          create_function = ntdll ? os::module_export( ntdll, "NtCreateFile" ) : nullptr;
		void* const          open_function   = ntdll ? os::module_export( ntdll, "NtOpenFile" ) : nullptr;
		void* const          close_function  = ntdll ? os::module_export( ntdll, "NtClose" ) : nullptr;

		// NtClose first: until it is hooked nothing is tracked, so no close is missed.
		return create_function && open_function && close_function &&
		       detour( g_close, close_function, reinterpret_cast< void* >( &close ) ) &&
		       detour( g_create, create_function, reinterpret_cast< void* >( &create ) ) &&
		       detour( g_open, open_function, reinterpret_cast< void* >( &open ) );
	}

	void close_file( std::uintptr_t handle ) {
		reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( reinterpret_cast< void* >( handle ) );
	}

}
