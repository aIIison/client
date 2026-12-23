#pragma once

#include "frame_latency.h"
#include "latency_vendor.h"
#include "vulkan_api.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace p2sr {
	class FrameMetrics;

	// vulkan_layer_device.h: what the layer keeps per Vulkan instance and device.
	struct layer_instance_t;
	struct layer_device_t;

	// the client's Vulkan layer, between DXVK and the driver (docs/re/latency.md): the core
	// is its library. it turns on the vendors' low latency, which DXVK never does, gives a
	// window vsync, and times when each traced frame is shown.
	//
	// anything missing (the layer, an extension, a driver call) leaves the client's own
	// pacing in charge, and problem( ) says why.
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

		// whether frame_begin and its markers run this frame (the vendor path in use, or
		// timings being collected).
		bool marking( ) const noexcept;

		// every frame: whether a vendor path may run (not while p2sr_pacing_test forces the
		// client's). the driver's low-latency mode follows it and the chosen path.
		void set_low_latency( bool row_on ) noexcept;

		// before the next frame reads its input: the driver's wait (Reflex's sleep or
		// Anti-Lag 2's input stage). false when it couldn't: path( ) says why.
		bool sleep( ) noexcept;

		// a frame runs from here (its id), and ends at CEngine::Frame's tail.
		std::uint64_t frame_begin( ) noexcept;
		void          frame_end( ) noexcept;

		// the presenting thread, around the game device's D3D9 Present: the vendor path's
		// frame it shows (0 for none), and its end. traced is the frame trace's frame
		// (FrameMetrics::present_frame), 0 for none.
		std::uint64_t present_begin( std::uint32_t traced ) noexcept;
		void          present_end( std::uint64_t frame ) noexcept;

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

		// ---- the display times ----------------------------------------------

		// the frame trace, which gets each traced frame's display time.
		void set_metrics( FrameMetrics* metrics ) noexcept {
			m_metrics.store( metrics, std::memory_order_release );
		}

		// for p2sr_status: frames whose display was timed, and why none can be.
		std::uint64_t displayed( ) const noexcept {
			return m_displayed.load( std::memory_order_relaxed );
		}

		const char* display_problem( ) const noexcept;

	private:
		// the renderer's GetProcAddress under place_under.
		static void* P2SR_STDCALL FindFunction( void* module, const char* name );

		static vk::PFN_vkVoidFunction P2SR_STDCALL GetInstanceProcAddr( vk::VkInstance instance, const char* name );
		static vk::PFN_vkVoidFunction P2SR_STDCALL GetDeviceProcAddr( vk::VkDevice device, const char* name );

		static vk::VkResult P2SR_STDCALL CreateInstance( const void* create_info, const void* allocator,
		                                                 vk::VkInstance* instance );
		static void P2SR_STDCALL         DestroyInstance( vk::VkInstance instance, const void* allocator );
		static vk::VkResult P2SR_STDCALL CreateDevice( vk::VkPhysicalDevice          physical,
		                                               const vk::VkDeviceCreateInfo* create_info, const void* allocator,
		                                               vk::VkDevice* device );
		static void P2SR_STDCALL         DestroyDevice( vk::VkDevice device, const void* allocator );

		static vk::VkResult P2SR_STDCALL CreateSwapchainKHR( vk::VkDevice device, const void* create_info,
		                                                     const void* allocator, vk::VkSwapchainKHR* swapchain );
		static void P2SR_STDCALL         DestroySwapchainKHR( vk::VkDevice device, vk::VkSwapchainKHR swapchain,
		                                                      const void* allocator );
		static vk::VkResult P2SR_STDCALL QueuePresentKHR( vk::VkQueue queue, const vk::VkPresentInfoKHR* present );
		static vk::VkResult P2SR_STDCALL WaitForPresentKHR( vk::VkDevice device, vk::VkSwapchainKHR swapchain,
		                                                    std::uint64_t present_id, std::uint64_t timeout );

		void probe( ) noexcept;

		// a client call may use the active device between these two; a device or swapchain
		// goes away only once none does.
		layer_device_t* enter( ) noexcept;
		void            leave( ) noexcept;
		void            wait_for_users( ) noexcept;

		// takes a vendor path away from the device; the client's pacing runs from now on.
		void give_up( layer_device_t& device, const char* why ) noexcept;

		void apply_sleep_mode( layer_device_t& device, vk::VkSwapchainKHR swapchain ) noexcept;
		bool reflex_sleep( layer_device_t& device, vk::VkSwapchainKHR swapchain ) noexcept;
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

		// the display thread: DXVK's presenting thread queues each traced present, the thread
		// waits for the driver to show it. a swapchain or device going away retires the waits
		// of the generation before it, and waits until the thread is out of them.
		struct display_wait_t {
			layer_device_t*    m_device;
			vk::VkSwapchainKHR m_swapchain;
			std::uint64_t      m_id;
			std::uint32_t      m_traced;
			std::uint32_t      m_generation;
		};

		void queue_display_wait( const display_wait_t& wait ) noexcept;
		void wait_for_displays( ) noexcept;
		bool next_display_wait( display_wait_t& wait ) noexcept;
		void time_display( const display_wait_t& wait ) noexcept;
		void retire_display_waits( ) noexcept;

		std::atomic< FrameMetrics* >    m_metrics{ };
		SpscRing< display_wait_t, 128 > m_display_waits;
		std::mutex                      m_display_mutex;
		std::condition_variable         m_display_wake;
		std::atomic_bool                m_display_idle{ };
		std::atomic_bool                m_display_started{ };
		std::atomic< std::uint32_t >    m_generation{ 1 };
		std::atomic< std::uint32_t >    m_waiting_generation{ };  // 0 while not in a driver wait
		std::atomic< std::uint64_t >    m_displayed{ };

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
