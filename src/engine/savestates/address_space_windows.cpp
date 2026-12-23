// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "address_space.h"

#include "abi.h"
#include "call_site.h"
#include "os.h"
#include "patches.h"

#include <atomic>
#include <mutex>

namespace p2sr::savestates::address_space {

	namespace {

		// ntdll's exports (docs/re/savestates.md "The engine's own
		// reservations"): NTSTATUS NTAPI ( process, base*, zero bits, size*,
		// type, protection ) and ( process, base*, size*, type ).
		using allocate_fn_t = long( P2SR_STDCALL* )( void* process, void** base, std::uintptr_t zero_bits,
		                                             std::size_t* size, unsigned long type, unsigned long protection );
		using free_fn_t = long( P2SR_STDCALL* )( void* process, void** base, std::size_t* size, unsigned long type );

		constexpr unsigned long mem_reserve{ 0x2000 };
		constexpr unsigned long mem_release{ 0x8000 };
		void* const             current_process{ reinterpret_cast< void* >( -1 ) };

		// reservations under the allocation granularity don't count.
		constexpr std::size_t min_reservation{ 0x10000 };

		constexpr std::size_t max_reservations{ 512 };
		reservation_t         g_reservations[ max_reservations ]{ };
		std::atomic< long >   g_count{ };
		std::atomic_bool      g_overflow{ };
		std::mutex            g_writers;  // readers never wait for it
		Detour                g_allocate;
		Detour                g_free;
		bool                  g_installed{ };

		void add( std::uintptr_t base, std::size_t size ) {
			std::lock_guard< std::mutex > guard{ g_writers };

			// a known one that is reserved again with another size.
			const long count = g_count.load( );
			for( long index = 0; index < count; ++index ) {
				if( g_reservations[ index ].m_base == base ) {
					g_reservations[ index ].m_size = size;
					return;
				}
			}

			if( count >= static_cast< long >( max_reservations ) ) {
				g_overflow.store( true );
				return;
			}

			g_reservations[ count ] = reservation_t{ base, size };

			// the entry is whole before readers see it.
			g_count.store( count + 1 );
		}

		void remove( std::uintptr_t base ) {
			// almost every release is of memory nobody tracks; those never
			// take the lock, which a stopped thread may hold during a save.
			bool       found = false;
			const long count = g_count.load( );
			for( long index = 0; index < count && !found; ++index )
				found = g_reservations[ index ].m_base == base;

			if( !found )
				return;

			// the last one takes its place.
			std::lock_guard< std::mutex > guard{ g_writers };
			const long                    now = g_count.load( );
			for( long index = 0; index < now; ++index ) {
				if( g_reservations[ index ].m_base == base ) {
					g_reservations[ index ] = g_reservations[ now - 1 ];
					g_count.store( now - 1 );
					break;
				}
			}
		}

		long P2SR_STDCALL allocate( void* process, void** base, std::uintptr_t zero_bits, std::size_t* size,
		                            unsigned long type, unsigned long protection ) {
			const long status = reinterpret_cast< allocate_fn_t >( g_allocate.trampoline( ) )( process, base, zero_bits,
			                                                                                   size, type, protection );

			// any protection: the hunk reserves no-access and commits read-write later.
			const bool reserved = status >= 0 && ( type & mem_reserve ) && process == current_process;
			if( !reserved )
				return status;

			// only a call that worked has a base and a size that can be read.
			if( !base || !*base || !size || *size < min_reservation )
				return status;

			// only what the game itself asked for.
			if( call_site::game_caller( ) )
				add( reinterpret_cast< std::uintptr_t >( *base ), *size );

			return status;
		}

		long P2SR_STDCALL release( void* process, void** base, std::size_t* size, unsigned long type ) {
			const bool releases = ( type & mem_release ) && process == current_process;
			if( releases && base && *base )
				remove( reinterpret_cast< std::uintptr_t >( *base ) );

			return reinterpret_cast< free_fn_t >( g_free.trampoline( ) )( process, base, size, type );
		}

	}

	bool install( const char* modules ) {
		call_site::set_game_modules( modules );

		if( g_installed )
			return true;

		const std::uintptr_t ntdll = os::find_module( "ntdll.dll" );
		if( !ntdll )
			return false;

		void* const allocate_function = os::module_export( ntdll, "NtAllocateVirtualMemory" );
		void* const free_function     = os::module_export( ntdll, "NtFreeVirtualMemory" );
		if( !allocate_function || !free_function )
			return false;

		g_installed = detour( g_allocate, allocate_function, reinterpret_cast< void* >( &allocate ) ) &&
		              detour( g_free, free_function, reinterpret_cast< void* >( &release ) );

		return g_installed;
	}

	bool installed( ) noexcept {
		return g_installed;
	}

	std::size_t reservations( reservation_t* out, std::size_t max ) {
		// may run while the other threads are stopped: never wait for the
		// lock, one of them may hold it. the writers are stopped then, so the
		// table holds still without it.
		bool locked = false;
		for( int attempt = 0; attempt < 200 && !locked; ++attempt )
			locked = g_writers.try_lock( );

		const long        count = g_count.load( );
		const std::size_t take  = static_cast< std::size_t >( count ) < max ? static_cast< std::size_t >( count ) : max;
		for( std::size_t index = 0; index < take; ++index )
			out[ index ] = g_reservations[ index ];

		if( locked )
			g_writers.unlock( );

		return take;
	}

	bool overflowed( ) noexcept {
		return g_overflow.load( );
	}

}
