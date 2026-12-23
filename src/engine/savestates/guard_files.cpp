// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "call_site.h"
#include "file_hooks.h"
#include "os.h"
#include "page_array.h"
#include "pin_set.h"
#include "snapshot_memory.h"

#include <atomic>
#include <cstring>
#include <mutex>

namespace p2sr::savestates::guards::files {

	// the engine's file objects (pack files, the map's BSP, VPK chunks) are
	// in the arena, but their OS handles are not. a level change closes the
	// old map's BSP and opens the new one, which usually gets the same handle
	// value: after a restore the old pack file would read the new map through
	// it. so every file the game opens itself is tracked with the savestates
	// that refer to it: the game closing one a savestate still needs is
	// deferred (it sees a successful close, the handle stays open and its
	// value isn't reused), a restore gives the game back the restored
	// savestate's files with the file pointer and, for a file being written
	// (a demo), the size they had at save time, and closes the others.
	namespace {

		bool       g_installed{ };
		bool       g_overflow{ };
		std::mutex g_mutex;  // the writers; a close's fast path reads without it

		// the game's open files by handle value, open addressing. on Windows a
		// close runs for every handle of the process, also while the other
		// threads are stopped, so it looks a handle up without the lock: entries never
		// move. a removed one becomes a tombstone, and when they pile up the
		// live entries go to a fresh table. a reader may still be scanning the
		// old one, so it is freed only a few rebuilds later.
		constexpr std::uintptr_t empty{ 0 };
		constexpr std::uintptr_t tombstone{ 1 };  // handle values are multiples of 4

		struct entry_t {
			std::atomic< std::uintptr_t > m_handle;
			slot_mask_t                   m_mask;      // the savestates taken while it was open
			bool                          m_alive;     // the current timeline has it open
			bool                          m_writable;  // opened with write access
		};

		constexpr std::size_t capacity{ 8192 };  // a power of two
		constexpr std::size_t max_live{ capacity / 4 };
		constexpr std::size_t max_used{ capacity / 2 };  // live entries and tombstones
		constexpr std::size_t retired_tables{ 4 };

		std::atomic< entry_t* > g_table{ };
		std::size_t             g_live{ };
		std::size_t             g_used{ };
		entry_t*                g_retired[ retired_tables ]{ };  // oldest first

		std::size_t home( std::uintptr_t handle ) noexcept {
			return static_cast< std::size_t >( ( ( handle >> 2 ) * 2654435761u ) & ( capacity - 1 ) );
		}

		bool in_use( const entry_t& entry ) noexcept {
			const std::uintptr_t handle = entry.m_handle.load( );
			return handle != empty && handle != tombstone;
		}

		// takes no lock: entries never move.
		const entry_t* lookup( const entry_t* table, std::uintptr_t handle ) noexcept {
			std::size_t index = home( handle );
			for( std::size_t seen = 0; seen < capacity; ++seen ) {
				const std::uintptr_t value = table[ index ].m_handle.load( std::memory_order_acquire );
				if( value == handle )
					return &table[ index ];

				if( value == empty )
					return nullptr;

				index = ( index + 1 ) % capacity;
			}

			return nullptr;
		}

		bool maybe_tracked( std::uintptr_t handle ) noexcept {
			// the game also closes null handles, which would match a free entry.
			const entry_t* const table = g_table.load( std::memory_order_acquire );
			if( !table || handle == empty || handle == tombstone )
				return false;

			return lookup( table, handle ) != nullptr;
		}

		// under g_mutex.
		entry_t* find( std::uintptr_t handle ) noexcept {
			return const_cast< entry_t* >( lookup( g_table.load( ), handle ) );
		}

		void place( entry_t* table, std::uintptr_t handle, slot_mask_t mask, bool alive, bool writable ) noexcept {
			std::size_t index = home( handle );
			while( in_use( table[ index ] ) )
				index = ( index + 1 ) % capacity;

			// the handle last: from then on readers see the entry.
			table[ index ].m_mask     = mask;
			table[ index ].m_alive    = alive;
			table[ index ].m_writable = writable;
			table[ index ].m_handle.store( handle, std::memory_order_release );
		}

		// under g_mutex.
		void rebuild( ) {
			entry_t* const fresh = allocate_array< entry_t >( capacity );
			if( !fresh )
				return;

			entry_t* const old = g_table.load( );

			for( std::size_t index = 0; index < capacity; ++index ) {
				const entry_t& entry = old[ index ];
				if( in_use( entry ) )
					place( fresh, entry.m_handle.load( ), entry.m_mask, entry.m_alive, entry.m_writable );
			}

			g_table.store( fresh, std::memory_order_release );
			g_used = g_live;

			// the oldest retired table goes, this one joins them.
			free_array( g_retired[ 0 ], capacity );

			std::memmove( g_retired, g_retired + 1, ( retired_tables - 1 ) * sizeof( entry_t* ) );
			g_retired[ retired_tables - 1 ] = old;
		}

		void add( std::uintptr_t handle, bool writable ) {
			std::lock_guard< std::mutex > guard{ g_mutex };

			// a stale entry, closed behind our back: this is a new file.
			if( entry_t* const entry = find( handle ) ) {
				entry->m_mask     = 0;
				entry->m_alive    = true;
				entry->m_writable = writable;
				return;
			}

			if( g_live >= max_live ) {
				g_overflow = true;
				return;
			}

			// too many tombstones: clear them out first.
			if( g_used + 1 > max_used )
				rebuild( );

			place( g_table.load( ), handle, 0, true, writable );
			++g_live;
			++g_used;
		}

		// under g_mutex.
		void remove( entry_t& entry ) noexcept {
			entry.m_handle.store( tombstone );
			--g_live;
		}

		// forget the files neither the current timeline nor a savestate has open,
		// and close their handles outside the lock.
		void close_unused( ) {
			static std::uintptr_t doomed[ max_live ];
			std::size_t           count = 0;
			{
				std::lock_guard< std::mutex > guard{ g_mutex };
				entry_t* const                table = g_table.load( );
				for( std::size_t index = 0; index < capacity; ++index ) {
					entry_t& entry = table[ index ];
					if( !in_use( entry ) || entry.m_alive || entry.m_mask )
						continue;

					doomed[ count++ ] = entry.m_handle.load( );
					remove( entry );
				}
			}

			for( std::size_t index = 0; index < count; ++index )
				close_file( doomed[ index ] );
		}

		// where each file was when a savestate was taken; size < 0: not a
		// file on disk.
		struct position_t {
			std::uintptr_t m_handle;
			std::int64_t   m_position;
			std::int64_t   m_size;
		};

		struct slot_t {
			position_t* m_files;
			std::size_t m_count;
		};

		slot_t g_slots[ max_slots ]{ };

		const position_t* saved_position( std::size_t slot, std::uintptr_t handle ) noexcept {
			for( std::size_t index = 0; index < g_slots[ slot ].m_count; ++index )
				if( g_slots[ slot ].m_files[ index ].m_handle == handle )
					return &g_slots[ slot ].m_files[ index ];

			return nullptr;
		}

		// the game's view of the file came back with its memory; the OS file
		// pointer, and what a file open for writing gained since (the demo
		// being recorded), are put back here.
		void put_back( const position_t& saved, bool writable ) noexcept {
			if( saved.m_size < 0 )
				return;

			if( writable )
				os::truncate_file( saved.m_handle, saved.m_size );

			os::set_file_position( saved.m_handle, saved.m_position );
		}

		// note an open file in a savestate.
		void note( slot_t& saved, entry_t& entry, std::size_t slot ) noexcept {
			entry.m_mask |= slot_bit( slot );

			position_t& position = saved.m_files[ saved.m_count++ ];
			position.m_handle    = entry.m_handle.load( );
			if( !os::file_position( position.m_handle, position.m_position, position.m_size ) )
				position.m_size = -1;
		}

		bool valid( std::size_t slot ) noexcept {
			return g_installed && slot < max_slots;
		}

	}

	void opened( std::uintptr_t handle, bool writable ) {
		add( handle, writable );
	}

	bool closing( std::uintptr_t handle ) {
		if( !maybe_tracked( handle ) )
			return true;

		std::lock_guard< std::mutex > guard{ g_mutex };
		entry_t* const                entry = find( handle );
		if( !entry )
			return true;

		// a savestate still needs it: only the current timeline closes it.
		const bool from_game = !entry->m_alive || call_site::game_caller( );
		if( entry->m_mask && from_game ) {
			entry->m_alive = false;
			return false;
		}

		remove( *entry );
		return true;
	}

	bool install( ) {
		if( g_installed )
			return true;

		if( !g_table.load( ) ) {
			entry_t* const table = allocate_array< entry_t >( capacity );
			if( !table )
				return false;

			g_table.store( table );
		}

		g_installed = install_hooks( );
		return g_installed;
	}

	bool intact( ) noexcept {
		return g_installed && !g_overflow;
	}

	void on_save( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		slot_t& saved = g_slots[ slot ];
		if( !saved.m_files )
			saved.m_files = allocate_array< position_t >( max_live );

		if( !saved.m_files ) {
			g_overflow = true;
			return;
		}

		// every file the current timeline has open.
		saved.m_count = 0;
		std::lock_guard< std::mutex > guard{ g_mutex };
		entry_t* const                table = g_table.load( );
		for( std::size_t index = 0; index < capacity && saved.m_count < max_live; ++index )
			if( in_use( table[ index ] ) && table[ index ].m_alive )
				note( saved, table[ index ], slot );
	}

	void after_restore( std::size_t slot ) {
		if( !valid( slot ) || !g_slots[ slot ].m_files )
			return;

		{
			std::lock_guard< std::mutex > guard{ g_mutex };
			entry_t* const                table = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index ) {
				entry_t& entry = table[ index ];
				if( !in_use( entry ) )
					continue;

				// is it open in the restored timeline?
				entry.m_alive = ( entry.m_mask & slot_bit( slot ) ) != 0;
				if( !entry.m_alive )
					continue;

				if( const position_t* const saved = saved_position( slot, entry.m_handle.load( ) ) )
					put_back( *saved, entry.m_writable );
			}
		}

		close_unused( );
	}

	void on_drop( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		{
			std::lock_guard< std::mutex > guard{ g_mutex };
			entry_t* const                table = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index )
				if( in_use( table[ index ] ) )
					table[ index ].m_mask &= ~slot_bit( slot );
		}

		close_unused( );
		free_array( g_slots[ slot ].m_files, max_live );
		g_slots[ slot ] = slot_t{ };
	}

}
