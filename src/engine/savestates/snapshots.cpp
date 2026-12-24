// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
#include "savestates.h"

#include "address_space.h"
#include "allocator_hook.h"
#include "arena.h"
#include "copy_pool.h"
#include "engine_signatures.h"
#include "guards.h"
#include "interfaces/client.h"
#include "interfaces/filesystem.h"
#include "inputsystem/input_system.h"
#include "interfaces/sound.h"
#include "interfaces/thread_pool.h"
#include "kept_memory.h"
#include "module.h"
#include "os.h"
#include "page_array.h"
#include "paint_pool.h"
#include "rtti.h"
#include "segments.h"
#include "snapshot_memory.h"
#include "store_copy.h"
#include "waits.h"

#include <algorithm>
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
		constexpr std::size_t megabyte{ std::size_t{ 1 } << 20 };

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

		// finish and pause the job pools and the async reads, so no job runs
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

			if( sdk::IThreadPool* const paint = paint_pool::held( ) )
				paint->SuspendExecution( );
		}

		void resume( ) {
			if( sdk::IThreadPool* const paint = paint_pool::held( ) )
				paint->ResumeExecution( );

			if( g_thread_pool && g_pool_suspended )
				g_thread_pool->ResumeExecution( );

			if( g_file_system && g_files_suspended )
				g_file_system->AsyncResume( );

			g_pool_suspended = g_files_suspended = false;
		}

		// vstdlib's job pool; null when it isn't there.
		sdk::IThreadPool* find_thread_pool( std::uintptr_t vstdlib ) {
			const char* const name = signatures( ).thread_pool_export;
			if( !vstdlib || !name )
				return nullptr;

			auto* const exported = static_cast< sdk::IThreadPool** >( os::module_export( vstdlib, name ) );
			if( !exported || !*exported )
				return nullptr;

			// its counts only make sense when the vtable is laid out as expected.
			sdk::IThreadPool* const pool    = *exported;
			const int               threads = pool->NumThreads( );
			const int               idle    = pool->NumIdleThreads( );
			if( threads < 0 || threads > 128 )
				return nullptr;

			return idle >= 0 && idle <= threads ? pool : nullptr;
		}

		// CEngine's frame clock keeps its value across a restore, or the next
		// frame would see a huge or negative frame time.
		bool keep_frame_clock( ) {
			const game::engine_signatures_t& game = signatures( );
			const Module                     engine_module{ game.engine_module };
			void** const                     vtable = rtti::find_vtable( engine_module, game.engine_type );
			if( !vtable )
				return false;

			auto* const object = static_cast< std::uint8_t* >( rtti::find_global_object( engine_module, vtable ) );
			if( !object )
				return false;

			kept_span_t clock{ };
			clock.m_start = object + game.engine_frame_timing;
			clock.m_size  = game.engine_frame_timing_size;
			clock.m_count = 1;

			g_kept.clear( );
			return g_kept.add( clock );
		}

		// the player's held input, after the frame clock: all of it or none.
		void keep_held_input( const kept_span_t* spans, std::size_t count ) {
			const std::size_t before = g_kept.count( );

			g_held_input = count != 0;
			for( std::size_t index = 0; g_held_input && index < count; ++index )
				g_held_input = g_kept.add( spans[ index ] );

			if( !g_held_input )
				g_kept.truncate( before );
		}

		// ---- savestates -----------------------------------------------------------

		// the thread-local pointers one savestate notes: a game has about 26.
		constexpr std::size_t max_thread_pointers{ 1024 };

		// one page-file backed store per savestate: the arena image from offset
		// 0, then the segments back to back.
		struct slot_t {
			bool               m_used;
			void*              m_store;
			std::size_t        m_store_size;
			std::uintptr_t     m_image_end;  // the image covers [arena base, image end)
			segments::layout_t m_layout;
			arena::range_t*    m_free;  // the arena's free ranges at the save
			std::size_t        m_free_count;
			std::size_t        m_free_capacity;
			std::uintptr_t     m_top;
			char               m_map[ 64 ];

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

			free_array( slot.m_layout.m_segments, segments::max_segments );
			slot.m_layout = segments::layout_t{ };

			free_array( slot.m_free, slot.m_free_capacity );
			slot.m_free_count = slot.m_free_capacity = 0;
		}

		// restoring the current savestate copies its segments back whole (tens
		// of MB); one view over them stays mapped, so that costs no page faults.
		store_copy::view_t g_segment_view{ };
		std::size_t        g_segment_view_slot{ slot_limit };

		void unmap_segments( ) {
			store_copy::unmap( g_segment_view );
			g_segment_view_slot = slot_limit;
		}

		void map_segments( std::size_t index ) {
			if( g_segment_view_slot == index )
				return;

			unmap_segments( );
			const slot_t&             slot   = g_slots[ index ];
			const segments::layout_t& layout = slot.m_layout;
			if( !layout.m_count )
				return;

			// without a view, a restore maps one per piece.
			const segments::segment_t& last = layout.m_segments[ layout.m_count - 1 ];
			g_segment_view                  = store_copy::map( slot.m_store, layout.m_segments[ 0 ].m_offset,
			                                                   last.m_offset + last.m_size );
			if( g_segment_view.m_data )
				g_segment_view_slot = index;
		}

		// the arena's pages written since the current savestate.
		std::uintptr_t* g_written{ };
		std::size_t     g_written_capacity{ };

		bool written_room( std::size_t pages ) {
			if( g_written_capacity >= pages )
				return true;

			free_array( g_written, g_written_capacity );
			g_written          = allocate_array< std::uintptr_t >( pages );
			g_written_capacity = g_written ? pages : 0;

			return g_written != nullptr;
		}

		// ---- save steps ---------------------------------------------------------

		// test_without_memory.
		bool g_no_memory{ };

		// a savestate is page-file backed: leave the system some memory of its own.
		bool enough_memory( const slot_t& slot, std::size_t total ) {
			if( g_no_memory )
				return false;

			if( total <= slot.m_store_size )
				return true;

			const std::uint64_t more = total - slot.m_store_size;
			return os::available_commit( ) > more + std::uint64_t{ 1024 } * megabyte;
		}

		// size the store and allocate everything the copy needs, so that once
		// the other threads are stopped a save only copies. the reason of a
		// failure, else null.
		const char* prepare( slot_t& slot, std::size_t& arena_room, char* reason, std::size_t size ) {
			std::uintptr_t low  = 0;
			std::uintptr_t high = 0;
			arena::heap_span( low, high );

			// with room for what both parts grow by until the threads are stopped.
			arena_room              = round_up( high - arena::base( ) + 64 * megabyte, os::store_alignment );
			const std::size_t total = round_up( arena_room + segments::bytes( ) + 8 * megabyte, os::store_alignment );
			if( !enough_memory( slot, total ) ) {
				std::snprintf( reason, size, "not enough memory for another savestate (%u MB needed)",
				               static_cast< unsigned >( total / megabyte ) );
				return reason;
			}

			// the slot's old store will do if it is big enough.
			if( slot.m_store_size < total ) {
				close_store( slot );
				slot.m_store = os::create_store( total );
				if( !slot.m_store )
					return "its memory couldn't be made";

				slot.m_store_size = total;
			}

			// the lists the save fills in.
			segments::segment_t*& list = slot.m_layout.m_segments;
			if( !list )
				list = allocate_array< segments::segment_t >( segments::max_segments );

			if( !list || !written_room( arena_room / page + 16 ) )
				return "out of memory";

			return nullptr;
		}

		// under the arena's lock: the free ranges at the save, for a whole
		// restore later.
		bool keep_free_ranges( slot_t& slot ) {
			std::size_t           count = 0;
			std::uintptr_t        top   = 0;
			const arena::range_t* free  = arena::snapshot_free_ranges( count, top );

			// the other threads are stopped: pages, never the heap.
			if( slot.m_free_capacity < count ) {
				free_array( slot.m_free, slot.m_free_capacity );
				slot.m_free_capacity = count + count / 2 + 1024;
				slot.m_free          = allocate_array< arena::range_t >( slot.m_free_capacity );
				if( !slot.m_free ) {
					slot.m_free_capacity = 0;
					return false;
				}
			}

			if( count )
				std::memcpy( slot.m_free, free, count * sizeof( arena::range_t ) );

			slot.m_free_count = count;
			slot.m_top        = top;

			return true;
		}

		bool write_image( const slot_t& slot, std::uintptr_t end ) {
			bool listed = store_copy::add( arena::base( ), 0, end - arena::base( ) );
			for( std::size_t index = 0; listed && index < slot.m_layout.m_count; ++index ) {
				const segments::segment_t& segment = slot.m_layout.m_segments[ index ];
				listed = store_copy::add( segment.m_address, segment.m_offset, segment.m_size );
			}

			return store_copy::write_listed( slot.m_store ) && listed;
		}

		// freeze the arena and copy everything, with every other thread
		// stopped: nothing here allocates from the heap, logs or takes a lock
		// they may hold. the reason of a failure, else null.
		const char* copy_out( std::size_t index, std::size_t arena_room ) {
			slot_t& slot = g_slots[ index ];

			guards::files::lock( );
			arena::lock( );
			const std::size_t stopped = os::suspend_other_threads( copy_pool::thread_ids( ), copy_pool::workers( ) );

			// the arena's image, then the rest behind it.
			const char* problem = nullptr;
			slot.m_image_end    = arena::begin_snapshot( );
			if( !slot.m_image_end || slot.m_image_end - arena::base( ) > arena_room )
				problem = "the game's memory doesn't fit its store";
			else if( !segments::lay_out( slot.m_layout, arena_room, slot.m_store_size ) )
				problem = "the engine's own memory doesn't fit its store";
			else if( !keep_free_ranges( slot ) )
				problem = "out of memory";
			else if( !write_image( slot, slot.m_image_end ) )
				problem = "its memory couldn't be written";

			slot.m_thread_pointer_count = os::thread_pointers( arena::base( ), arena::end( ), slot.m_thread_pointers,
			                                                   max_thread_pointers );

			// from here on the arena follows this savestate, or none.
			arena::end_snapshot( );
			if( problem )
				arena::drop_snapshot( );
			else
				guards::files::pin( index );

			arena::unlock( );
			guards::files::unlock( );
			if( stopped )
				os::resume_other_threads( );

			return problem;
		}

		// ---- restore steps ------------------------------------------------------

		// the current savestate: the arena pages written since it was taken.
		bool revert_written( const slot_t& slot ) {
			const std::uintptr_t base     = arena::base( );
			bool                 overflow = false;
			const std::size_t    count    = arena::written_pages( base, slot.m_image_end, g_written, g_written_capacity,
			                                                      overflow );

			// more than the list holds: all of it.
			if( overflow )
				return store_copy::read( slot.m_store, slot.m_store_size, 0, base, slot.m_image_end - base );

			for( std::size_t index = 0; index < count; ++index ) {
				const std::uintptr_t start = std::max( g_written[ index ], base );
				const std::uintptr_t end   = std::min( g_written[ index ] + page, slot.m_image_end );
				if( start >= end )
					continue;

				if( !store_copy::read( slot.m_store, slot.m_store_size, start - base, start, end - start ) )
					return false;
			}

			return true;
		}

		bool restore_whole_arena( const slot_t& slot ) {
			const bool listed = store_copy::add( arena::base( ), 0, slot.m_image_end - arena::base( ) );
			return store_copy::read_listed( slot.m_store ) && listed;
		}

		// the segments back. a reservation whose memory is gone is skipped; the
		// modules' sections were checked before the arena changed.
		bool restore_segments( std::size_t index ) {
			const slot_t& slot   = g_slots[ index ];
			bool          listed = true;
			for( std::size_t part = 0; part < slot.m_layout.m_count; ++part ) {
				const segments::segment_t& segment = slot.m_layout.m_segments[ part ];
				if( part >= slot.m_layout.m_module_count && !segments::make_restorable( segment ) )
					continue;

				if( !store_copy::add( segment.m_address, segment.m_offset, segment.m_size ) )
					listed = false;
			}

			const bool mapped = g_segment_view_slot == index;
			const bool copied = mapped ? store_copy::read_listed( g_segment_view )
			                           : store_copy::read_listed( slot.m_store );

			return copied && listed;
		}

		// put the arena's bytes back, unless the modules' data can't follow. the
		// reason of a failure, else null.
		const char* restore_arena( const slot_t& slot, bool whole ) {
			constexpr const char* unreadable{ "its memory couldn't be read; the game is now inconsistent" };

			if( !segments::modules_writable( slot.m_layout ) )
				return "the game's own data can't be written; nothing was loaded";

			if( !whole ) {
				if( !arena::collect_zombies( ) )
					return "the game's heap couldn't be walked; nothing was loaded";

				return revert_written( slot ) ? nullptr : unreadable;
			}

			if( !arena::begin_full_restore( slot.m_free, slot.m_free_count, slot.m_top ) )
				return "out of memory; nothing was loaded";

			return restore_whole_arena( slot ) ? nullptr : unreadable;
		}

		// copy a savestate back, with every other thread stopped. the reason of
		// a failure, else null.
		const char* copy_back( std::size_t index, bool whole ) {
			slot_t& slot = g_slots[ index ];

			guards::files::lock( );
			arena::lock( );
			const std::size_t stopped = os::suspend_other_threads( copy_pool::thread_ids( ), copy_pool::workers( ) );
			waits::keep( index );

			const char* problem = restore_arena( slot, whole );
			if( !problem && !restore_segments( index ) )
				problem = "its memory couldn't be read; the game is now inconsistent";

			if( !problem ) {
				arena::finish_restore( );
				guards::files::switch_to( index );
			}

			// what stays as it was, and the threads' own pointers.
			waits::put_back( index );
			if( !problem )
				os::restore_thread_pointers( arena::base( ), arena::end( ), slot.m_thread_pointers,
				                             slot.m_thread_pointer_count );

			arena::unlock( );
			guards::files::unlock( );
			store_copy::close_window( );
			g_kept.put_back( );

			if( stopped )
				os::resume_other_threads( );

			return problem;
		}

		// the held input is as it was before the load. where it isn't kept, the keys are as they were at the save, and
		// one held then would swallow its next press: all of them go up. the client's mouse starts afresh.
		void settle_input( ) {
			if( g_input_system && !g_held_input )
				g_input_system->ResetInputState( );

			if( g_client )
				g_client->IN_ClearStates( );
		}

		// let go of what a savestate holds: the guards' pins, the arena's
		// bookkeeping when it followed it, and (unless keep_buffers, for a save
		// that replaces it) its memory.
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

		void drop_all( ) {
			for( std::size_t slot = 0; slot < slot_limit; ++slot )
				release( slot, false );
		}

		// up to three, leaving a core to the game thread.
		void start_copy_workers( ) {
			const unsigned cores = std::max( std::thread::hardware_concurrency( ), 1u );
			copy_pool::start( std::min( cores - 1, 3u ) );
		}

		bool fail( outcome_t& outcome, const char* text ) {
			std::snprintf( outcome.m_error, sizeof( outcome.m_error ), "%s", text );
			return false;
		}

		// what is missing for instant savestates in this session, else null. finds
		// the engine's parts on the way.
		const char* find_engine( const engine_t& engine ) {
			if( !allocator_hook::installed( ) )
				return "the game's memory manager wasn't hooked as the game started";

			if( !address_space::installed( ) )
				return "the engine's own memory isn't tracked";

			guards::modules_ready( );

			// KeyValues once more, in case no module loaded after vstdlib's start.
			const char* const    name    = signatures( ).vstdlib_module;
			const std::uintptr_t vstdlib = name ? os::find_module( name ) : 0;
			if( !allocator_hook::key_values_installed( ) && !allocator_hook::install_key_values( vstdlib ) )
				return "the engine's KeyValues pool couldn't be taken over";

			g_thread_pool = find_thread_pool( vstdlib );
			if( !g_thread_pool )
				return "the engine's job pool wasn't found";

			if( !paint_pool::find( ) )
				return "the paint blobs' job pool wasn't found";

			if( !engine.m_file_system )
				return "the file system wasn't found";

			return keep_frame_clock( ) ? nullptr : "the engine's frame clock wasn't found";
		}

	}

	bool attach( const engine_t& engine, char* error, std::size_t size ) {
		if( g_attached )
			return true;

		if( const char* const missing = find_engine( engine ) ) {
			std::snprintf( g_unavailable, sizeof( g_unavailable ), "%s", missing );
			std::snprintf( error, size, "%s", missing );
			return false;
		}

		keep_held_input( engine.m_held_input, engine.m_held_input_count );
		g_file_system  = engine.m_file_system;
		g_client       = engine.m_client;
		g_input_system = engine.m_input_system;
		g_sound        = engine.m_engine_sound;

		segments::find_module_sections( signatures( ).game_modules );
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
		if( slot >= slot_limit || !g_slots[ slot ].m_used || !map )
			return false;

		return std::strcmp( g_slots[ slot ].m_map, map ) == 0;
	}

	bool save( std::size_t index, const char* map, outcome_t& outcome ) {
		outcome                           = outcome_t{ };
		const clock_t::time_point started = clock_t::now( );

		if( !g_attached )
			return fail( outcome, g_unavailable );

		if( index >= slot_limit || !map )
			return fail( outcome, "that savestate doesn't exist" );

		// a save replaces the slot's savestate, keeping its store; if it fails
		// the slot is empty.
		slot_t& slot = g_slots[ index ];
		release( index, true );

		if( !paint_pool::hold( ) )
			return fail( outcome, "the paint blobs' job pool couldn't be made" );

		// 1) prepare, with the other threads running.
		quiesce( );
		segments::find_module_sections( signatures( ).game_modules );
		std::size_t arena_room = 0;
		char        reason[ 128 ];
		if( const char* const problem = prepare( slot, arena_room, reason, sizeof( reason ) ) ) {
			resume( );
			free_buffers( slot );
			return fail( outcome, problem );
		}

		// 2) copy, with them stopped.
		const char* const problem = copy_out( index, arena_room );
		resume( );
		if( problem ) {
			g_synced = slot_limit;
			free_buffers( slot );
			return fail( outcome, problem );
		}

		// 3) pin what it refers to outside its memory.
		guards::on_save( index );
		waits::on_save( index );

		// it is the current one now.
		slot.m_used = true;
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

		if( !g_attached )
			return fail( outcome, g_unavailable );

		if( !saved( index, map ) )
			return fail( outcome, g_drop_reason ? g_drop_reason : "that savestate isn't saved on this map" );

		// a device reset released the Direct3D objects it refers to.
		if( !guards::graphics_intact( index ) ) {
			release( index, false );
			return fail( outcome,
			             "the graphics device was reset since it was taken (a video mode change): save it again" );
		}

		const slot_t& slot = g_slots[ index ];
		if( !written_room( ( slot.m_image_end - arena::base( ) ) / page + 16 ) )
			return fail( outcome, "out of memory" );

		const std::size_t always_kept = g_kept.count( );
		if( kept && !g_kept.add( *kept ) )
			return fail( outcome, "too much of the game would have to stay as it is" );

		// 1) let go of the discarded timeline's outside objects while its
		// owners are intact: its sounds through the engine, then the guards.
		if( g_sound )
			g_sound->StopAllSounds( true );

		guards::before_restore( index );
		quiesce( );
		g_kept.take( );

		// 2) copy back: only what was written since, if the arena followed it.
		const bool        whole   = index != g_synced || !os::writes_watched( );
		const char* const problem = copy_back( index, whole );
		g_kept.truncate( always_kept );
		resume( );
		if( problem )
			return fail( outcome, problem );

		// 3) the restored timeline's outside objects; it is the current one now.
		guards::after_restore( index );
		g_synced = index;
		map_segments( index );
		settle_input( );

		outcome.m_bytes = slot.m_store_size;
		outcome.m_ms    = elapsed_ms( started );

		return true;
	}

	void test_without_memory( ) noexcept {
		g_no_memory = true;
	}

	void file_closing( ) noexcept {
		guards::files::closing_next( );
	}

	bool file_closed( const char* path ) {
		const slot_mask_t writers = guards::files::closed( path );

		for( std::size_t slot = 0; slot < slot_limit; ++slot ) {
			if( writers & slot_bit( slot ) )
				release( slot, false );
		}

		return !writers;
	}

	void drop( std::size_t slot ) {
		if( slot < slot_limit )
			release( slot, false );
	}

	void shutdown( ) {
		drop_all( );
		paint_pool::release( );
	}

	void level_shutdown( ) {
		g_drop_reason = guards::level_change_blocker( );
		if( g_drop_reason )
			drop_all( );
	}

	void map_loaded( const char* map ) {
		for( std::size_t slot = 0; slot < slot_limit; ++slot )
			if( !saved( slot, map ) )
				release( slot, false );

		if( g_attached )
			segments::find_module_sections( signatures( ).game_modules );
	}

}
