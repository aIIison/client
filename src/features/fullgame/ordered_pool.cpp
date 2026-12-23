#include "ordered_pool.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace p2sr::run_demos {
	bool run_ordered( std::size_t count, std::size_t              width, bool ( *work )( void*, std::size_t ),
	                  bool ( *done )( void*, std::size_t ), void* context ) {
		enum state_t : std::uint8_t {
			waiting,
			worked,
			failed
		};

		std::mutex                  mutex;
		std::condition_variable     changed;
		std::vector< std::uint8_t > states( count, waiting );
		std::size_t                 next{ }, finished{ };
		bool                        stop{ };
		width = width ? width : 1;

		const auto worker = [ & ] {
			std::unique_lock lock{ mutex };
			while( true ) {
				changed.wait( lock, [ & ] { return stop || next >= count || next < finished + width; } );

				if( stop || next >= count )
					return;

				const std::size_t index = next++;
				lock.unlock( );
				const bool ok = work( context, index );
				lock.lock( );
				states[ index ] = ok ? worked : failed;
				changed.notify_all( );
			}
		};

		std::vector< std::thread > threads;

		for( std::size_t thread = 0; thread < width && thread < count; ++thread )
			threads.emplace_back( worker );

		{
			std::unique_lock lock{ mutex };
			while( finished < count ) {
				changed.wait( lock, [ & ] { return states[ finished ] != waiting; } );

				if( states[ finished ] == failed )
					break;

				lock.unlock( );
				const bool go = done( context, finished );
				lock.lock( );

				if( !go )
					break;

				++finished;
				changed.notify_all( );
			}

			stop = true;
		}

		changed.notify_all( );

		for( std::thread& thread : threads )
			thread.join( );

		return finished == count;
	}
}
