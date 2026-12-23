#include "allocator_hook.h"

#include "arena.h"
#include "patches.h"

#include <malloc.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::savestates::allocator_hook {

	// tier0's allocator takes its memory from the C library's malloc, and the
	// game's modules call it themselves too. all of them import these
	// instead. a block from outside (a library's, or one from a full arena)
	// is told by its address and goes back where it came from.
	namespace {

		bool             g_installed{ };
		std::atomic_bool g_overflow{ };

		void* allocate( std::size_t size ) {
			if( void* const block = arena::allocate( size ) )
				return block;

			g_overflow.store( true, std::memory_order_relaxed );
			return std::malloc( size );
		}

		void free( void* pointer ) {
			if( arena::contains( pointer ) )
				arena::free( pointer );
			else
				std::free( pointer );
		}

		void* allocate_cleared( std::size_t count, std::size_t size ) {
			if( size && count > static_cast< std::size_t >( -1 ) / size )
				return nullptr;

			void* const block = allocate( count * size );
			if( block )
				std::memset( block, 0, count * size );

			return block;
		}

		std::size_t usable_size( void* pointer ) {
			return arena::contains( pointer ) ? arena::usable_size( pointer ) : malloc_usable_size( pointer );
		}

		void* reallocate( void* pointer, std::size_t size ) {
			if( !pointer )
				return allocate( size );

			if( !size ) {
				free( pointer );
				return nullptr;
			}

			if( arena::contains( pointer ) )
				if( void* const moved = arena::reallocate( pointer, size ) )
					return moved;

			void* const moved = allocate( size );
			if( moved ) {
				const std::size_t old = usable_size( pointer );
				std::memcpy( moved, pointer, old < size ? old : size );
				free( pointer );
			}

			return moved;
		}

		char* duplicate( const char* text ) {
			const std::size_t size  = std::strlen( text ) + 1;
			void* const       block = allocate( size );

			return static_cast< char* >( block ? std::memcpy( block, text, size ) : nullptr );
		}

	}

	bool install_early( std::uintptr_t, std::size_t arena_reserve, char* error, std::size_t size ) {
		if( g_installed )
			return true;

		// the arena: the requested size, else smaller ones down to 256 MB.
		std::size_t reserve = arena_reserve;
		while( reserve >= ( 256u << 20 ) && !arena::initialize( reserve ) )
			reserve -= 128u << 20;

		if( reserve < ( 256u << 20 ) ) {
			std::snprintf( error, size, "the arena's address space couldn't be reserved" );
			return false;
		}

		g_installed = replace_import( "malloc", reinterpret_cast< void* >( &allocate ) ) &&
		              replace_import( "calloc", reinterpret_cast< void* >( &allocate_cleared ) ) &&
		              replace_import( "realloc", reinterpret_cast< void* >( &reallocate ) ) &&
		              replace_import( "free", reinterpret_cast< void* >( &free ) ) &&
		              replace_import( "strdup", reinterpret_cast< void* >( &duplicate ) ) &&
		              replace_import( "malloc_usable_size", reinterpret_cast< void* >( &usable_size ) );

		return g_installed;
	}

	// vstdlib's KeyValues pool allocates like every other module.
	bool install_key_values( std::uintptr_t ) {
		return g_installed;
	}

	// the imports are the game's modules', not one table: installed( ) says.
	bool check_table( std::uintptr_t, std::size_t& checked, std::size_t& foreign ) {
		checked = foreign = 0;
		return false;
	}

	bool installed( ) noexcept {
		return g_installed;
	}

	bool key_values_installed( ) noexcept {
		return g_installed;
	}

	bool overflowed( ) noexcept {
		return g_overflow.load( std::memory_order_relaxed );
	}

}
