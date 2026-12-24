// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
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
#include <utility>

namespace p2sr::savestates::guards::files {

	// the engine's file and wait objects are in the arena, their OS handles are not. so a handle a savestate needs
	// stays open when the game closes it, and a load puts the file pointers back (docs/re/savestates.md, "Guards").
	namespace {

		bool g_installed{ };
		bool g_overflow{ };

		// the writers; a close's fast path reads without it. recursive, as stopping the threads closes handles too.
		std::recursive_mutex g_mutex;

		// the game's open handles by their value, open addressing. a close looks a
		// handle up without the lock, so entries never move: a removed one
		// becomes a tombstone, and a full table is replaced as a whole (rebuild).
		constexpr std::uintptr_t empty{ 0 };
		constexpr std::uintptr_t tombstone{ 1 };  // handle values are multiples of 4

		// a handle in the current timeline.
		enum class state_t : std::uint8_t {
			open,
			closed,       // the game closed it; a savestate keeps it open
			left_behind,  // a load went back to before it was made
		};

		struct entry_t {
			std::atomic< std::uintptr_t > m_handle;
			slot_mask_t                   m_mask;  // the savestates taken while it was open
			object_t                      m_object;
			state_t                       m_state;
		};

		// about 1,000 handles are open on a map, and each savestate keeps nearly as many the game has closed since.
		constexpr std::size_t capacity{ 65536 };  // a power of two
		constexpr std::size_t max_live{ capacity / 2 };
		constexpr std::size_t max_used{ capacity / 4 * 3 };  // live entries and tombstones
		constexpr std::size_t max_files{ 4096 };             // of the open handles, those that are files
		constexpr std::size_t retired_tables{ 4 };

		std::atomic< entry_t* > g_table{ };
		std::size_t             g_live{ };
		std::size_t             g_used{ };
		entry_t*                g_retired[ retired_tables ]{ };  // oldest first
		std::uintptr_t          g_kept_file{ };                  // the last written file closed since closing_next( ) that is kept open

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

		// true when it took an empty entry, false for a tombstone.
		bool place( entry_t* table, std::uintptr_t handle, slot_mask_t mask, object_t object, state_t state ) noexcept {
			std::size_t index = home( handle );
			while( in_use( table[ index ] ) )
				index = ( index + 1 ) % capacity;

			entry_t&   entry     = table[ index ];
			const bool was_empty = entry.m_handle.load( ) == empty;

			// the handle last: from then on readers see the entry.
			entry.m_mask   = mask;
			entry.m_object = object;
			entry.m_state  = state;
			entry.m_handle.store( handle, std::memory_order_release );

			return was_empty;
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
					place( fresh, entry.m_handle.load( ), entry.m_mask, entry.m_object, entry.m_state );
			}

			g_table.store( fresh, std::memory_order_release );
			g_used = g_live;

			// a reader may still be scanning the old table: it goes a few rebuilds later.
			free_array( g_retired[ 0 ], capacity );

			std::memmove( g_retired, g_retired + 1, ( retired_tables - 1 ) * sizeof( entry_t* ) );
			g_retired[ retired_tables - 1 ] = old;
		}

		void add( std::uintptr_t handle, object_t object ) {
			std::lock_guard< std::recursive_mutex > guard{ g_mutex };

			// a stale entry, closed behind our back: this is a new handle.
			if( entry_t* const entry = find( handle ) ) {
				entry->m_mask   = 0;
				entry->m_object = object;
				entry->m_state  = state_t::open;
				return;
			}

			if( g_live >= max_live ) {
				g_overflow = true;
				return;
			}

			// too many tombstones: clear them out first.
			if( g_used + 1 > max_used )
				rebuild( );

			if( place( g_table.load( ), handle, 0, object, state_t::open ) )
				++g_used;

			++g_live;
		}

		// under g_mutex.
		void remove( entry_t& entry ) noexcept {
			entry.m_handle.store( tombstone );
			--g_live;
		}

		// a file is closed for good once nothing has it open. a wait object only if the game closed it: a thread that a
		// load left running may still wait on one made since.
		bool to_close( const entry_t& entry ) noexcept {
			return entry.m_object != object_t::wait_object || entry.m_state == state_t::closed;
		}

		// forget the handles neither the current timeline nor a savestate has open,
		// and close them outside the lock.
		void close_unused( ) {
			static std::uintptr_t doomed[ max_live ];
			std::size_t           count = 0;
			{
				std::lock_guard< std::recursive_mutex > guard{ g_mutex };
				entry_t* const                          table = g_table.load( );
				for( std::size_t index = 0; index < capacity; ++index ) {
					entry_t& entry = table[ index ];
					if( !in_use( entry ) || entry.m_state == state_t::open || entry.m_mask )
						continue;

					if( to_close( entry ) )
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

		// where a savestate's file is.
		void note( slot_t& saved, const entry_t& entry ) noexcept {
			position_t& position = saved.m_files[ saved.m_count++ ];
			position.m_handle    = entry.m_handle.load( );
			if( !os::file_position( position.m_handle, position.m_position, position.m_size ) )
				position.m_size = -1;
		}

		bool closed_by_game( const entry_t& entry ) {
			return entry.m_object == object_t::wait_object ? call_site::wait_object_caller( )
			                                               : call_site::game_caller( );
		}

		bool valid( std::size_t slot ) noexcept {
			return g_installed && slot < max_slots;
		}

	}

	void opened( std::uintptr_t handle, object_t object ) {
		add( handle, object );
	}

	bool closing( std::uintptr_t handle ) {
		if( !maybe_tracked( handle ) )
			return true;

		std::lock_guard< std::recursive_mutex > guard{ g_mutex };
		entry_t* const                          entry = find( handle );
		if( !entry )
			return true;

		// asked first: looking for the caller walks the stack.
		if( !entry->m_mask ) {
			remove( *entry );
			return true;
		}

		// a savestate still needs it: the game's close only ends it for the
		// current timeline, and so does one that closed it before.
		if( entry->m_state != state_t::open || closed_by_game( *entry ) ) {
			entry->m_state = state_t::closed;

			if( entry->m_object == object_t::written_file )
				g_kept_file = handle;

			return false;
		}

		remove( *entry );
		return true;
	}

	void closing_next( ) noexcept {
		std::lock_guard< std::recursive_mutex > guard{ g_mutex };
		g_kept_file = 0;
	}

	slot_mask_t closed( const char* path ) {
		std::uintptr_t file{ };
		slot_mask_t    writers{ };
		{
			std::lock_guard< std::recursive_mutex > guard{ g_mutex };
			file = std::exchange( g_kept_file, 0 );

			// no savestate has it: it is closed.
			if( const entry_t* const entry = file ? find( file ) : nullptr )
				writers = entry->m_mask;
		}

		return writers && path && os::copy_file_to( file, path ) ? 0 : writers;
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

	void lock( ) {
		g_mutex.lock( );
	}

	void unlock( ) {
		g_mutex.unlock( );
	}

	void pin( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		entry_t* const table = g_table.load( );
		for( std::size_t index = 0; index < capacity; ++index )
			if( in_use( table[ index ] ) && table[ index ].m_state == state_t::open )
				table[ index ].m_mask |= slot_bit( slot );
	}

	void switch_to( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		entry_t* const table = g_table.load( );
		for( std::size_t index = 0; index < capacity; ++index ) {
			entry_t& entry = table[ index ];
			if( !in_use( entry ) )
				continue;

			if( entry.m_mask & slot_bit( slot ) )
				entry.m_state = state_t::open;
			else if( entry.m_state == state_t::open )
				entry.m_state = state_t::left_behind;
		}
	}

	void on_save( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		slot_t& saved = g_slots[ slot ];
		if( !saved.m_files )
			saved.m_files = allocate_array< position_t >( max_files );

		if( !saved.m_files ) {
			g_overflow = true;
			return;
		}

		saved.m_count = 0;
		std::lock_guard< std::recursive_mutex > guard{ g_mutex };
		const entry_t* const                    table = g_table.load( );
		for( std::size_t index = 0; index < capacity && saved.m_count < max_files; ++index ) {
			const entry_t& entry = table[ index ];
			const bool     file  = in_use( entry ) && entry.m_object != object_t::wait_object;
			if( file && ( entry.m_mask & slot_bit( slot ) ) )
				note( saved, entry );
		}
	}

	void after_restore( std::size_t slot ) {
		if( !valid( slot ) || !g_slots[ slot ].m_files )
			return;

		{
			std::lock_guard< std::recursive_mutex > guard{ g_mutex };
			entry_t* const                          table = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index ) {
				const entry_t& entry = table[ index ];
				if( !in_use( entry ) || entry.m_state != state_t::open )
					continue;

				if( const position_t* const saved = saved_position( slot, entry.m_handle.load( ) ) )
					put_back( *saved, entry.m_object == object_t::written_file );
			}
		}

		close_unused( );
	}

	void on_drop( std::size_t slot ) {
		if( !valid( slot ) )
			return;

		{
			std::lock_guard< std::recursive_mutex > guard{ g_mutex };
			entry_t* const                          table = g_table.load( );
			for( std::size_t index = 0; index < capacity; ++index )
				if( in_use( table[ index ] ) )
					table[ index ].m_mask &= ~slot_bit( slot );
		}

		close_unused( );
		free_array( g_slots[ slot ].m_files, max_files );
		g_slots[ slot ] = slot_t{ };
	}

}
