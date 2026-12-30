#pragma once

#include "frame_ends.h"
#include "frame_latency.h"
#include "latency_vendor.h"
#include "vulkan/vulkan_api.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace p2sr {
	// vulkan_layer_device.h: what the layer keeps per Vulkan instance and device.
	struct layer_instance_t;
	struct layer_device_t;

	// NVIDIA's own wait holds frames in steps of about 1.6 ms, which costs short ones much of their rate
	// (docs/re/latency.md): it runs only while the frames are long enough for it.
	class LongFrames {
	public:
		// it goes off below the first length and comes back above the second, in seconds.
		static constexpr double too_short{ 0.0025 };
		static constexpr double long_enough{ 0.0028 };

		// a frame took this long, in seconds. true when that switched it.
		bool follow( double length ) noexcept;

		bool on( ) const noexcept {
			return m_on.load( std::memory_order_relaxed );
		}

	private:
		// the average length follows each frame by this much, and one frame, like a load's, counts as this at most.
		static constexpr double length_follow{ 1.0 / 32.0 };
		static constexpr double longest_length{ 0.01 };

		std::atomic_bool m_on{ };
		double           m_length{ };
	};

	// the client's Vulkan layer, between DXVK and the driver (docs/re/latency.md), whose library
	// is the core: the vendors' low latency, a window's vsync and the display times. anything
	// missing leaves the client's own pacing in charge, and problem( ) says why.
	class VulkanLayer {
	public:
		// ---- the loader's side: vulkan_layer.cpp ----------------------------

		// the loader's entry (vkNegotiateLoaderLayerInterfaceVersion), which the
		// core's library exports.
		static vk::VkResult negotiate( vk::VkNegotiateLayerInterface* version ) noexcept;

		// the layer's name in its manifest.
		static constexpr const char* layer_name{ "VK_LAYER_P2SR_low_latency" };

		// boot, where the Vulkan loader ignores the layer's environment (a game run as
		// administrator): puts the layer straight under the renderer's module (DXVK, already
		// loaded). false, changing nothing, when it doesn't import GetProcAddress.
		bool place_under( std::uintptr_t renderer ) noexcept;

		// boot: why the layer wasn't put in the loader's environment; null when it was.
		void set_boot_problem( const char* problem ) noexcept {
			m_boot_problem.store( problem, std::memory_order_release );
		}

		// boot, when the layer isn't put in the loader's environment: find the vendor path
		// the GPU has, for the Video page's rows, on a thread of its own.
		void start_probe( ) noexcept;

		bool loaded( ) const noexcept {
			return m_loaded.load( std::memory_order_acquire );
		}

		// whether a device made through the layer is still there.
		bool device_alive( ) const noexcept;

		// the game thread, every frame: whether a window's presents wait for the display
		// (mat_vsync in a window).
		void set_window_vsync( bool on ) noexcept {
			m_window_vsync.store( on, std::memory_order_relaxed );
		}

		// for p2sr_status: the present mode (VkPresentModeKHR) of the game's last Vulkan
		// present, -1 while none was seen, and whether its swapchain can switch to FIFO.
		std::int32_t presented_mode( ) const noexcept;
		bool         window_vsync_possible( ) const noexcept;

		// ---- low latency: vulkan_layer_latency.cpp, the game thread ----------

		// from the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows: the path the player
		// chose. a vendor's path only runs where the GPU has it.
		void choose( latency_path_t chosen ) noexcept {
			m_chosen.store( chosen, std::memory_order_relaxed );
		}

		// whether Reflex's sleep mode also keeps the GPU's clocks up (On + Boost).
		void set_boost( bool boost ) noexcept {
			m_boost.store( boost, std::memory_order_relaxed );
		}

		// for p2sr_feature: whether the driver's sleep mode was last set with boost.
		bool boosting( ) const noexcept {
			return m_sleep_mode && m_sleep_boost;
		}

		// what holds frames back: the chosen path where the game's device has it, else the
		// client's.
		latency_path_t path( ) const noexcept;

		// why path( ) is the client's: a fixed string.
		const char* problem( ) const noexcept;

		// the vendor path the game's device has (client for none): the row the Video page
		// shows.
		latency_path_t supported( ) const noexcept;

		// the vendor path the game's GPU has, or, without the layer, the one start_probe
		// found; false while neither is known.
		bool offered( latency_path_t& out ) const noexcept;

		// how each frame ends, for the client's pacing and the frame trace.
		FrameEnds& frame_ends( ) noexcept {
			return m_frame_ends;
		}

		const FrameEnds& frame_ends( ) const noexcept {
			return m_frame_ends;
		}

		// every frame: whether a vendor path may run (not while p2sr_pacing_test forces the
		// client's). the driver's low-latency mode follows it, the chosen path and the frames'
		// length.
		void set_low_latency( bool row_on ) noexcept;

		// before the next frame reads its input: the driver's wait (Reflex's sleep or
		// Anti-Lag 2's input stage). false without one: the frames are too short for Reflex's, or
		// it failed (problem( ) says why).
		bool sleep( ) noexcept;

		// for a demo's report: whether the driver's wait is in use. Reflex's isn't while the frames
		// are too short for it, Anti-Lag 2's always is with its path.
		bool waits( ) const noexcept;

		// a frame runs from here (its id), its drawing is recorded, and it ends at
		// CEngine::Frame's tail.
		std::uint64_t frame_begin( ) noexcept;
		void          frame_recorded( ) noexcept;
		void          frame_end( ) noexcept;

		// the id frame_begin gives next.
		std::uint64_t next_frame( ) const noexcept {
			return m_frames.next( );
		}

		// the presenting thread, around the game device's D3D9 Present. traced is the frame
		// trace's frame (FrameMetrics::present_frame), 0 for none.
		void present_begin( std::uint32_t traced ) noexcept;
		void present_end( ) noexcept;

		// for p2sr_feature: frames the driver held, and sleeps that timed out.
		std::uint64_t sleeps( ) const noexcept {
			return m_sleeps.load( std::memory_order_relaxed );
		}

		std::uint64_t timeouts( ) const noexcept {
			return m_timeouts.load( std::memory_order_relaxed );
		}

		// ---- the driver's times of each frame, NVIDIA only: the game thread --

		// development (p2sr_latency_timings): collect them from now on, whichever path runs.
		// the summary has each stage's median from the frame's start; false when nothing was
		// collected.
		void collect_timings( bool on ) noexcept;
		bool timings_summary( char* out, std::size_t size ) noexcept;

		// the HUD's render time: while on and Reflex runs, each frame's start to GPU end
		// waits for take_render_times, up to live_render_times between two calls. nothing is
		// read while it is off.
		static constexpr std::size_t live_render_times{ 64 };

		void set_live_timings( bool on ) noexcept {
			m_live_timings = on;

			if( !on )
				m_live_count = 0;
		}

		std::size_t take_render_times( latency_reading_t* out, std::size_t max ) noexcept;

		// for p2sr_status: why no frame's way to the display can be timed.
		const char* display_problem( ) const noexcept;

	private:
		// the renderer's GetProcAddress under place_under.
		static void* __stdcall FindFunction( void* module, const char* name );

		static vk::PFN_vkVoidFunction __stdcall GetInstanceProcAddr( vk::VkInstance instance, const char* name );
		static vk::PFN_vkVoidFunction __stdcall GetDeviceProcAddr( vk::VkDevice device, const char* name );

		static vk::VkResult __stdcall CreateInstance( const void* create_info, const void* allocator,
		                                              vk::VkInstance* instance );
		static void __stdcall DestroyInstance( vk::VkInstance instance, const void* allocator );
		static vk::VkResult __stdcall CreateDevice( vk::VkPhysicalDevice          physical,
		                                            const vk::VkDeviceCreateInfo* create_info, const void* allocator,
		                                            vk::VkDevice* device );
		static void __stdcall DestroyDevice( vk::VkDevice device, const void* allocator );

		static vk::VkResult __stdcall CreateSwapchainKHR( vk::VkDevice device, const void* create_info,
		                                                  const void* allocator, vk::VkSwapchainKHR* swapchain );
		static void __stdcall DestroySwapchainKHR( vk::VkDevice device, vk::VkSwapchainKHR swapchain,
		                                           const void* allocator );
		static vk::VkResult __stdcall QueueSubmit2( vk::VkQueue queue, std::uint32_t count,
		                                            const vk::VkSubmitInfo2* submits, vk::VkFence fence );
		static vk::VkResult __stdcall QueuePresentKHR( vk::VkQueue queue, const vk::VkPresentInfoKHR* present );
		static vk::VkResult __stdcall WaitForPresentKHR( vk::VkDevice device, vk::VkSwapchainKHR swapchain,
		                                                 std::uint64_t present_id, std::uint64_t timeout );

		void probe( ) noexcept;

		// a client call may use the active device between these two; a device or swapchain
		// goes away only once none does.
		layer_device_t* enter( ) noexcept;
		void            leave( ) noexcept;
		void            wait_for_users( ) noexcept;

		// takes a vendor path away from the device; the client's pacing runs from now on.
		void give_up( layer_device_t& device, const char* why ) noexcept;

		void follow_frame_length( layer_device_t& device ) noexcept;
		void apply_sleep_mode( layer_device_t& device, vk::VkSwapchainKHR swapchain ) noexcept;
		bool reflex_sleep( layer_device_t& device, vk::VkSwapchainKHR swapchain ) noexcept;
		bool submits_to_reflex( const layer_device_t& device ) const noexcept;
		void marker( layer_device_t& device, std::uint64_t frame, vk::VkLatencyMarkerNV which ) noexcept;
		void anti_lag_present( layer_device_t& device, std::uint64_t frame ) noexcept;

		void  read_timings( layer_device_t& device ) noexcept;
		void  keep_timing( const vk::VkLatencyTimingsFrameReportNV& report ) noexcept;
		float stage_percentile( std::size_t stage, std::size_t percent ) noexcept;

		std::mutex                     m_mutex;  // creation and destruction only
		std::atomic< const char* >     m_boot_problem{ };
		std::atomic< const char* >     m_device_problem{ };  // the last device's, while none has a vendor path
		std::atomic_bool               m_loaded{ };
		std::atomic< layer_device_t* > m_active{ };  // the device of the game's swapchain
		std::atomic< std::int32_t >    m_users{ };   // client calls inside m_active
		std::atomic_bool               m_probe_done{ };
		std::atomic< latency_path_t >  m_probed{ latency_path_t::client };
		std::atomic_bool               m_window_vsync{ };

		std::atomic< latency_path_t > m_chosen{ latency_path_t::client };
		std::atomic_bool              m_boost{ };        // Reflex's boost, as the row asks
		std::atomic_bool              m_low_latency{ };  // the chosen vendor path is in use
		std::atomic_bool              m_collecting{ };
		std::atomic< std::uint32_t >  m_game_thread{ };
		std::atomic< std::uint64_t >  m_sleeps{ };
		std::atomic< std::uint64_t >  m_timeouts{ };

		// the game thread's frames and the presenting thread's hand-off.
		LatencyFrames  m_frames;
		PresentHandoff m_handoff;
		std::int32_t   m_timeouts_in_row{ };
		bool           m_sleep_mode{ };   // as last set, game thread
		bool           m_sleep_boost{ };  // likewise

		LongFrames   m_long_frames;
		std::int64_t m_begun_ns{ };  // the last frame's start

		FrameEnds m_frame_ends;

		// p2sr_latency_timings, game thread: per frame, each stage's end from the frame's
		// start, in ms (simulation, render submit, present call, driver, OS queue, GPU start,
		// GPU end).
		static constexpr std::size_t timing_stages{ 7 };
		static constexpr std::size_t timing_capacity{ 4096 };
		struct timing_sample_t {
			float m_stage[ timing_stages ];
		};

		timing_sample_t m_samples[ timing_capacity ]{ };
		float           m_scratch[ timing_capacity ]{ };
		std::size_t     m_sample_count{ };
		std::uint64_t   m_timed_up_to{ };

		// the HUD's render times, game thread.
		float       m_live_render[ live_render_times ]{ };
		std::size_t m_live_count{ };
		bool        m_live_timings{ };
	};

	// the one layer of the process: the loader calls into it by free functions.
	VulkanLayer& vulkan_layer( ) noexcept;
}
