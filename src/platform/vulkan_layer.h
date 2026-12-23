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

	// vulkan_layer.cpp: what the layer keeps per Vulkan instance and device.
	struct layer_instance_t;
	struct layer_device_t;

	// the client's Vulkan layer. DXVK's d3d9 never enables the vendors'
	// low-latency extensions, so the layer does it under DXVK: the boot step
	// (boot/vulkan_layer_env.h) puts it in the Vulkan loader's environment
	// before the game starts, from the client's own files, and the core is
	// the layer's library. where the loader ignores that environment (a
	// game run as administrator), place_under puts it straight under
	// DXVK instead. on the game's device it
	// - enables VK_NV_low_latency2 and VK_KHR_present_id (NVIDIA) or
	//   VK_AMD_anti_lag (AMD) at vkCreateDevice where the driver has them and
	//   a vendor's mode was chosen when the game started,
	// - makes DXVK's swapchains latency swapchains and sets Reflex's sleep mode,
	// - gives each vkQueuePresentKHR the present id of the game frame it shows
	//   (DXVK's own ids are translated for its vkWaitForPresentKHR),
	// and lets the client's frame limiter sleep through the driver and set the
	// markers (Low latency, fixes/latency/frame_limiter.h). anything missing (the
	// layer, an extension, a driver call) leaves the client's pacing in charge
	// and problem( ) says why.
	//
	// on every device it also
	// - presents a window's frames in FIFO while mat_vsync is on: the game
	//   asks DXVK for immediate presents in every window, and DXVK's
	//   swapchains switch the mode per present (VK_KHR_swapchain_maintenance1),
	// - times when the driver shows each traced frame (VK_KHR_present_wait,
	//   while p2sr_trace or the HUD's latency readouts run) on a thread of
	//   its own, which ends when they stop.
	class VulkanLayer {
	public:
		// the loader's entry (vkNegotiateLoaderLayerInterfaceVersion), which the
		// core's library exports.
		static vk::VkResult negotiate( vk::VkNegotiateLayerInterface* version ) noexcept;

		// the layer's name in its manifest.
		static constexpr const char* layer_name{ "VK_LAYER_P2SR_low_latency" };

		// boot, where the Vulkan loader ignores the layer's environment (a
		// game run as administrator): the renderer's module (DXVK,
		// already loaded) gets the layer's vkGetInstanceProcAddr from its
		// GetProcAddress, and the layer calls the loader's next, so the
		// renderer's instances and devices pass through it as through the
		// loader's layer chain. false, changing nothing, when the module
		// doesn't import GetProcAddress.
		bool place_under( std::uintptr_t renderer ) noexcept;

		// boot: why the layer wasn't put in the loader's environment; null
		// when it was.
		void set_boot_problem( const char* problem ) noexcept {
			m_boot_problem.store( problem, std::memory_order_release );
		}

		// the game thread, every frame: whether a window's presents wait for
		// the display (mat_vsync in a window).
		void set_window_vsync( bool on ) noexcept {
			m_window_vsync.store( on, std::memory_order_relaxed );
		}

		// for p2sr_status: the present mode (VkPresentModeKHR) of the game's
		// last Vulkan present, -1 while none was seen, and whether its
		// swapchain can switch to FIFO.
		std::int32_t presented_mode( ) const noexcept;
		bool         window_vsync_possible( ) const noexcept;

		// the frame trace, which gets each traced frame's display time.
		void set_metrics( FrameMetrics* metrics ) noexcept {
			m_metrics.store( metrics, std::memory_order_release );
		}

		// for p2sr_status: frames whose display was timed, and why none can be.
		std::uint64_t displayed( ) const noexcept {
			return m_displayed.load( std::memory_order_relaxed );
		}

		const char* display_problem( ) const noexcept;

		// the game thread, from the Video page's NVIDIA Reflex and AMD
		// Anti-Lag 2 rows: the path the player chose. a vendor's
		// path only runs where the GPU has it.
		void choose( latency_path_t chosen ) noexcept {
			m_chosen.store( chosen, std::memory_order_relaxed );
		}

		// the game thread, from the NVIDIA Reflex row: whether
		// Reflex's sleep mode also keeps the GPU's clocks up (On + Boost).
		void set_boost( bool boost ) noexcept {
			m_boost.store( boost, std::memory_order_relaxed );
		}

		// the game thread, for p2sr_feature: whether the driver's sleep mode
		// was last set with boost.
		bool boosting( ) const noexcept {
			return m_sleep_mode && m_sleep_boost;
		}

		// the game thread: what holds frames back, the chosen path where
		// the game's device has it, else the client's.
		latency_path_t path( ) const noexcept;

		// the vendor path the game's device has (client for none): the
		// row the Video page shows.
		latency_path_t supported( ) const noexcept;

		// the vendor path the game's GPU has, or, without the layer, the one
		// start_probe found; false while neither is known.
		bool offered( latency_path_t& out ) const noexcept;

		// boot, when the layer isn't put in the loader's environment: find
		// the vendor path the GPU has, for the Video page's rows, on a thread
		// of its own.
		void start_probe( ) noexcept;

		// the game thread: whether frame_begin and its markers run this
		// frame (the vendor path in use, or timings being collected).
		bool marking( ) const noexcept;

		// why path( ) is the client's: a fixed string, empty for a vendor path.
		const char* problem( ) const noexcept;

		// the game thread, every frame: whether a vendor path may run (not
		// while p2sr_pacing_test forces the client's); the driver's
		// low-latency mode follows it and the chosen path.
		void set_low_latency( bool row_on ) noexcept;

		// the game thread, before the next frame reads its input: the
		// driver's wait (Reflex's sleep or Anti-Lag 2's input stage). false
		// when it couldn't (the vendor path went away: path( ) says why).
		bool sleep( ) noexcept;

		// the game thread: a frame runs from here (its id), and ends at
		// CEngine::Frame's tail.
		std::uint64_t frame_begin( ) noexcept;
		void          frame_end( ) noexcept;

		// the presenting thread, around the game device's D3D9 Present: the
		// vendor path's frame it shows (0 for none), and its end. traced is
		// the frame trace's frame (FrameMetrics::present_frame), 0 for none.
		// one relaxed load while the layer has no device.
		std::uint64_t present_begin( std::uint32_t traced ) noexcept;
		void          present_end( std::uint64_t frame ) noexcept;

		// development (p2sr_latency_timings), the game thread: on an NVIDIA
		// device, collect the driver's own times of each frame
		// (vkGetLatencyTimingsNV) from now on, whichever path runs; Reflex's
		// markers run while it collects, its sleep only when it is chosen.
		// summary writes each stage's median from the frame's start and
		// false when nothing was collected.
		void collect_timings( bool on ) noexcept;
		bool timings_summary( char* out, std::size_t size ) noexcept;

		// the HUD's render time, the game thread: while on and
		// Reflex runs, the driver's times are read as for
		// p2sr_latency_timings, and each frame's start to GPU end (its "GPU
		// end") waits for take_render_times, the newest live_render_times
		// between two calls. nothing is read while it is off.
		static constexpr std::size_t live_render_times{ 64 };

		void set_live_timings( bool on ) noexcept {
			m_live_timings = on;

			if( !on )
				m_live_count = 0;
		}

		std::size_t take_render_times( latency_reading_t* out, std::size_t max ) noexcept;

		// for p2sr_feature: frames the driver held, and sleeps that timed out.
		std::uint64_t sleeps( ) const noexcept {
			return m_sleeps.load( std::memory_order_relaxed );
		}

		std::uint64_t timeouts( ) const noexcept {
			return m_timeouts.load( std::memory_order_relaxed );
		}

		bool loaded( ) const noexcept {
			return m_loaded.load( std::memory_order_acquire );
		}

	private:
		// vulkan_layer.cpp: the loader's side, and the renderer's
		// GetProcAddress under place_under.
		static void* P2SR_STDCALL                  FindFunction( void* module, const char* name );
		static vk::PFN_vkVoidFunction P2SR_STDCALL GetInstanceProcAddr( vk::VkInstance instance, const char* name );
		static vk::PFN_vkVoidFunction P2SR_STDCALL GetDeviceProcAddr( vk::VkDevice device, const char* name );
		static vk::VkResult P2SR_STDCALL           CreateInstance( const void* create_info, const void* allocator,
		                                                           vk::VkInstance* instance );
		static void P2SR_STDCALL                   DestroyInstance( vk::VkInstance instance, const void* allocator );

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

		void            probe( ) noexcept;
		void            apply_sleep_mode( layer_device_t& device, vk::VkSwapchainKHR swapchain ) noexcept;
		void            read_timings( layer_device_t& device ) noexcept;
		void            marker( layer_device_t& device, std::uint64_t frame, vk::VkLatencyMarkerNV which ) noexcept;
		void            give_up( layer_device_t& device, const char* why ) noexcept;
		void            anti_lag_present( layer_device_t& device, std::uint64_t frame ) noexcept;
		void            wait_for_users( ) noexcept;
		void            queue_display_wait( layer_device_t& device, vk::VkSwapchainKHR swapchain, std::uint64_t id,
		                                    std::uint32_t traced ) noexcept;
		void            wait_for_displays( ) noexcept;
		void            retire_display_waits( ) noexcept;
		layer_device_t* enter( ) noexcept;
		void            leave( ) noexcept;

		std::mutex                     m_mutex;  // creation and destruction only
		std::atomic< const char* >     m_boot_problem{ };
		std::atomic< const char* >     m_device_problem{ };  // the last device's, while no device has a vendor path
		std::atomic_bool               m_loaded{ };
		std::atomic< layer_device_t* > m_active{ };       // the device of the game's swapchain
		std::atomic< std::int32_t >    m_users{ };        // client calls inside m_active
		std::atomic_bool               m_low_latency{ };  // the chosen vendor path is in use
		std::atomic< latency_path_t >  m_chosen{ latency_path_t::client };
		std::atomic_bool               m_collecting{ };
		std::atomic_bool               m_probe_done{ };
		std::atomic< latency_path_t >  m_probed{ latency_path_t::client };
		std::atomic< std::uint32_t >   m_game_thread{ };
		std::atomic< std::uint64_t >   m_sleeps{ };
		std::atomic< std::uint64_t >   m_timeouts{ };
		std::atomic_bool               m_window_vsync{ };
		std::atomic< FrameMetrics* >   m_metrics{ };

		// the display thread: DXVK's presenting thread queues each
		// traced present, the thread waits for the driver to show it. a
		// swapchain or device going away retires the waits of the
		// generation before it, and waits until the thread is out of them.
		struct display_wait_t {
			layer_device_t*    m_device;
			vk::VkSwapchainKHR m_swapchain;
			std::uint64_t      m_id;
			std::uint32_t      m_traced;
			std::uint32_t      m_generation;
		};

		SpscRing< display_wait_t, 128 > m_display_waits;
		std::mutex                      m_display_mutex;
		std::condition_variable         m_display_wake;
		std::atomic_bool                m_display_idle{ };
		std::atomic_bool                m_display_started{ };
		std::atomic< std::uint32_t >    m_generation{ 1 };
		std::atomic< std::uint32_t >    m_waiting_generation{ };  // 0 while not in a driver wait
		std::atomic< std::uint64_t >    m_displayed{ };

		// the game thread's frames and the presenting thread's hand-off.
		LatencyFrames    m_frames;
		PresentHandoff   m_handoff;
		std::int32_t     m_timeouts_in_row{ };
		bool             m_sleep_mode{ };   // as last set, game thread
		bool             m_sleep_boost{ };  // likewise
		std::atomic_bool m_boost{ };        // Reflex's boost, as the row asks

		// p2sr_latency_timings, game thread: per frame, each stage's end
		// from the frame's start, in ms (simulation, render submit, present
		// call, driver, OS queue, GPU start, GPU end).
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
