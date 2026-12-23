// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "savestates.h"

#include "address_space.h"
#include "allocator_hook.h"
#include "arena.h"
#include "copy_pool.h"
#include "engine_signatures.h"
#include "guards.h"
#include "interfaces/client.h"
#include "interfaces/filesystem.h"
#include "interfaces/input_system.h"
#include "interfaces/sound.h"
#include "interfaces/thread_pool.h"
#include "kept_memory.h"
#include "module.h"
#include "os.h"
#include "rtti.h"
#include "snapshot_memory.h"
#include "waits.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace p2sr::savestates {

	namespace {

		using clock_t = std::chrono::steady_clock;

		double elapsed_ms( clock_t::time_point since ) noexcept {
			return std::chrono::duration< double, std::milli >( clock_t::now( ) - since ).count( );
		}

		constexpr std::size_t page{ 0x1000 };

		std::size_t round_up( std::size_t value, std::size_t to ) noexcept {
			return ( value + to - 1 ) & ~( to - 1 );
		}

		// ---- the engine's side: what is stopped, cleared and kept ----------------

		bool                 g_attached{ };
		const char*          g_drop_reason{ };  // why the last level change took the savestates; null when it didn't
		char                 g_unavailable[ 160 ]{ "instant savestates aren't installed" };
		sdk::IThreadPool*    g_thread_pool{ };
		sdk::IFileSystem*    g_file_system{ };
		sdk::IBaseClientDLL* g_client{ };
		sdk::IInputSystem*   g_input_system{ };
		sdk::IEngineSound*   g_sound{ };
		KeptMemory           g_kept;           // CEngine's real-time frame clock, then the held input
		bool                 g_held_input{ };  // the held input is among g_kept
		bool                 g_pool_suspended{ };
		bool                 g_files_suspended{ };

		const game::engine_signatures_t& signatures( ) noexcept {
			return game::portal2_engine_signatures( );
		}

		// finish and pause the job pool and the async reads, so no job runs
		// while memory is copied.
		void quiesce( ) {
			if( g_file_system ) {
				g_file_system->AsyncFinishAll( 0 );
				g_files_suspended = g_file_system->AsyncSuspend( );
			}

			if( g_thread_pool ) {
				g_thread_pool->SuspendExecution( );
				g_pool_suspended = true;
			}
		}

		void resume( ) {
			if( g_thread_pool && g_pool_suspended )
				g_thread_pool->ResumeExecution( );

			if( g_file_system && g_files_suspended )
				g_file_system->AsyncResume( );

			g_pool_suspended = g_files_suspended = false;
		}

		// ---- what is copied besides the arena -----------------------------------

		// a writable section of a game module, or a run of committed pages the
		// engine reserved itself (m_allocation: its reservation; 0 for a
		// module), and where its copy is in the store.
		struct segment_t {
			std::uintptr_t m_address;
			std::uintptr_t m_allocation;
			std::size_t    m_offset;
			std::size_t    m_size;
		};

		constexpr std::size_t max_module_sections{ 96 };
		constexpr std::size_t max_reserved_runs{ 8192 };
		constexpr std::size_t max_segments{ max_module_sections + max_reserved_runs };

		struct section_span_t {
			std::uintptr_t m_start;
			std::uintptr_t m_end;
		};

		section_span_t g_sections[ max_module_sections ]{ };
		std::size_t    g_section_count{ };

		// the Linux loader makes the start of a module's data read-only once
		// it has relocated it.
		std::uintptr_t first_writable( std::uintptr_t address, std::uintptr_t end ) {
			os::pages_t pages{ };
			while( address < end && os::query_pages( reinterpret_cast< const void* >( address ), pages ) &&
			       pages.m_size && !pages.m_writable )
				address = pages.m_base + pages.m_size;

			return address;
		}

		void find_module_sections( ) {
			g_section_count    = 0;
			const char* cursor = signatures( ).game_modules;
			char        name[ 64 ];
			while( *cursor ) {
				std::size_t length = 0;
				while( cursor[ length ] && cursor[ length ] != ' ' )
					++length;

				if( length && length < sizeof( name ) ) {
					std::memcpy( name, cursor, length );
					name[ length ] = '\0';
					const Module module{ name };

					const image::sections_t sections = module ? module.sections( ) : image::sections_t{ };
					for( std::size_t index = 0; index < sections.m_count && g_section_count < max_module_sections;
					     ++index ) {
						const image::section_t& section = sections.m_sections[ index ];
						if( !os::writable( section.m_protection ) || !section.m_size )
							continue;

						const std::uintptr_t base = section.m_base.as< std::uintptr_t >( );
						const std::uintptr_t end  = round_up( base + section.m_size, page );

						const std::uintptr_t start = first_writable( base, end );
						if( start < end )
							g_sections[ g_section_count++ ] = section_span_t{ start, end };
					}
				}

				cursor += length;
				while( *cursor == ' ' )
					++cursor;
			}
		}

		std::size_t module_bytes( ) noexcept {
			std::size_t bytes = 0;

			for( std::size_t index = 0; index < g_section_count; ++index )
				bytes += g_sections[ index ].m_end - g_sections[ index ].m_start;

			return bytes;
		}

		// call found( start, end, allocation ) for every run of committed,
		// writable pages of the engine's own reservations; false when found
		// says stop.
		template < typename found_t >
		bool for_each_reserved_run( found_t found ) {
			address_space::reservation_t reservations[ 512 ];
			const std::size_t            count = address_space::reservations( reservations, 512 );
			for( std::size_t index = 0; index < count; ++index ) {
				std::uintptr_t       address = reservations[ index ].m_base;
				const std::uintptr_t end     = address + reservations[ index ].m_size;
				os::pages_t          pages{ };
				while( address < end && os::query_pages( reinterpret_cast< const void* >( address ), pages ) &&
				       pages.m_size ) {
					std::uintptr_t run_end = pages.m_base + pages.m_size;
					if( run_end > end )
						run_end = end;

					if( pages.m_writable && !found( address, run_end, pages.m_allocation ) )
						return false;

					address = run_end;
				}
			}

			return true;
		}

		std::size_t reserved_bytes( ) {
			std::size_t bytes = 0;
			for_each_reserved_run( [ & ]( std::uintptr_t start, std::uintptr_t end, std::uintptr_t ) {
				bytes += end - start;
				return true;
			} );

			return bytes;
		}

		// ---- savestates -----------------------------------------------------------

		// the thread-local pointers one savestate notes: a game has about 26.
		constexpr std::size_t max_thread_pointers{ 1024 };

		// one page-file backed store per savestate: the arena image from offset
		// 0, then the segments back to back.
		struct slot_t {
			bool            m_used;
			void*           m_store;
			std::size_t     m_store_size;
			std::uintptr_t  m_image_end;  // the image covers [arena base, image end)
			segment_t*      m_segments;
			std::size_t     m_segment_count;
			std::size_t     m_module_count;  // the first segments are the modules'
			arena::range_t* m_free;          // the arena's free ranges at the save
			std::size_t     m_free_count;
			std::size_t     m_free_capacity;
			std::uintptr_t  m_top;
			char            m_map[ 64 ];

			// the threads' own pointers into the arena (docs/re/savestates.md,
			// "Thread-local pointers").
			os::thread_pointer_t m_thread_pointers[ max_thread_pointers ];
			std::size_t          m_thread_pointer_count;
		};

		slot_t g_slots[ slot_limit ]{ };

		// the savestate the arena's write watch and frozen blocks follow: the
		// last saved or restored. restoring it copies back only what was
		// written since; any other is copied back whole.
		std::size_t g_synced{ slot_limit };

		void close_store( slot_t& slot ) {
			if( slot.m_store )
				os::close_store( slot.m_store );

			slot.m_store      = nullptr;
			slot.m_store_size = 0;
		}

		void free_buffers( slot_t& slot ) {
			close_store( slot );

			if( slot.m_segments )
				os::free_pages( slot.m_segments, max_segments * sizeof( segment_t ) );

			if( slot.m_free )
				os::free_pages( slot.m_free, slot.m_free_capacity * sizeof( arena::range_t ) );

			slot.m_segments      = nullptr;
			slot.m_segment_count = slot.m_module_count = 0;
			slot.m_free                                = nullptr;
			slot.m_free_count = slot.m_free_capacity = 0;
		}

		// ---- copies between memory and a store, in parallel ------------------

		// every piece goes through a view of its own: most of the cost is the
		// page faults of fresh views, which the copy pool spreads over cores.
		constexpr std::size_t piece_size{ std::size_t{ 4 } << 20 };
		constexpr std::size_t max_pieces{ 16384 };

		struct piece_t {
			std::uint8_t* m_memory;
			std::size_t   m_offset;
			std::size_t   m_size;
		};

		piece_t             g_pieces[ max_pieces ]{ };
		std::size_t         g_piece_count{ };
		void*               g_job_store{ };
		bool                g_job_write{ };
		const std::uint8_t* g_job_view{ };  // a view mapped from g_job_view_offset, for reads
		std::size_t         g_job_view_offset{ };
		std::atomic_bool    g_job_failed{ };

		bool add_pieces( void* memory, std::size_t offset, std::size_t size ) {
			for( std::size_t done = 0; done < size; done += piece_size ) {
				if( g_piece_count == max_pieces )
					return false;

				const std::size_t part      = size - done < piece_size ? size - done : piece_size;
				g_pieces[ g_piece_count++ ] = piece_t{ static_cast< std::uint8_t* >( memory ) + done, offset + done,
				                                       part };
			}

			return true;
		}

		void copy_piece( void*, std::size_t index ) {
			const piece_t& piece = g_pieces[ index ];

			if( g_job_view ) {
				std::memcpy( piece.m_memory, g_job_view + ( piece.m_offset - g_job_view_offset ), piece.m_size );
				return;
			}

			const std::size_t base  = piece.m_offset & ~( os::store_alignment - 1 );
			const std::size_t delta = piece.m_offset - base;

			auto* const view =
			    static_cast< std::uint8_t* >( os::map_store( g_job_store, base, delta + piece.m_size, g_job_write ) );
			if( !view ) {
				g_job_failed.store( true );
				return;
			}

			if( g_job_write )
				std::memcpy( view + delta, piece.m_memory, piece.m_size );
			else
				std::memcpy( piece.m_memory, view + delta, piece.m_size );

			os::unmap_store( view );
		}

		bool run_pieces( void* store, bool write, const std::uint8_t* view = nullptr, std::size_t view_offset = 0 ) {
			g_job_store       = store;
			g_job_write       = write;
			g_job_view        = view;
			g_job_view_offset = view_offset;
			g_job_failed.store( false );
			copy_pool::run( &copy_piece, nullptr, g_piece_count );
			g_piece_count = 0;

			return !g_job_failed.load( );
		}

		// ---- reads through one sliding view (the arena's written pages) --------

		constexpr std::size_t window{ std::size_t{ 32 } << 20 };  // a multiple of store_alignment
		void*                 g_window_store{ };
		std::uint8_t*         g_window{ };
		std::size_t           g_window_index{ static_cast< std::size_t >( -1 ) };

		void unmap_window( ) {
			if( g_window )
				os::unmap_store( g_window );

			g_window       = nullptr;
			g_window_store = nullptr;
			g_window_index = static_cast< std::size_t >( -1 );
		}

		bool read_store( const slot_t& slot, std::size_t offset, std::uint8_t* out, std::size_t size ) {
			while( size ) {
				const std::size_t inside = offset % window;
				const std::size_t index  = offset / window;

				std::size_t part = window - inside;
				if( part > size )
					part = size;

				if( g_window_store != slot.m_store || g_window_index != index ) {
					unmap_window( );
					const std::size_t at     = index * window;
					const std::size_t length = slot.m_store_size - at < window ? slot.m_store_size - at : window;

					g_window = static_cast< std::uint8_t* >( os::map_store( slot.m_store, at, length, false ) );
					if( !g_window )
						return false;

					g_window_store = slot.m_store;
					g_window_index = index;
				}

				std::memcpy( out, g_window + inside, part );
				offset += part;
				out += part;
				size -= part;
			}

			return true;
		}

		// ---- the current savestate's segments, kept mapped ------------------------

		// restoring the current savestate copies its segments back whole (tens
		// of MB); one view over them stays mapped, so that costs no page faults.
		std::uint8_t* g_segment_view{ };
		std::size_t   g_segment_view_slot{ slot_limit };
		std::size_t   g_segment_view_offset{ };

		void unmap_segments( ) {
			if( g_segment_view )
				os::unmap_store( g_segment_view );

			g_segment_view      = nullptr;
			g_segment_view_slot = slot_limit;
		}

		void map_segments( std::size_t index ) {
			if( g_segment_view_slot == index )
				return;

			unmap_segments( );
			const slot_t& slot = g_slots[ index ];
			if( !slot.m_segment_count )
				return;

			const std::size_t offset = slot.m_segments[ 0 ].m_offset & ~( os::store_alignment - 1 );
			const segment_t&  last   = slot.m_segments[ slot.m_segment_count - 1 ];
			g_segment_view           = static_cast< std::uint8_t* >(
                os::map_store( slot.m_store, offset, last.m_offset + last.m_size - offset, false ) );

			// without it, a restore maps a view per piece.
			if( g_segment_view ) {
				g_segment_view_slot   = index;
				g_segment_view_offset = offset;
			}
		}

		// ---- the written-page list --------------------------------------------

		std::uintptr_t* g_written{ };
		std::size_t     g_written_capacity{ };

		bool written_room( std::size_t pages ) {
			if( g_written_capacity >= pages )
				return true;

			if( g_written )
				os::free_pages( g_written, g_written_capacity * sizeof( std::uintptr_t ) );

			g_written = static_cast< std::uintptr_t* >(
			    os::allocate_pages( pages * sizeof( std::uintptr_t ), os::protection_t::read_write ) );
			g_written_capacity = g_written ? pages : 0;

			return g_written != nullptr;
		}

		// ---- save steps ---------------------------------------------------------

		// lay the segments out after the arena image, at offset. runs while
		// the other threads are stopped; fails rather than copy a part.
		bool lay_out( slot_t& slot, std::size_t offset ) {
			slot.m_segment_count = 0;

			for( std::size_t index = 0; index < g_section_count; ++index ) {
				const std::size_t size                    = g_sections[ index ].m_end - g_sections[ index ].m_start;
				slot.m_segments[ slot.m_segment_count++ ] = segment_t{ g_sections[ index ].m_start, 0, offset, size };
				offset += size;
			}

			slot.m_module_count = slot.m_segment_count;
			return for_each_reserved_run( [ & ]( std::uintptr_t start, std::uintptr_t end, std::uintptr_t allocation ) {
				if( slot.m_segment_count == max_segments || offset + ( end - start ) > slot.m_store_size )
					return false;

				slot.m_segments[ slot.m_segment_count++ ] = segment_t{ start, allocation, offset, end - start };
				offset += end - start;

				return true;
			} );
		}

		// size the store and allocate everything the copy needs, so that once
		// the other threads are stopped a save only copies. the reason of a
		// failure, else null.
		const char* prepare( slot_t& slot, std::size_t& arena_room, char* reason, std::size_t size ) {
			std::uintptr_t low = 0, high = 0;
			arena::heap_span( low, high );

			// and room for what the arena grows by until it is frozen.
			arena_room = round_up( ( high - arena::base( ) ) + ( std::size_t{ 64 } << 20 ), os::store_alignment );
			const std::size_t total = round_up(
			    arena_room + module_bytes( ) + reserved_bytes( ) + ( std::size_t{ 8 } << 20 ), os::store_alignment );

			// a savestate is page-file backed: leave the system some of its own.
			const std::size_t have = slot.m_store ? slot.m_store_size : 0;
			if( total > have && os::available_commit( ) <
			                        static_cast< std::uint64_t >( total - have ) + ( std::uint64_t{ 1024 } << 20 ) ) {
				std::snprintf( reason, size, "not enough memory for another savestate (%u MB needed)",
				               static_cast< unsigned >( total >> 20 ) );

				return reason;
			}

			if( !slot.m_store || slot.m_store_size < total ) {
				close_store( slot );
				slot.m_store = os::create_store( total );
				if( !slot.m_store )
					return "its memory couldn't be made";

				slot.m_store_size = total;
			}

			if( !slot.m_segments ) {
				slot.m_segments = static_cast< segment_t* >(
				    os::allocate_pages( max_segments * sizeof( segment_t ), os::protection_t::read_write ) );
				if( !slot.m_segments )
					return "out of memory";
			}

			if( !written_room( arena_room / page + 16 ) )
				return "out of memory";

			return nullptr;
		}

		// under the arena's lock: the free ranges at the save, for a whole
		// restore later.
		bool keep_free_ranges( slot_t& slot ) {
			std::size_t           count = 0;
			std::uintptr_t        top   = 0;
			const arena::range_t* free  = arena::snapshot_free_ranges( count, top );

			if( slot.m_free_capacity < count ) {
				// the other threads are stopped: pages, never the heap.
				if( slot.m_free )
					os::free_pages( slot.m_free, slot.m_free_capacity * sizeof( arena::range_t ) );

				slot.m_free_capacity = count + count / 2 + 1024;
				slot.m_free          = static_cast< arena::range_t* >( os::allocate_pages(
                    slot.m_free_capacity * sizeof( arena::range_t ), os::protection_t::read_write ) );
				if( !slot.m_free )
					slot.m_free_capacity = 0;
			}

			if( !slot.m_free && count )
				return false;

			if( count )
				std::memcpy( slot.m_free, free, count * sizeof( arena::range_t ) );

			slot.m_free_count = count;
			slot.m_top        = top;

			return true;
		}

		bool write_image( const slot_t& slot, std::uintptr_t end ) {
			bool listed = add_pieces( reinterpret_cast< void* >( arena::base( ) ), 0, end - arena::base( ) );
			for( std::size_t index = 0; listed && index < slot.m_segment_count; ++index )
				listed = add_pieces( reinterpret_cast< void* >( slot.m_segments[ index ].m_address ),
				                     slot.m_segments[ index ].m_offset, slot.m_segments[ index ].m_size );

			return run_pieces( slot.m_store, true ) && listed;
		}

		// ---- restore steps ------------------------------------------------------

		// the current savestate: the arena pages written since it was taken.
		bool revert_written( const slot_t& slot ) {
			bool              overflow = false;
			const std::size_t count    = arena::written_pages( arena::base( ), slot.m_image_end, g_written,
			                                                   g_written_capacity, overflow );

			if( overflow )
				return read_store( slot, 0, reinterpret_cast< std::uint8_t* >( arena::base( ) ),
				                   slot.m_image_end - arena::base( ) );

			for( std::size_t index = 0; index < count; ++index ) {
				std::uintptr_t start = g_written[ index ];
				std::uintptr_t end   = start + page;

				if( start < arena::base( ) )
					start = arena::base( );

				if( end > slot.m_image_end )
					end = slot.m_image_end;

				if( start < end && !read_store( slot, start - arena::base( ),
				                                reinterpret_cast< std::uint8_t* >( start ), end - start ) )
					return false;
			}

			return true;
		}

		bool restore_whole_arena( const slot_t& slot ) {
			const bool listed = add_pieces( reinterpret_cast< void* >( arena::base( ) ), 0,
			                                slot.m_image_end - arena::base( ) );

			return run_pieces( slot.m_store, false ) && listed;
		}

		// a module section is several runs of pages: its copy-on-write ones
		// turn read-write once written.
		bool module_writable( const segment_t& segment ) {
			for( std::uintptr_t address = segment.m_address, end = segment.m_address + segment.m_size;
			     address < end; ) {
				os::pages_t pages{ };
				if( !os::query_pages( reinterpret_cast< const void* >( address ), pages ) || !pages.m_image ||
				    !pages.m_writable || !pages.m_size )
					return false;

				address = pages.m_base + pages.m_size;
			}

			return true;
		}

		// the same reservation must still be there; pages its owner decommitted
		// since the save are committed again (the restored owner believes
		// they are). false when it was released or made read-only.
		bool reserved_writable( const segment_t& segment ) {
			for( std::uintptr_t address = segment.m_address, end = segment.m_address + segment.m_size;
			     address < end; ) {
				os::pages_t pages{ };
				if( !os::query_pages( reinterpret_cast< const void* >( address ), pages ) ||
				    pages.m_allocation != segment.m_allocation || pages.m_state == os::page_state_t::free ||
				    !pages.m_size )
					return false;

				std::uintptr_t run_end = pages.m_base + pages.m_size;
				if( run_end > end )
					run_end = end;

				if( pages.m_state == os::page_state_t::reserved ) {
					if( !os::commit_pages( reinterpret_cast< void* >( address ), run_end - address ) )
						return false;
				}
				else if( !pages.m_writable ) {
					return false;
				}

				address = run_end;
			}

			return true;
		}

		// the segments back; those whose memory is gone are skipped.
		bool restore_segments( std::size_t index ) {
			const slot_t& slot   = g_slots[ index ];
			bool          listed = true;

			for( std::size_t segment = 0; segment < slot.m_segment_count; ++segment ) {
				const segment_t& part = slot.m_segments[ segment ];
				if( segment < slot.m_module_count ? module_writable( part ) : reserved_writable( part ) )
					listed = add_pieces( reinterpret_cast< void* >( part.m_address ), part.m_offset, part.m_size ) &&
					         listed;
			}

			const bool mapped = g_segment_view_slot == index;
			return run_pieces( slot.m_store, false, mapped ? g_segment_view : nullptr, g_segment_view_offset ) &&
			       listed;
		}

		// what a savestate holds: the guards' pins, the arena's bookkeeping when
		// it followed it, and (unless keep_buffers, for a save that replaces
		// it) its memory.
		void release( std::size_t index, bool keep_buffers ) {
			slot_t& slot = g_slots[ index ];
			if( !slot.m_used )
				return;

			if( g_segment_view_slot == index )
				unmap_segments( );

			if( g_synced == index ) {
				arena::lock( );
				arena::drop_snapshot( );
				arena::unlock( );
				g_synced = slot_limit;
			}

			guards::on_drop( index );
			waits::on_drop( index );
			slot.m_used = false;

			if( !keep_buffers )
				free_buffers( slot );
		}

		void start_copy_workers( ) {
			unsigned cores = std::thread::hardware_concurrency( );
			if( !cores )
				cores = 1;

			copy_pool::start( cores - 1 < 3 ? cores - 1 : 3 );
		}

		void fail( outcome_t& outcome, const char* text ) {
			std::snprintf( outcome.m_error, sizeof( outcome.m_error ), "%s", text );
		}

	}

	bool attach( const engine_t& engine, char* error, std::size_t size ) {
		if( g_attached )
			return true;

		const auto unavailable = [ & ]( const char* text ) {
			std::snprintf( g_unavailable, sizeof( g_unavailable ), "%s", text );
			std::snprintf( error, size, "%s", text );

			return false;
		};

		if( !allocator_hook::installed( ) )
			return unavailable( "the game's memory manager wasn't hooked as the game started" );

		if( !address_space::installed( ) )
			return unavailable( "the engine's own memory isn't tracked" );

		guards::modules_ready( );
		const game::engine_signatures_t& game = signatures( );

		// KeyValues once more, in case no module loaded after vstdlib's start.
		const std::uintptr_t vstdlib = game.vstdlib_module ? os::find_module( game.vstdlib_module ) : 0;
		if( !allocator_hook::key_values_installed( ) && !allocator_hook::install_key_values( vstdlib ) )
			return unavailable( "the engine's KeyValues pool couldn't be taken over" );

		// vstdlib's job pool; its counts check the vtable layout.
		auto* const pool =
		    vstdlib && game.thread_pool_export
		        ? static_cast< sdk::IThreadPool** >( os::module_export( vstdlib, game.thread_pool_export ) )
		        : nullptr;

		g_thread_pool = pool ? *pool : nullptr;
		if( g_thread_pool ) {
			const int threads = g_thread_pool->NumThreads( );
			const int idle    = g_thread_pool->NumIdleThreads( );
			if( threads < 0 || threads > 128 || idle < 0 || idle > threads )
				g_thread_pool = nullptr;
		}

		if( !g_thread_pool )
			return unavailable( "the engine's job pool wasn't found" );

		if( !engine.m_file_system )
			return unavailable( "the file system wasn't found" );

		// CEngine's frame clock keeps its value across a restore, or the next
		// frame would see a huge or negative frame time.
		const Module engine_module{ game.engine_module };
		void** const engine_vtable = rtti::find_vtable( engine_module, game.engine_type );
		auto* const  engine_object = static_cast< std::uint8_t* >(
            engine_vtable ? rtti::find_global_object( engine_module, engine_vtable ) : nullptr );
		g_kept.clear( );

		if( !engine_object || !g_kept.add( kept_span_t{ engine_object + game.engine_frame_timing,
		                                                game.engine_frame_timing_size, 0, 1 } ) )
			return unavailable( "the engine's frame clock wasn't found" );

		// the player's held input (#1402): all of it or none.
		g_held_input = engine.m_held_input_count != 0;
		for( std::size_t index = 0; g_held_input && index < engine.m_held_input_count; ++index )
			g_held_input = g_kept.add( engine.m_held_input[ index ] );

		if( !g_held_input )
			g_kept.truncate( 1 );

		g_file_system  = engine.m_file_system;
		g_client       = engine.m_client;
		g_input_system = engine.m_input_system;
		g_sound        = engine.m_engine_sound;
		find_module_sections( );
		start_copy_workers( );
		g_attached         = true;
		g_unavailable[ 0 ] = '\0';

		return true;
	}

	bool available( ) noexcept {
		return g_attached;
	}

	bool keeps_held_input( ) noexcept {
		return g_attached && g_held_input;
	}

	const char* unavailable_reason( ) noexcept {
		return g_unavailable;
	}

	bool saved( std::size_t slot, const char* map ) noexcept {
		return slot < slot_limit && g_slots[ slot ].m_used && map && std::strcmp( g_slots[ slot ].m_map, map ) == 0;
	}

	bool save( std::size_t index, const char* map, outcome_t& outcome ) {
		outcome                           = outcome_t{ };
		const clock_t::time_point started = clock_t::now( );

		if( !g_attached || index >= slot_limit || !map ) {
			fail( outcome, !g_attached ? g_unavailable : "that savestate doesn't exist" );
			return false;
		}

		// a save replaces the slot's savestate, keeping its store; if it fails
		// the slot is empty.
		slot_t& slot = g_slots[ index ];
		release( index, true );

		// 1) prepare, with the other threads running.
		quiesce( );
		find_module_sections( );
		std::size_t arena_room = 0;
		char        reason[ 128 ];

		if( const char* problem = prepare( slot, arena_room, reason, sizeof( reason ) ) ) {
			resume( );
			free_buffers( slot );
			fail( outcome, problem );

			return false;
		}

		// 2) freeze the arena and copy, every other thread stopped: nothing
		// here allocates, logs or takes a lock they may hold.
		arena::lock( );
		const std::size_t stopped = os::suspend_other_threads( copy_pool::thread_ids( ), copy_pool::workers( ) );
		const char*       problem = nullptr;

		const std::uintptr_t end = arena::begin_snapshot( );
		if( !end || end - arena::base( ) > arena_room )
			problem = "the game's memory doesn't fit its store";
		else if( !lay_out( slot, arena_room ) )
			problem = "the engine's own memory doesn't fit its store";
		else if( !keep_free_ranges( slot ) )
			problem = "out of memory";
		else if( !write_image( slot, end ) )
			problem = "its memory couldn't be written";

		slot.m_thread_pointer_count = os::thread_pointers( arena::base( ), arena::end( ), slot.m_thread_pointers,
		                                                   max_thread_pointers );
		arena::end_snapshot( );

		if( problem )
			arena::drop_snapshot( );

		arena::unlock( );

		if( stopped )
			os::resume_other_threads( );

		resume( );

		if( problem ) {
			g_synced = slot_limit;
			free_buffers( slot );
			fail( outcome, problem );

			return false;
		}

		// 3) pin what it refers to outside its memory.
		guards::on_save( index );
		waits::on_save( index );
		slot.m_used      = true;
		slot.m_image_end = end;
		std::snprintf( slot.m_map, sizeof( slot.m_map ), "%s", map );
		g_synced = index;
		map_segments( index );
		outcome.m_bytes = slot.m_store_size;
		outcome.m_ms    = elapsed_ms( started );

		return true;
	}

	bool restore( std::size_t index, const char* map, const kept_span_t* kept, outcome_t& outcome ) {
		outcome                           = outcome_t{ };
		const clock_t::time_point started = clock_t::now( );

		if( !g_attached || !saved( index, map ) ) {
			fail( outcome, !g_attached ? g_unavailable
			                           : ( g_drop_reason ? g_drop_reason : "that savestate isn't saved on this map" ) );

			return false;
		}

		slot_t& slot = g_slots[ index ];

		if( !guards::graphics_intact( index ) ) {
			// a device reset released the Direct3D objects it refers to.
			release( index, false );
			fail( outcome, "the graphics device was reset since it was taken (a video mode change): save it again" );

			return false;
		}

		const bool whole = index != g_synced || !os::writes_watched( );

		if( !written_room( ( slot.m_image_end - arena::base( ) ) / page + 16 ) ) {
			fail( outcome, "out of memory" );
			return false;
		}

		const std::size_t always_kept = g_kept.count( );

		if( kept && !g_kept.add( *kept ) ) {
			fail( outcome, "too much of the game would have to stay as it is" );
			return false;
		}

		// 1) let go of the discarded timeline's outside objects while its
		// owners are intact: its sounds through the engine, then the guards.
		if( g_sound )
			g_sound->StopAllSounds( true );

		guards::before_restore( index );
		quiesce( );
		g_kept.take( );

		// 2) copy back, every other thread stopped.
		arena::lock( );
		const std::size_t stopped = os::suspend_other_threads( copy_pool::thread_ids( ), copy_pool::workers( ) );
		const char*       problem = nullptr;
		char              rebuild[ 96 ]{ };
		waits::keep( index );

		if( !whole ) {
			if( !arena::collect_zombies( ) )
				problem = "the game's heap couldn't be walked; nothing was loaded";
			else if( !revert_written( slot ) )
				problem = "its memory couldn't be read; the game is now inconsistent";
		}
		else if( !arena::begin_full_restore( slot.m_free, slot.m_free_count, slot.m_top ) ) {
			problem = "out of memory; nothing was loaded";
		}
		else if( !restore_whole_arena( slot ) ) {
			problem = "its memory couldn't be read; the game is now inconsistent";
		}

		if( !problem && !restore_segments( index ) )
			problem = "its memory couldn't be read; the game is now inconsistent";

		if( !problem && !arena::finish_restore( rebuild, sizeof( rebuild ) ) )
			problem = "the game's heap couldn't be rebuilt; the game is now inconsistent";

		waits::put_back( index );

		if( !problem )
			os::restore_thread_pointers( arena::base( ), arena::end( ), slot.m_thread_pointers,
			                             slot.m_thread_pointer_count );

		arena::unlock( );
		unmap_window( );
		g_kept.put_back( );
		g_kept.truncate( always_kept );

		if( stopped )
			os::resume_other_threads( );

		resume( );

		if( problem ) {
			fail( outcome, problem );
			return false;
		}

		// 3) the restored timeline's outside objects; it is the current one now.
		guards::after_restore( index );
		g_synced = index;
		map_segments( index );

		// the held input is as it was before the load (#1402). without it the
		// input system's keys are as they were at the save: a key held then
		// (the one that saved) would swallow its next press, a game button
		// would stay down. all go up then, with their release events (the
		// bridge lets go of the client's buttons, #801). either way the
		// client's mouse starts afresh.
		if( g_input_system && !g_held_input )
			g_input_system->ResetInputState( );

		if( g_client )
			g_client->IN_ClearStates( );

		outcome.m_bytes = slot.m_store_size;
		outcome.m_ms    = elapsed_ms( started );

		return true;
	}

	void drop( std::size_t slot ) {
		if( slot < slot_limit )
			release( slot, false );
	}

	void drop_all( ) {
		for( std::size_t slot = 0; slot < slot_limit; ++slot )
			release( slot, false );
	}

	void level_shutdown( ) {
		g_drop_reason = guards::level_change_blocker( );
		if( g_drop_reason )
			drop_all( );
	}

	void map_loaded( const char* map ) {
		for( std::size_t slot = 0; slot < slot_limit; ++slot )
			if( g_slots[ slot ].m_used && ( !map || std::strcmp( g_slots[ slot ].m_map, map ) != 0 ) )
				release( slot, false );

		if( g_attached )
			find_module_sections( );
	}

}
