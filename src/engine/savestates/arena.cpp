// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "arena.h"

#include "page_array.h"
#include "snapshot_memory.h"
#include "os.h"

#include <cstdio>
#include <cstring>
#include <mutex>

namespace p2sr::savestates::arena {

	namespace {

		// a block: +0 the previous block's size (valid only when flag_previous_free
		// is set), +4 its own size and flags, +8 the payload (a free block's list
		// links). sizes are multiples of 16 and every header sits 8 bytes
		// before a 16-byte boundary, so every payload is 16-byte aligned, as
		// tier0's own heap returns it (the game's SSE code relies on it). the
		// heap ends with a 0-sized sentinel header at the top.
		constexpr std::uint32_t flag_free{ 1 };
		constexpr std::uint32_t flag_previous_free{ 2 };
		constexpr std::uint32_t flag_frozen{ 4 };
		constexpr std::uint32_t flag_mask{ 7 };

		constexpr std::uint32_t alignment{ 16 };
		constexpr std::uint32_t header_size{ 8 };
		constexpr std::uint32_t min_block{ 16 };
		constexpr std::uint32_t second_level_log{ 4 };
		constexpr std::uint32_t second_level_count{ 1u << second_level_log };
		constexpr std::uint32_t first_level_shift{ second_level_log + 4 };  // the first class starts at 256 bytes
		constexpr std::uint32_t small_size{ 1u << first_level_shift };
		constexpr std::uint32_t first_level_count{ 26 };
		constexpr std::size_t   commit_step{ 4u << 20 };
		constexpr std::uint32_t grow_min{ 1u << 20 };
		constexpr std::size_t   max_request{ 0x7fff0000 };
		constexpr std::size_t   least_reserve{ 256u << 20 };
		constexpr std::size_t   reserve_step{ 128u << 20 };

		struct header_t {
			std::uint32_t m_previous_size;
			std::uint32_t m_size_flags;
		};

		struct links_t {
			header_t* m_next;
			header_t* m_previous;
		};

		struct control_t {
			std::uint32_t m_top;  // the sentinel's address
			std::uint32_t m_first_bitmap;
			std::uint32_t m_second_bitmap[ first_level_count ];
			header_t*     m_heads[ first_level_count ][ second_level_count ];
		};

		bool g_out_of_memory{ };  // a list being built couldn't grow: it is incomplete

		// a growing array outside the arena (pages of its own), never on any
		// heap the game uses.
		template < typename value_t >
		struct page_array_t {
			value_t*    m_data{ };
			std::size_t m_count{ };
			std::size_t m_capacity{ };

			bool push( const value_t& value ) {
				if( m_count == m_capacity && !grow( ) ) {
					g_out_of_memory = true;
					return false;
				}

				m_data[ m_count++ ] = value;
				return true;
			}

			void clear( ) noexcept {
				m_count = 0;
			}

			bool grow( ) {
				const std::size_t capacity = m_capacity ? m_capacity * 2 : 4096;
				value_t* const    data     = allocate_array< value_t >( capacity );
				if( !data )
					return false;

				// move the values over.
				if( m_data )
					std::memcpy( data, m_data, m_count * sizeof( value_t ) );

				free_array( m_data, m_capacity );
				m_data     = data;
				m_capacity = capacity;

				return true;
			}
		};

		std::mutex                g_lock;
		std::uintptr_t            g_base{ };
		std::uintptr_t            g_reserve_end{ };
		std::uintptr_t            g_commit_end{ };
		std::uintptr_t            g_heap_start{ };
		std::uintptr_t            g_low{ 1 };  // [g_low, g_high): the heap, for contains( )
		std::uintptr_t            g_high{ 1 };
		control_t*                g_control{ };
		bool                      g_snapshot{ };
		std::uintptr_t            g_snapshot_top{ };
		page_array_t< header_t* > g_deferred;       // frozen blocks freed after the snapshot
		page_array_t< range_t >   g_snapshot_free;  // the free blocks at the snapshot, sorted
		page_array_t< range_t >   g_usable;         // the ranges a restore rebuilds

		std::uint32_t block_size( const header_t* block ) noexcept {
			return block->m_size_flags & ~flag_mask;
		}

		header_t* next_block( header_t* block ) noexcept {
			return reinterpret_cast< header_t* >( reinterpret_cast< char* >( block ) + block_size( block ) );
		}

		header_t* previous_block( header_t* block ) noexcept {
			return reinterpret_cast< header_t* >( reinterpret_cast< char* >( block ) - block->m_previous_size );
		}

		links_t* links( header_t* block ) noexcept {
			return reinterpret_cast< links_t* >( block + 1 );
		}

		header_t* header_of( const void* pointer ) noexcept {
			return const_cast< header_t* >( static_cast< const header_t* >( pointer ) - 1 );
		}

		header_t* at( std::uintptr_t address ) noexcept {
			return reinterpret_cast< header_t* >( address );
		}

		std::uintptr_t address_of( const header_t* block ) noexcept {
			return reinterpret_cast< std::uintptr_t >( block );
		}

		int highest_bit( std::uint32_t value ) noexcept {
			int bit = -1;
			while( value ) {
				value >>= 1;
				++bit;
			}

			return bit;
		}

		int lowest_bit( std::uint32_t value ) noexcept {
			if( !value )
				return -1;

			int bit = 0;
			while( !( value & 1 ) ) {
				value >>= 1;
				++bit;
			}

			return bit;
		}

		// the size class a block of this size is listed in.
		void mapping( std::uint32_t size, std::uint32_t& first, std::uint32_t& second ) noexcept {
			if( size < small_size ) {
				first  = 0;
				second = size >> 4;

				return;
			}

			const int bit = highest_bit( size );
			second        = ( size >> ( bit - static_cast< int >( second_level_log ) ) ) ^ second_level_count;
			first         = static_cast< std::uint32_t >( bit - static_cast< int >( first_level_shift - 1 ) );
		}

		void insert_free( header_t* block ) noexcept {
			std::uint32_t first{ };
			std::uint32_t second{ };
			mapping( block_size( block ), first, second );

			// it goes first in its class's list.
			header_t* head             = g_control->m_heads[ first ][ second ];
			links( block )->m_next     = head;
			links( block )->m_previous = nullptr;

			if( head )
				links( head )->m_previous = block;

			// the class has a block now.
			g_control->m_heads[ first ][ second ] = block;
			g_control->m_first_bitmap |= 1u << first;
			g_control->m_second_bitmap[ first ] |= 1u << second;
		}

		void remove_free( header_t* block ) noexcept {
			std::uint32_t first{ };
			std::uint32_t second{ };
			mapping( block_size( block ), first, second );

			// its neighbours in the list point past it.
			links_t* link = links( block );
			if( link->m_previous )
				links( link->m_previous )->m_next = link->m_next;
			else
				g_control->m_heads[ first ][ second ] = link->m_next;

			if( link->m_next )
				links( link->m_next )->m_previous = link->m_previous;

			// was it the last one of its class?
			if( !g_control->m_heads[ first ][ second ] ) {
				g_control->m_second_bitmap[ first ] &= ~( 1u << second );

				if( !g_control->m_second_bitmap[ first ] )
					g_control->m_first_bitmap &= ~( 1u << first );
			}
		}

		// the smallest block find_free is sure to find for need: every block of
		// its size class is big enough. 0: too big for any class.
		std::uint32_t searched_size( std::uint32_t need ) noexcept {
			if( need < small_size )
				return need;

			const int           class_bit = highest_bit( need ) - static_cast< int >( second_level_log );
			const std::uint32_t round     = ( 1u << class_bit ) - 1;
			return need > 0xffffffffu - round ? 0 : need + round;
		}

		header_t* find_free( std::uint32_t need ) noexcept {
			const std::uint32_t size = searched_size( need );
			if( !size )
				return nullptr;

			std::uint32_t first{ };
			std::uint32_t second{ };
			mapping( size, first, second );

			if( first >= first_level_count )
				return nullptr;

			// a class with blocks at least this big, else the next bigger range of classes.
			std::uint32_t second_map = g_control->m_second_bitmap[ first ] & ( ~0u << second );
			if( !second_map ) {
				const std::uint32_t first_map = first + 1 < 32 ? g_control->m_first_bitmap & ( ~0u << ( first + 1 ) )
				                                               : 0;
				if( !first_map )
					return nullptr;

				first      = static_cast< std::uint32_t >( lowest_bit( first_map ) );
				second_map = g_control->m_second_bitmap[ first ];
			}

			second = static_cast< std::uint32_t >( lowest_bit( second_map ) );
			return g_control->m_heads[ first ][ second ];
		}

		// make the arena's memory usable up to end, in steps of commit_step.
		bool ensure_commit( std::uintptr_t end ) noexcept {
			if( end <= g_commit_end )
				return true;

			std::uintptr_t want = ( end + commit_step - 1 ) & ~static_cast< std::uintptr_t >( commit_step - 1 );
			if( want > g_reserve_end )
				want = g_reserve_end;

			if( want < end || !os::commit_pages( reinterpret_cast< void* >( g_commit_end ), want - g_commit_end ) )
				return false;

			g_commit_end = want;
			return true;
		}

		// extend the heap by at least need bytes at the top. lock held.
		bool grow( std::uint32_t need ) noexcept {
			const std::uintptr_t old_top = g_control->m_top;
			std::uintptr_t       delta   = ( static_cast< std::uintptr_t >( need ) + grow_min + 0xffff ) &
			                       ~static_cast< std::uintptr_t >( 0xffff );

			// near the end of the reservation, whatever still fits.
			std::uintptr_t new_top = old_top + delta;
			if( new_top + header_size > g_reserve_end ) {
				delta = ( g_reserve_end - header_size - old_top ) & ~static_cast< std::uintptr_t >( alignment - 1 );
				if( delta < need )
					return false;

				new_top = old_top + delta;
			}

			if( !ensure_commit( new_top + header_size ) )
				return false;

			// the old sentinel becomes a free block.
			header_t* block     = at( old_top );
			block->m_size_flags = static_cast< std::uint32_t >( delta ) | flag_free |
			                      ( block->m_size_flags & flag_previous_free );
			header_t* sentinel        = at( new_top );
			sentinel->m_size_flags    = flag_previous_free;
			sentinel->m_previous_size = static_cast< std::uint32_t >( delta );
			g_control->m_top          = static_cast< std::uint32_t >( new_top );
			g_high                    = new_top;

			// it joins the free block before it.
			if( block->m_size_flags & flag_previous_free ) {
				header_t* previous = previous_block( block );
				remove_free( previous );
				previous->m_size_flags = ( block_size( previous ) + static_cast< std::uint32_t >( delta ) ) |
				                         flag_free | ( previous->m_size_flags & flag_previous_free );
				sentinel->m_previous_size = block_size( previous );
				block                     = previous;
			}

			insert_free( block );
			return true;
		}

		// mark the free block (already off its list) used with size need, splitting it.
		void take( header_t* block, std::uint32_t need ) noexcept {
			const std::uint32_t size      = block_size( block );
			const std::uint32_t remainder = size - need;
			const std::uint32_t keep      = block->m_size_flags & flag_previous_free;

			// is there enough left over for a block of its own?
			if( remainder >= min_block ) {
				block->m_size_flags    = need | keep;
				header_t* rest         = at( address_of( block ) + need );
				rest->m_size_flags     = remainder | flag_free;
				header_t* after        = next_block( rest );
				after->m_previous_size = remainder;
				after->m_size_flags |= flag_previous_free;
				insert_free( rest );
			}
			else {
				block->m_size_flags = size | keep;
				next_block( block )->m_size_flags &= ~flag_previous_free;
			}
		}

		// really free a used block, merging it with free neighbours. lock held.
		void release( header_t* block ) noexcept {
			std::uint32_t size = block_size( block );
			header_t*     next = at( address_of( block ) + size );

			// join the free blocks on both sides.
			if( block->m_size_flags & flag_previous_free ) {
				header_t* previous = previous_block( block );
				remove_free( previous );
				size += block_size( previous );
				block = previous;
			}

			if( next->m_size_flags & flag_free ) {
				remove_free( next );
				size += block_size( next );
			}

			// tell the block after it.
			block->m_size_flags    = size | flag_free;
			header_t* after        = at( address_of( block ) + size );
			after->m_previous_size = size;
			after->m_size_flags |= flag_previous_free;
			insert_free( block );
		}

		std::uint32_t need_for( std::size_t size ) noexcept {
			const auto need = static_cast< std::uint32_t >( ( size + header_size + alignment - 1 ) &
			                                                ~static_cast< std::size_t >( alignment - 1 ) );

			return need < min_block ? min_block : need;
		}

		void* allocate_locked( std::size_t size ) noexcept {
			if( size > max_request )
				return nullptr;

			const std::uint32_t need  = need_for( size );
			header_t*           block = find_free( need );
			if( !block ) {
				// a block of just need bytes could land one size class too low
				// to be found: from 32 MB on, grow_min no longer makes up for it.
				if( !grow( searched_size( need ) ) )
					return nullptr;

				block = find_free( need );
				if( !block )
					return nullptr;
			}

			remove_free( block );
			take( block, need );

			return block + 1;
		}

		void free_locked( void* pointer ) noexcept {
			header_t* block = header_of( pointer );
			if( block->m_size_flags & flag_free )
				return;  // freed twice: ignored

			// a snapshot needs it: it is freed when that is dropped.
			if( ( block->m_size_flags & flag_frozen ) && g_snapshot ) {
				g_deferred.push( block );
				return;
			}

			release( block );
		}

		// g_usable: the ranges free at the snapshot, plus the heap's growth since.
		void build_usable_ranges( std::uintptr_t current_top ) {
			g_usable.clear( );

			for( std::size_t index = 0; index < g_snapshot_free.m_count; ++index )
				g_usable.push( g_snapshot_free.m_data[ index ] );

			if( current_top <= g_snapshot_top )
				return;

			// the growth joins a free range that ended at the snapshot's top.
			if( g_usable.m_count && g_usable.m_data[ g_usable.m_count - 1 ].m_end == g_snapshot_top )
				g_usable.m_data[ g_usable.m_count - 1 ].m_end = current_top;
			else
				g_usable.push( range_t{ g_snapshot_top, current_top } );
		}

		// what is wrong with a block, given the one before it; null when nothing is.
		const char* block_problem( header_t* block, bool previous_free, std::uint32_t previous_size ) noexcept {
			const std::uint32_t  length = block_size( block );
			const std::uintptr_t start  = address_of( block );
			if( length < min_block || start + length > g_control->m_top )
				return "bad block size";

			if( length % alignment || ( start + header_size ) % alignment )
				return "misaligned block";

			const bool says_free = ( block->m_size_flags & flag_previous_free ) != 0;
			if( says_free != previous_free || ( previous_free && block->m_previous_size != previous_size ) )
				return "previous block mismatch";

			if( previous_free && ( block->m_size_flags & flag_free ) )
				return "adjacent free blocks";

			return nullptr;
		}

		// walk every block from the bottom to the sentinel, counting the free ones.
		bool check_blocks( std::size_t& free_blocks, char* error, std::size_t size ) noexcept {
			header_t*       block         = at( g_heap_start );
			header_t* const top           = at( g_control->m_top );
			bool            previous_free = false;
			std::uint32_t   previous_size = 0;

			while( block < top ) {
				if( const char* const problem = block_problem( block, previous_free, previous_size ) ) {
					std::snprintf( error, size, "%s at %p", problem, static_cast< void* >( block ) );
					return false;
				}

				previous_free = ( block->m_size_flags & flag_free ) != 0;
				previous_size = block_size( block );
				free_blocks += previous_free;
				block = next_block( block );
			}

			const bool says_free = ( top->m_size_flags & flag_previous_free ) != 0;
			if( block != top || says_free != previous_free ) {
				std::snprintf( error, size, "the walk doesn't end at the sentinel" );
				return false;
			}

			return true;
		}

		// is the entry a free block in the list of its own class, linked both ways?
		bool listed_right( header_t* entry, header_t* previous, std::uint32_t first, std::uint32_t second ) noexcept {
			std::uint32_t own_first{ };
			std::uint32_t own_second{ };
			mapping( block_size( entry ), own_first, own_second );

			const bool is_free   = ( entry->m_size_flags & flag_free ) != 0;
			const bool own_class = own_first == first && own_second == second;

			return is_free && own_class && links( entry )->m_previous == previous;
		}

		// walk every free list, counting the entries. more of them than free
		// blocks is a list that runs in a circle.
		bool check_lists( std::size_t free_blocks, std::size_t& listed, char* error, std::size_t size ) noexcept {
			for( std::uint32_t index = 0; index < first_level_count * second_level_count; ++index ) {
				const std::uint32_t first  = index / second_level_count;
				const std::uint32_t second = index % second_level_count;
				header_t*           entry  = g_control->m_heads[ first ][ second ];

				const bool marked = ( g_control->m_second_bitmap[ first ] >> second ) & 1;
				if( marked != ( entry != nullptr ) ) {
					std::snprintf( error, size, "bitmap mismatch at class %u/%u", first, second );
					return false;
				}

				for( header_t* previous = nullptr; entry; previous = entry, entry = links( entry )->m_next ) {
					if( !listed_right( entry, previous, first, second ) || ++listed > free_blocks ) {
						std::snprintf( error, size, "bad free list entry %p", static_cast< void* >( entry ) );
						return false;
					}
				}
			}

			return true;
		}

		void apply_deferred_locked( ) noexcept {
			for( std::size_t index = 0; index < g_deferred.m_count; ++index )
				release( g_deferred.m_data[ index ] );

			g_deferred.clear( );
		}

		// that much address space, with its first pages committed.
		bool reserve_range( std::size_t reserve ) {
			void* const range = os::reserve_watched( reserve );
			if( !range )
				return false;

			g_base        = reinterpret_cast< std::uintptr_t >( range );
			g_reserve_end = g_base + reserve;
			g_commit_end  = g_base;

			return ensure_commit( g_base + 0x10000 );
		}

	}

	bool initialize( std::size_t reserve ) {
		if( g_control )
			return true;

		// the requested size, else smaller ones.
		reserve = ( reserve + 0xffff ) & ~std::size_t{ 0xffff };
		while( reserve >= least_reserve && !reserve_range( reserve ) )
			reserve -= reserve_step;

		if( reserve < least_reserve )
			return false;

		g_control = reinterpret_cast< control_t* >( g_base );
		std::memset( g_control, 0, sizeof( control_t ) );

		// the first payload on a 16-byte boundary.
		g_heap_start = ( ( g_base + sizeof( control_t ) + 63 ) & ~static_cast< std::uintptr_t >( 63 ) ) + header_size;

		// only the sentinel; the first allocation grows the heap.
		header_t* sentinel        = at( g_heap_start );
		sentinel->m_previous_size = 0;
		sentinel->m_size_flags    = 0;
		g_control->m_top          = static_cast< std::uint32_t >( g_heap_start );
		g_low                     = g_heap_start;
		g_high                    = g_heap_start;

		return true;
	}

	std::uintptr_t base( ) noexcept {
		return g_base;
	}

	std::uintptr_t end( ) noexcept {
		return g_reserve_end;
	}

	bool contains( const void* pointer ) noexcept {
		return reinterpret_cast< std::uintptr_t >( pointer ) - g_low < g_high - g_low;
	}

	void* allocate( std::size_t size ) {
		std::lock_guard< std::mutex > guard{ g_lock };
		return allocate_locked( size );
	}

	void free( void* pointer ) {
		if( !pointer )
			return;

		std::lock_guard< std::mutex > guard{ g_lock };
		free_locked( pointer );
	}

	std::size_t usable_size( const void* pointer ) noexcept {
		return block_size( header_of( pointer ) ) - header_size;
	}

	void* reallocate( void* pointer, std::size_t size ) {
		if( !pointer )
			return allocate( size );

		header_t*           block   = header_of( pointer );
		const std::uint32_t current = block_size( block ) - header_size;
		if( size <= current )
			return pointer;

		if( size > max_request )
			return nullptr;

		const std::uint32_t           need = need_for( size );
		std::lock_guard< std::mutex > guard{ g_lock };

		// grow in place into a free neighbour, unless a snapshot froze it.
		header_t*           next   = next_block( block );
		const std::uint32_t total  = block_size( block ) + block_size( next );
		const bool          frozen = ( block->m_size_flags & flag_frozen ) != 0;
		if( !frozen && ( next->m_size_flags & flag_free ) && total >= need ) {
			remove_free( next );
			block->m_size_flags = total | ( block->m_size_flags & flag_previous_free );
			take( block, need );

			return pointer;
		}

		// else into a new block.
		void* moved = allocate_locked( size );
		if( moved ) {
			std::memcpy( moved, pointer, current );
			free_locked( pointer );
		}

		return moved;
	}

	void lock( ) {
		g_lock.lock( );
	}

	void unlock( ) {
		g_lock.unlock( );
	}

	bool check( char* error, std::size_t size ) {
		std::lock_guard< std::mutex > guard{ g_lock };

		if( !g_control ) {
			std::snprintf( error, size, "no arena" );
			return false;
		}

		std::size_t free_walked = 0;
		if( !check_blocks( free_walked, error, size ) )
			return false;

		std::size_t free_listed = 0;
		if( !check_lists( free_walked, free_listed, error, size ) )
			return false;

		if( free_listed != free_walked ) {
			std::snprintf( error, size, "%u free blocks, %u listed", static_cast< unsigned >( free_walked ),
			               static_cast< unsigned >( free_listed ) );
			return false;
		}

		return true;
	}

	std::uintptr_t begin_snapshot( ) {
		apply_deferred_locked( );
		g_out_of_memory = false;
		g_snapshot_free.clear( );

		// freeze every used block, and list the free ones.
		header_t*       block = at( g_heap_start );
		header_t* const top   = at( g_control->m_top );
		while( block < top && block_size( block ) ) {
			if( block->m_size_flags & flag_free ) {
				block->m_size_flags &= ~flag_frozen;
				const std::uintptr_t start = address_of( block );
				g_snapshot_free.push( range_t{ start, start + block_size( block ) } );
			}
			else {
				block->m_size_flags |= flag_frozen;
			}

			block = next_block( block );
		}

		// an incomplete list of free ranges: no snapshot.
		if( g_out_of_memory ) {
			g_snapshot_free.clear( );
			return 0;
		}

		g_snapshot_top = g_control->m_top;
		g_snapshot     = true;

		return g_snapshot_top + header_size;
	}

	const range_t* snapshot_free_ranges( std::size_t& count, std::uintptr_t& top ) noexcept {
		count = g_snapshot_free.m_count;
		top   = g_snapshot_top;

		return g_snapshot_free.m_data;
	}

	void end_snapshot( ) {
		os::reset_written( reinterpret_cast< void* >( g_base ), g_commit_end - g_base );
	}

	void drop_snapshot( ) {
		apply_deferred_locked( );
		g_snapshot = false;
		g_snapshot_free.clear( );
	}

	bool begin_full_restore( const range_t* free_ranges, std::size_t count, std::uintptr_t top ) {
		// read before the image, and its control block, is copied back.
		const std::uintptr_t current_top = g_control->m_top;
		g_out_of_memory                  = false;
		g_snapshot_free.clear( );

		// its free ranges are the snapshot's from now on.
		for( std::size_t index = 0; index < count; ++index )
			g_snapshot_free.push( free_ranges[ index ] );

		g_snapshot_top = top;
		g_snapshot     = true;

		// the frees of the timeline being replaced.
		g_deferred.clear( );
		build_usable_ranges( current_top > top ? current_top : top );

		return !g_out_of_memory;
	}

	bool collect_zombies( ) {
		g_out_of_memory = false;
		build_usable_ranges( g_control->m_top );

		// every usable range must still be a run of whole blocks.
		for( std::size_t index = 0; index < g_usable.m_count; ++index ) {
			header_t*       block = at( g_usable.m_data[ index ].m_start );
			header_t* const end   = at( g_usable.m_data[ index ].m_end );
			while( block < end && block_size( block ) )
				block = next_block( block );

			if( block != end )
				return false;
		}

		return !g_out_of_memory;
	}

	std::size_t written_pages( std::uintptr_t start, std::uintptr_t end, std::uintptr_t* out, std::size_t max,
	                           bool& overflow ) {
		overflow = false;

		if( end > g_commit_end )
			end = g_commit_end;

		if( end <= start )
			return 0;

		return os::written_pages( reinterpret_cast< const void* >( start ), end - start, out, max, overflow );
	}

	void finish_restore( ) {
		// the control block is the snapshot's now: rebuild its free lists over
		// the usable ranges, every block allocated since the snapshot freed.
		std::uintptr_t current_top = g_usable.m_count ? g_usable.m_data[ g_usable.m_count - 1 ].m_end : 0;
		if( current_top < g_snapshot_top )
			current_top = g_snapshot_top;

		// start with empty lists.
		std::memset( g_control->m_second_bitmap, 0, sizeof( g_control->m_second_bitmap ) );
		std::memset( g_control->m_heads, 0, sizeof( g_control->m_heads ) );
		g_control->m_first_bitmap = 0;
		g_control->m_top          = static_cast< std::uint32_t >( current_top );

		// every usable range becomes one free block.
		for( std::size_t index = 0; index < g_usable.m_count; ++index ) {
			const range_t range = g_usable.m_data[ index ];
			header_t*     block = at( range.m_start );
			block->m_size_flags = static_cast< std::uint32_t >( range.m_end - range.m_start ) | flag_free;
			insert_free( block );

			// the block after the range: the sentinel at the top, else a frozen
			// block of the image.
			header_t* after = at( range.m_end );
			if( range.m_end == current_top )
				after->m_size_flags = 0;

			after->m_size_flags |= flag_previous_free;
			after->m_previous_size = static_cast< std::uint32_t >( range.m_end - range.m_start );
		}

		// no usable range reaches the top: the sentinel came back with the image.
		if( !g_usable.m_count || g_usable.m_data[ g_usable.m_count - 1 ].m_end != current_top )
			at( current_top )->m_size_flags &= flag_previous_free;

		g_high = current_top;
		g_deferred.clear( );
		os::reset_written( reinterpret_cast< void* >( g_base ), g_commit_end - g_base );
	}

	void heap_span( std::uintptr_t& low, std::uintptr_t& high ) noexcept {
		low  = g_heap_start;
		high = g_control ? g_control->m_top : g_heap_start;
	}

}
