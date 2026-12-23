// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
#include "file_hooks.h"

#include "abi.h"
#include "call_site.h"
#include "os.h"
#include "patches.h"

namespace p2sr::savestates::guards::files {

	namespace {

		// ntdll's exports, NTAPI: NtCreateFile (its last two are the extended attributes and their length), NtOpenFile,
		// NtCreateEvent, NtCreateSemaphore, NtCreateMutant (a mutex) and NtClose.
		using create_fn_t = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status,
		                                           void* allocation, unsigned long file_attributes, unsigned long share,
		                                           unsigned long disposition, unsigned long options, void* ea,
		                                           unsigned long ea_length );
		using open_fn_t   = long( P2SR_STDCALL* )( void** file, unsigned long access, void* attributes, void* status,
                                                 unsigned long share, unsigned long options );
		using create_event_fn_t = long( P2SR_STDCALL* )( void** event, unsigned long access, void* attributes, int type,
		                                                 unsigned char signaled );
		using create_semaphore_fn_t = long( P2SR_STDCALL* )( void** semaphore, unsigned long access, void* attributes,
		                                                     long count, long most );
		using create_mutex_fn_t     = long( P2SR_STDCALL* )( void** mutex, unsigned long access, void* attributes,
                                                         unsigned char owned );
		using close_fn_t            = long( P2SR_STDCALL* )( void* handle );

		// FILE_WRITE_DATA, FILE_APPEND_DATA, GENERIC_ALL, GENERIC_WRITE.
		constexpr unsigned long write_access{ 0x2 | 0x4 | 0x10000000 | 0x40000000 };

		// FILE_READ_DATA and FILE_SHARE_DELETE.
		constexpr unsigned long read_data{ 0x1 };
		constexpr unsigned long share_delete{ 0x4 };

		Detour g_create;
		Detour g_open;
		Detour g_create_event;
		Detour g_create_semaphore;
		Detour g_create_mutex;
		Detour g_close;

		bool made( long result, void* const* handle ) noexcept {
			return result >= 0 && handle && *handle;
		}

		void track_file( long result, void** file, unsigned long access ) {
			if( made( result, file ) && call_site::game_caller( ) )
				opened( reinterpret_cast< std::uintptr_t >( *file ),
				        access & write_access ? object_t::written_file : object_t::file );
		}

		void track_wait_object( long result, void** object ) {
			if( made( result, object ) && call_site::wait_object_caller( ) )
				opened( reinterpret_cast< std::uintptr_t >( *object ), object_t::wait_object );
		}

		long P2SR_STDCALL create( void** file, unsigned long access, void* attributes, void* status, void* allocation,
		                          unsigned long file_attributes, unsigned long share, unsigned long disposition,
		                          unsigned long options, void* ea, unsigned long ea_length ) {
			const auto original = reinterpret_cast< create_fn_t >( g_create.trampoline( ) );

			// a file the game writes can be read and renamed while it is open: os::copy_file_to needs both.
			if( access & write_access && call_site::game_caller( ) ) {
				const long result = original( file, access | read_data, attributes, status, allocation, file_attributes,
				                              share | share_delete, disposition, options, ea, ea_length );

				if( made( result, file ) ) {
					opened( reinterpret_cast< std::uintptr_t >( *file ), object_t::written_file );
					return result;
				}
			}

			const long result = original( file, access, attributes, status, allocation, file_attributes, share,
			                              disposition, options, ea, ea_length );
			track_file( result, file, access );

			return result;
		}

		long P2SR_STDCALL open( void** file, unsigned long access, void* attributes, void* status, unsigned long share,
		                        unsigned long options ) {
			const long result = reinterpret_cast< open_fn_t >( g_open.trampoline( ) )( file, access, attributes, status,
			                                                                           share, options );
			track_file( result, file, access );

			return result;
		}

		long P2SR_STDCALL create_event( void** event, unsigned long access, void* attributes, int type,
		                                unsigned char signaled ) {
			const long result = reinterpret_cast< create_event_fn_t >( g_create_event.trampoline( ) )(
			    event, access, attributes, type, signaled );
			track_wait_object( result, event );

			return result;
		}

		long P2SR_STDCALL create_semaphore( void** semaphore, unsigned long access, void* attributes, long count,
		                                    long most ) {
			const long result = reinterpret_cast< create_semaphore_fn_t >( g_create_semaphore.trampoline( ) )(
			    semaphore, access, attributes, count, most );
			track_wait_object( result, semaphore );

			return result;
		}

		long P2SR_STDCALL create_mutex( void** mutex, unsigned long access, void* attributes, unsigned char owned ) {
			const long result = reinterpret_cast< create_mutex_fn_t >( g_create_mutex.trampoline( ) )(
			    mutex, access, attributes, owned );
			track_wait_object( result, mutex );

			return result;
		}

		long P2SR_STDCALL close( void* handle ) {
			return closing( reinterpret_cast< std::uintptr_t >( handle ) )
			           ? reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( handle )
			           : 0;
		}

		bool hook_export( Detour& hook, std::uintptr_t ntdll, const char* name, void* replacement ) {
			void* const function = os::module_export( ntdll, name );
			return function && detour( hook, function, replacement );
		}

	}

	bool install_hooks( ) {
		const std::uintptr_t ntdll = os::find_module( "ntdll.dll" );
		if( !ntdll )
			return false;

		// NtClose first: until it is hooked nothing is tracked, so no close is missed.
		return hook_export( g_close, ntdll, "NtClose", reinterpret_cast< void* >( &close ) ) &&
		       hook_export( g_create, ntdll, "NtCreateFile", reinterpret_cast< void* >( &create ) ) &&
		       hook_export( g_open, ntdll, "NtOpenFile", reinterpret_cast< void* >( &open ) ) &&
		       hook_export( g_create_event, ntdll, "NtCreateEvent", reinterpret_cast< void* >( &create_event ) ) &&
		       hook_export( g_create_semaphore, ntdll, "NtCreateSemaphore",
		                    reinterpret_cast< void* >( &create_semaphore ) ) &&
		       hook_export( g_create_mutex, ntdll, "NtCreateMutant", reinterpret_cast< void* >( &create_mutex ) );
	}

	void close_file( std::uintptr_t handle ) {
		reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( reinterpret_cast< void* >( handle ) );
	}

}
