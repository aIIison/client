#include "waits.h"

#include "patches.h"
#include "pin_set.h"

#include <pthread.h>
#include <semaphore.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace p2sr::savestates::waits {

	namespace {

		constexpr std::size_t max_bytes{ std::max( sizeof( pthread_cond_t ), sizeof( sem_t ) ) };

		// open addressing with tombstones. an object destroyed while a
		// savestate has it stays as a dead entry.
		struct entry_t {
			void*         m_object;
			std::uint32_t m_size;
			slot_mask_t   m_mask;
			bool          m_alive;
			std::uint8_t  m_bytes[ max_bytes ];
		};

		constexpr std::size_t capacity{ std::size_t{ 1 } << 15 };
		entry_t               g_entries[ capacity ]{ };
		std::mutex            g_mutex;
		void* const           tombstone{ reinterpret_cast< void* >( 1 ) };

		std::size_t home( const void* object ) noexcept {
			return ( ( reinterpret_cast< std::uintptr_t >( object ) >> 2 ) * 2654435761u ) & ( capacity - 1 );
		}

		bool in_use( const entry_t& entry ) noexcept {
			return entry.m_object && entry.m_object != tombstone;
		}

		bool has( const entry_t& entry, std::size_t slot ) noexcept {
			return ( entry.m_mask & slot_bit( slot ) ) != 0;
		}

		// the object's entry, made when add is set; null when there is none.
		entry_t* find( void* object, bool add ) noexcept {
			// up to the first entry that was never used, noting the first free one.
			entry_t*    room  = nullptr;
			std::size_t index = home( object );
			for( std::size_t tried = 0; tried < capacity; ++tried ) {
				entry_t& entry = g_entries[ index ];
				if( entry.m_object == object )
					return &entry;

				if( !room && !in_use( entry ) )
					room = &entry;

				if( !entry.m_object )
					break;

				index = ( index + 1 ) % capacity;
			}

			if( !add || !room )
				return nullptr;

			*room          = entry_t{ };
			room->m_object = object;

			return room;
		}

		void made( void* object, std::size_t size ) {
			std::lock_guard< std::mutex > guard{ g_mutex };

			if( entry_t* const entry = find( object, true ) ) {
				entry->m_size  = static_cast< std::uint32_t >( size );
				entry->m_mask  = 0;
				entry->m_alive = true;
			}
		}

		void gone( void* object ) {
			std::lock_guard< std::mutex > guard{ g_mutex };
			entry_t* const                entry = find( object, false );
			if( !entry )
				return;

			entry->m_alive = false;

			if( !entry->m_mask )
				entry->m_object = tombstone;
		}

		int condition_init( pthread_cond_t* condition, const pthread_condattr_t* attributes ) {
			made( condition, sizeof( *condition ) );
			return pthread_cond_init( condition, attributes );
		}

		int condition_destroy( pthread_cond_t* condition ) {
			gone( condition );
			return pthread_cond_destroy( condition );
		}

		int semaphore_init( sem_t* semaphore, int shared, unsigned value ) {
			made( semaphore, sizeof( *semaphore ) );
			return sem_init( semaphore, shared, value );
		}

		int semaphore_destroy( sem_t* semaphore ) {
			gone( semaphore );
			return sem_destroy( semaphore );
		}

	}

	bool install( ) {
		return replace_import( "pthread_cond_init", reinterpret_cast< void* >( &condition_init ) ) &&
		       replace_import( "pthread_cond_destroy", reinterpret_cast< void* >( &condition_destroy ) ) &&
		       replace_import( "sem_init", reinterpret_cast< void* >( &semaphore_init ) ) &&
		       replace_import( "sem_destroy", reinterpret_cast< void* >( &semaphore_destroy ) );
	}

	void on_save( std::size_t slot ) {
		std::lock_guard< std::mutex > guard{ g_mutex };

		for( entry_t& entry : g_entries )
			if( in_use( entry ) && entry.m_alive )
				entry.m_mask |= slot_bit( slot );
	}

	void on_drop( std::size_t slot ) {
		std::lock_guard< std::mutex > guard{ g_mutex };

		for( entry_t& entry : g_entries ) {
			if( !in_use( entry ) )
				continue;

			// a destroyed one no savestate has any more is forgotten.
			entry.m_mask &= ~slot_bit( slot );
			if( !entry.m_alive && !entry.m_mask )
				entry.m_object = tombstone;
		}
	}

	// no lock here: a stopped thread may hold it.
	void keep( std::size_t slot ) {
		for( entry_t& entry : g_entries )
			if( in_use( entry ) && entry.m_alive && has( entry, slot ) )
				std::memcpy( entry.m_bytes, entry.m_object, entry.m_size );
	}

	void put_back( std::size_t slot ) {
		for( entry_t& entry : g_entries ) {
			if( !in_use( entry ) )
				continue;

			// the savestate's objects are the live ones now.
			const bool restored = has( entry, slot );
			if( restored && entry.m_alive )
				std::memcpy( entry.m_object, entry.m_bytes, entry.m_size );

			entry.m_alive = restored;
			if( !restored && !entry.m_mask )
				entry.m_object = tombstone;
		}
	}

}
