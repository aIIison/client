#include "frame_ends.h"

#include "frame_metrics.h"
#include "os.h"
#include "precise_wait.h"
#include "vulkan_layer_device.h"

#include <chrono>
#include <thread>

namespace p2sr {
	using namespace vk;

	namespace {
		// a present is waited for in slices, so a swapchain going away waits for it at most one slice; one that hasn't
		// ended after give_up_ns isn't waited for any longer.
		constexpr std::uint64_t slice_ns{ 5'000'000 };
		constexpr std::uint64_t give_up_ns{ 200'000'000 };

		// how often a thread without presents looks whether it is still needed.
		constexpr std::chrono::milliseconds idle_look{ 100 };
	}

	// -- the presents --

	void FrameEnds::follow( present_t present ) noexcept {
		if( !present.m_frames.m_traced && !( present.m_frames.m_frame && pacing( ) ) )
			return;

		present.m_generation = m_generation.load( );
		m_gpu.add( present );
	}

	bool FrameEnds::take( frame_end_t& out ) noexcept {
		const frame_end_t* const end = m_ends.front( );
		if( !end )
			return false;

		out = *end;
		m_ends.pop( );

		return true;
	}

	void FrameEnds::retire( ) noexcept {
		const std::uint32_t retired = m_generation.fetch_add( 1 );
		m_gpu.leave( retired );
		m_display.leave( retired );
	}

	bool FrameEnds::followed( ) const noexcept {
		const FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
		return pacing( ) || ( metrics && metrics->collecting( ) );
	}

	// -- how one ends --

	void FrameEnds::wait_for_gpu( present_t& present ) noexcept {
		const layer_device_t& device = *present.m_device;

		VkSemaphoreWaitInfo done{ };
		done.sType          = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
		done.semaphoreCount = 1;
		done.pSemaphores    = &present.m_done.m_semaphore;
		done.pValues        = &present.m_done.m_value;

		const bool finished = present.m_done.m_semaphore && m_gpu.wait( present, [ & ]( std::uint64_t slice ) {
			return device.m_wait_semaphores( device.m_device, &done, slice );
		} );

		// without vsync the picture goes out right then. the driver's own word for it comes up to 2 ms later, in
		// batches, so it is asked only under vsync, or when the GPU's end isn't known.
		if( finished )
			present.m_finished = os::steady_ns( );

		if( present.m_vsync || !finished )
			m_display.add( present );
		else
			ended( present, 0 );
	}

	void FrameEnds::wait_for_display( present_t& present ) noexcept {
		const layer_device_t& device = *present.m_device;

		const bool shown = present.m_id && m_display.wait( present, [ & ]( std::uint64_t slice ) {
			return device.m_wait_for_present( device.m_device, present.m_swapchain, present.m_id, slice );
		} );

		if( shown )
			ended( present, os::steady_ns( ) );
	}

	void FrameEnds::ended( const present_t& present, std::int64_t shown ) noexcept {
		const Qpc::tick_t now = Qpc::now( );
		std::lock_guard   lock{ m_ended };

		const handed_frames_t& frames = present.m_frames;
		const frame_end_t      end{ frames.m_frame, present.m_submitted, present.m_finished, shown };
		if( pacing( ) && end.m_frame && end.m_finished && m_ends.push( end ) )
			m_paced.fetch_add( 1, std::memory_order_relaxed );

		FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
		if( metrics && frames.m_traced )
			metrics->record_displayed( frames.m_traced, now );
	}

	// -- a thread that waits --

	void FrameEnds::Waiter::add( const present_t& present ) noexcept {
		// full: nothing ends any more, and this one has no end either.
		if( !m_presents.push( present ) )
			return;

		// added first, so a thread that is ending sees the present, or a new one takes it.
		if( !m_started.exchange( true ) ) {
			std::thread( [ this ] { run( ); } ).detach( );
			return;
		}

		std::atomic_thread_fence( std::memory_order_seq_cst );
		if( !m_idle.load( ) )
			return;

		// it holds the mutex until it sleeps.
		{
			std::lock_guard asleep{ m_mutex };
		}
		m_wake.notify_one( );
	}

	void FrameEnds::Waiter::run( ) noexcept {
		// the times are taken when the driver wakes this thread.
		os::raise_thread_priority( );

		present_t present{ };
		while( next( present ) )
			( m_owner.*m_wait )( present );
	}

	// waits for the next one; false when the thread should end.
	bool FrameEnds::Waiter::next( present_t& present ) noexcept {
		for( ;; ) {
			if( const present_t* const first = m_presents.front( ) ) {
				present = *first;
				m_presents.pop( );

				return true;
			}

			// nobody follows the frames any more: the thread ends, unless a present came in meanwhile and no new
			// thread took it.
			if( !m_owner.followed( ) ) {
				m_started.store( false );

				if( m_presents.empty( ) || m_started.exchange( true ) )
					return false;

				continue;
			}

			std::unique_lock lock{ m_mutex };
			m_idle.store( true );
			std::atomic_thread_fence( std::memory_order_seq_cst );

			if( m_presents.empty( ) )
				m_wake.wait_for( lock, idle_look );

			m_idle.store( false );
		}
	}

	template < typename driver_wait_t >
	bool FrameEnds::Waiter::wait( const present_t& present, driver_wait_t&& driver_wait ) noexcept {
		// one retired after this check waits for the slice to end (leave).
		m_waiting.store( present.m_generation );

		VkResult      result = VK_TIMEOUT;
		std::uint64_t waited = 0;
		while( result == VK_TIMEOUT && waited < give_up_ns && m_owner.m_generation.load( ) == present.m_generation ) {
			result = driver_wait( slice_ns );
			waited += slice_ns;
		}

		m_waiting.store( 0 );
		return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
	}

	void FrameEnds::Waiter::leave( std::uint32_t generation ) const noexcept {
		std::uint32_t waiting = m_waiting.load( );
		while( waiting && waiting <= generation ) {
			std::this_thread::yield( );
			waiting = m_waiting.load( );
		}
	}
}
