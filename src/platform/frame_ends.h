#pragma once

#include "latency_vendor.h"
#include "spsc_ring.h"
#include "vulkan/vulkan_api.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace p2sr {
	class FrameMetrics;
	struct layer_device_t;

	// how a frame ended, on the steady clock in ns.
	struct frame_end_t {
		std::uint64_t m_frame;
		std::int64_t  m_submitted;  // its last commands went to the GPU
		std::int64_t  m_finished;   // the GPU was done with it; vsync: it had drawn it, the display may still wait
		std::int64_t  m_shown;      // vsync: the driver said the display took it; 0 without
	};

	// what the GPU signals once it is done with something: a timeline semaphore (null when that isn't known) and the
	// value it gets.
	struct gpu_signal_t {
		vk::VkSemaphore m_semaphore;
		std::uint64_t   m_value;
	};

	// follows the game's Vulkan presents until they are over (docs/re/latency.md, "How a frame ends"): for Low
	// latency's pacing, and for the frame trace's input to display. costs nothing while neither runs.
	class FrameEnds {
	public:
		// a present, and what the driver tells of it.
		struct present_t {
			const layer_device_t* m_device;
			vk::VkSwapchainKHR    m_swapchain;
			std::uint64_t         m_id;  // 0 when it can't be waited for
			handed_frames_t       m_frames;
			gpu_signal_t          m_done;
			std::int64_t          m_submitted;
			std::int64_t          m_finished;
			bool                  m_vsync;
			std::uint32_t         m_generation;
		};

		FrameEnds( ) : m_gpu{ *this, &FrameEnds::wait_for_gpu }, m_display{ *this, &FrameEnds::wait_for_display } { }

		// who wants to know. metrics: the frame trace, null for none.
		void set_metrics( FrameMetrics* metrics ) noexcept {
			m_metrics.store( metrics, std::memory_order_release );
		}

		void set_pacing( bool on ) noexcept {
			m_pacing.store( on, std::memory_order_relaxed );
		}

		bool pacing( ) const noexcept {
			return m_pacing.load( std::memory_order_relaxed );
		}

		// DXVK's presenting thread: the driver gets this present now.
		void follow( present_t present ) noexcept;

		// the game thread: how the frames ended, oldest first, while the pacing is on.
		bool take( frame_end_t& out ) noexcept;

		// a swapchain or a device goes away: gives up every present until now, and returns once no thread waits for
		// one.
		void retire( ) noexcept;

		// for p2sr_feature: the frames the pacing got the end of.
		std::uint64_t paced( ) const noexcept {
			return m_paced.load( std::memory_order_relaxed );
		}

	private:
		// a thread that waits for one present after the other. it starts with the first one, and ends once nobody
		// follows the frames.
		class Waiter {
		public:
			using wait_fn_t = void ( FrameEnds::* )( present_t& present ) noexcept;

			Waiter( FrameEnds& owner, wait_fn_t wait ) : m_owner{ owner }, m_wait{ wait } { }

			// one thread's only.
			void add( const present_t& present ) noexcept;

			// calls the driver's wait in slices until it is over, given up or retired; whether it succeeded.
			template < typename driver_wait_t >
			bool wait( const present_t& present, driver_wait_t&& driver_wait ) noexcept;

			// until the thread is out of every wait of this generation or before.
			void leave( std::uint32_t generation ) const noexcept;

		private:
			void run( ) noexcept;
			bool next( present_t& present ) noexcept;

			FrameEnds& m_owner;
			wait_fn_t  m_wait;

			SpscRing< present_t, 128 >   m_presents;
			std::mutex                   m_mutex;
			std::condition_variable      m_wake;
			std::atomic_bool             m_idle{ };
			std::atomic_bool             m_started{ };
			std::atomic< std::uint32_t > m_waiting{ };  // the generation it waits for a present of; 0 for none
		};

		bool followed( ) const noexcept;
		void wait_for_gpu( present_t& present ) noexcept;
		void wait_for_display( present_t& present ) noexcept;
		void ended( const present_t& present, std::int64_t shown ) noexcept;

		std::atomic< FrameMetrics* > m_metrics{ };
		std::atomic_bool             m_pacing{ };
		std::atomic< std::uint32_t > m_generation{ 1 };

		// the GPU is done with the next frame while the display still waits for this one, so each has its own thread.
		Waiter m_gpu;
		Waiter m_display;

		// which of the two threads ends a frame changes with vsync.
		std::mutex                   m_ended;
		SpscRing< frame_end_t, 64 >  m_ends;
		std::atomic< std::uint64_t > m_paced{ };
	};
}
