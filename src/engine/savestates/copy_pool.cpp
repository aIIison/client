// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "copy_pool.h"

#include "os.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

namespace p2sr::savestates::copy_pool {

	namespace {

		constexpr std::size_t max_workers{ 8 };

		// never destroyed: the workers wait on it until the process ends, and on
		// Linux destroying a condition variable waits for its last waiter, so
		// the game would never exit.
		alignas( std::condition_variable ) unsigned char g_wake_storage[ sizeof( std::condition_variable ) ];
		std::condition_variable& g_wake{ *new( g_wake_storage ) std::condition_variable };

		std::uint32_t              g_ids[ max_workers ]{ };
		std::atomic< std::size_t > g_workers{ };
		std::mutex                 g_mutex;
		std::uint64_t              g_generation{ };  // a new job, under g_mutex
		std::size_t                g_woken{ };       // how many workers the job wants
		part_fn_t                  g_part{ };
		void*                      g_context{ };
		std::size_t                g_parts{ };
		std::atomic< std::size_t > g_next{ };
		std::atomic< std::size_t > g_done{ };  // workers finished with the job

		void run_parts( ) {
			for( std::size_t index; ( index = g_next.fetch_add( 1 ) ) < g_parts; )
				g_part( g_context, index );
		}

		void worker( std::size_t slot ) {
			g_ids[ slot ] = os::current_thread_id( );

			for( std::uint64_t seen = 0;; ) {
				// sleep until there is a job that wants this worker.
				{
					std::unique_lock< std::mutex > lock{ g_mutex };
					g_wake.wait( lock, [ & ] { return g_generation != seen && slot < g_woken; } );
					seen = g_generation;
				}

				run_parts( );
				g_done.fetch_add( 1 );
			}
		}

	}

	void start( std::size_t workers ) {
		if( g_workers.load( ) )
			return;

		workers = std::min( workers, max_workers );
		for( std::size_t slot = 0; slot < workers; ++slot ) {
			std::thread thread{ &worker, slot };
			thread.detach( );
		}

		// every worker has its id before the first stop.
		for( std::size_t slot = 0; slot < workers; ++slot )
			while( !g_ids[ slot ] )
				std::this_thread::yield( );

		g_workers.store( workers );
	}

	std::size_t workers( ) noexcept {
		return g_workers.load( );
	}

	const std::uint32_t* thread_ids( ) noexcept {
		return g_ids;
	}

	void run( part_fn_t part, void* context, std::size_t parts ) {
		if( !parts )
			return;

		// the calling thread takes a part too.
		const std::size_t woken = std::min( parts - 1, g_workers.load( ) );
		{
			std::lock_guard< std::mutex > lock{ g_mutex };
			g_part    = part;
			g_context = context;
			g_parts   = parts;
			g_next.store( 0 );
			g_done.store( 0 );
			g_woken = woken;
			++g_generation;
		}

		g_wake.notify_all( );
		run_parts( );

		// until the last worker is through with it.
		while( g_done.load( ) < woken )
			std::this_thread::yield( );
	}

}
