#include "vulkan_layer.h"

#include "frame_metrics.h"
#include "os.h"
#include "precise_wait.h"
#include "vulkan_layer_device.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

// the client's side of its Vulkan layer: Reflex and Anti-Lag 2, the driver's times of each
// frame, and the thread that waits until a traced frame is shown.
namespace p2sr {
	using namespace vk;

	namespace {
		// the longest the game thread waits for the driver's sleep: Low
		// latency's pacing never holds a frame longer either.
		constexpr std::uint64_t sleep_timeout_ns{ 100'000'000 };

		// sleeps in a row that time out before Reflex is given up.
		constexpr std::int32_t max_timeouts_in_row{ 3 };

		// the driver keeps its last 64 frames, so its times are read every 16th.
		constexpr std::uint32_t kept_timings{ 64 };
		constexpr std::uint64_t timing_interval{ 16 };

		// a frame the driver paired with a long gone start says nothing about the delay.
		constexpr std::uint64_t max_timing_us{ 1'000'000 };

		// the display thread waits for a present in slices, so a swapchain going away waits for
		// it at most one slice; a present not shown within max_display_wait_ns is given up.
		constexpr std::uint64_t display_slice_ns{ 5'000'000 };
		constexpr std::uint64_t max_display_wait_ns{ 200'000'000 };

		thread_local std::uint64_t t_present_sequence{ };

		std::int64_t steady_ns( ) noexcept {
			return std::chrono::duration_cast< os::wait_duration_t >( os::wait_clock_t::now( ).time_since_epoch( ) )
			    .count( );
		}

		// ms from a frame's start to a later time of it.
		float ms_from( std::uint64_t start, std::uint64_t end ) noexcept {
			return static_cast< float >( end - start ) / 1000.0f;
		}

		// Anti-Lag 2 at one stage of a frame; it waits inside its input stage.
		void run_anti_lag( const layer_device_t& device, VkAntiLagStageAMD stage, std::uint64_t frame ) noexcept {
			VkAntiLagPresentationInfoAMD info{ };
			info.sType      = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD;
			info.stage      = stage;
			info.frameIndex = frame;

			VkAntiLagDataAMD data{ };
			data.sType             = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
			data.mode              = VK_ANTI_LAG_MODE_ON_AMD;
			data.pPresentationInfo = &info;
			device.m_anti_lag( device.m_device, &data );
		}

		void turn_anti_lag_off( const layer_device_t& device ) noexcept {
			VkAntiLagDataAMD data{ };
			data.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD;
			data.mode  = VK_ANTI_LAG_MODE_OFF_AMD;
			device.m_anti_lag( device.m_device, &data );
		}
	}

	std::uint64_t presenting_sequence( ) noexcept {
		return t_present_sequence;
	}

	latency_path_t VulkanLayer::supported( ) const noexcept {
		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		return device && device->m_swapchain.load( std::memory_order_relaxed )
		           ? device->m_path.load( std::memory_order_relaxed )
		           : latency_path_t::client;
	}

	latency_path_t VulkanLayer::path( ) const noexcept {
		const latency_path_t have = supported( );
		return have == m_chosen.load( std::memory_order_relaxed ) ? have : latency_path_t::client;
	}

	bool VulkanLayer::offered( latency_path_t& out ) const noexcept {
		if( const layer_device_t* device = m_active.load( std::memory_order_acquire ) ) {
			out = device->m_offers;
			return true;
		}

		if( !m_probe_done.load( std::memory_order_acquire ) )
			return false;

		out = m_probed.load( std::memory_order_relaxed );
		return true;
	}

	bool VulkanLayer::marking( ) const noexcept {
		return m_low_latency.load( std::memory_order_relaxed ) ||
		       ( m_collecting.load( std::memory_order_relaxed ) && supported( ) == latency_path_t::reflex );
	}

	const char* VulkanLayer::problem( ) const noexcept {
		if( const char* boot = m_boot_problem.load( std::memory_order_acquire ) )
			return boot;

		if( !loaded( ) )
			return "the renderer's Vulkan instance didn't pass through the client's layer";

		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		if( !device ) {
			const char* why = m_device_problem.load( std::memory_order_acquire );
			return why ? why : "the game's Vulkan device isn't up yet";
		}

		if( !device->m_swapchain.load( std::memory_order_relaxed ) )
			return "the game has no swapchain";

		if( device->m_path.load( std::memory_order_relaxed ) != latency_path_t::client )
			return "NVIDIA Reflex and AMD Anti-Lag 2 are off (Video)";

		return device->m_why.load( std::memory_order_relaxed );
	}

	void VulkanLayer::give_up( layer_device_t& device, const char* why ) noexcept {
		device.m_why.store( why, std::memory_order_relaxed );
		device.m_path.store( latency_path_t::client, std::memory_order_relaxed );
	}

	void VulkanLayer::apply_sleep_mode( layer_device_t& device, VkSwapchainKHR swapchain ) noexcept {
		const bool on    = m_low_latency.load( std::memory_order_relaxed );
		const bool boost = on && m_boost.load( std::memory_order_relaxed );

		VkLatencySleepModeInfoNV mode{ };
		mode.sType           = VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV;
		mode.lowLatencyMode  = on ? VK_TRUE : VK_FALSE;
		mode.lowLatencyBoost = boost ? VK_TRUE : VK_FALSE;
		if( device.m_set_sleep_mode( device.m_device, swapchain, &mode ) != VK_SUCCESS && on )
			give_up( device, "the NVIDIA driver refused Reflex's sleep mode" );
	}

	void VulkanLayer::marker( layer_device_t& device, std::uint64_t frame, VkLatencyMarkerNV which ) noexcept {
		const VkSwapchainKHR swapchain = device.m_swapchain.load( );
		const bool           wanted    = m_low_latency.load( std::memory_order_relaxed ) ||
		                    m_collecting.load( std::memory_order_relaxed );
		if( !frame || !swapchain || !wanted ||
		    device.m_path.load( std::memory_order_relaxed ) != latency_path_t::reflex )
			return;

		VkSetLatencyMarkerInfoNV info{ };
		info.sType     = VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV;
		info.presentID = frame_present_id( frame );
		info.marker    = which;
		device.m_set_marker( device.m_device, swapchain, &info );
	}

	void VulkanLayer::anti_lag_present( layer_device_t& device, std::uint64_t frame ) noexcept {
		if( device.m_path.load( std::memory_order_relaxed ) == latency_path_t::anti_lag &&
		    m_low_latency.load( std::memory_order_relaxed ) )
			run_anti_lag( device, VK_ANTI_LAG_STAGE_PRESENT_AMD, frame );
	}

	void VulkanLayer::set_low_latency( bool row_on ) noexcept {
		// the driver's low-latency mode is on only while the chosen vendor
		// path runs: with client pacing chosen, Reflex's markers alone.
		const bool enabled = row_on && path( ) != latency_path_t::client;
		const bool boost   = m_boost.load( std::memory_order_relaxed );
		if( enabled == m_sleep_mode && boost == m_sleep_boost )
			return;

		// switched on again: the earlier timeouts don't count.
		if( enabled && !m_sleep_mode )
			m_timeouts_in_row = 0;

		m_sleep_mode  = enabled;
		m_sleep_boost = boost;
		m_low_latency.store( enabled, std::memory_order_relaxed );

		if( layer_device_t* device = enter( ) ) {
			const VkSwapchainKHR swapchain = device->m_swapchain.load( );
			const latency_path_t have      = device->m_path.load( std::memory_order_relaxed );
			if( swapchain && have == latency_path_t::reflex )
				apply_sleep_mode( *device, swapchain );
			else if( !enabled && have == latency_path_t::anti_lag )
				turn_anti_lag_off( *device );
		}

		leave( );
	}

	bool VulkanLayer::reflex_sleep( layer_device_t& device, VkSwapchainKHR swapchain ) noexcept {
		// the driver signals the semaphore when the frame should start.
		const std::uint64_t  value = ++device.m_sleep_value;
		VkLatencySleepInfoNV info{ };
		info.sType           = VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV;
		info.signalSemaphore = device.m_semaphore;
		info.value           = value;
		if( device.m_latency_sleep( device.m_device, swapchain, &info ) != VK_SUCCESS ) {
			give_up( device, "Reflex's sleep failed" );
			return false;
		}

		VkSemaphoreWaitInfo wait{ };
		wait.sType            = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
		wait.semaphoreCount   = 1;
		wait.pSemaphores      = &device.m_semaphore;
		wait.pValues          = &value;
		const VkResult result = device.m_wait_semaphores( device.m_device, &wait, sleep_timeout_ns );
		if( result != VK_TIMEOUT ) {
			m_timeouts_in_row = 0;
			return result == VK_SUCCESS;
		}

		m_timeouts.fetch_add( 1, std::memory_order_relaxed );

		if( ++m_timeouts_in_row >= max_timeouts_in_row )
			give_up( device, "Reflex's sleep timed out" );

		return false;
	}

	bool VulkanLayer::sleep( ) noexcept {
		bool slept = false;
		if( layer_device_t* device = enter( ) ) {
			const VkSwapchainKHR swapchain = device->m_swapchain.load( );
			const latency_path_t have      = device->m_path.load( std::memory_order_relaxed );
			if( swapchain && have == latency_path_t::reflex ) {
				slept = reflex_sleep( *device, swapchain );
			}
			else if( have == latency_path_t::anti_lag ) {
				run_anti_lag( *device, VK_ANTI_LAG_STAGE_INPUT_AMD, m_frames.next( ) );
				slept = true;
			}
		}

		leave( );

		if( slept )
			m_sleeps.fetch_add( 1, std::memory_order_relaxed );

		return slept;
	}

	std::uint64_t VulkanLayer::frame_begin( ) noexcept {
		m_game_thread.store( os::current_thread_id( ), std::memory_order_relaxed );
		const std::uint64_t frame = m_frames.begin( );

		if( layer_device_t* device = enter( ) ) {
			marker( *device, frame, VK_LATENCY_MARKER_SIMULATION_START_NV );

			// the HUD's render time only while Reflex runs, whose markers are set then.
			const bool timing = m_collecting.load( std::memory_order_relaxed ) ||
			                    ( m_live_timings && m_low_latency.load( std::memory_order_relaxed ) );
			if( timing && frame % timing_interval == 0 && device->m_made_for == latency_path_t::reflex )
				read_timings( *device );
		}

		leave( );
		return frame;
	}

	void VulkanLayer::frame_end( ) noexcept {
		const std::uint64_t frame = m_frames.running( );
		if( !frame )
			return;

		// the game thread's frame is simulated; with queued rendering, it is
		// submitted on the render thread from here.
		if( layer_device_t* device = enter( ) ) {
			marker( *device, frame, VK_LATENCY_MARKER_SIMULATION_END_NV );
			marker( *device, frame, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV );
		}

		leave( );
		m_frames.end( steady_ns( ) );
	}

	std::uint64_t VulkanLayer::present_begin( std::uint32_t traced ) noexcept {
		if( !m_active.load( std::memory_order_relaxed ) )
			return 0;

		const bool          game_thread = os::current_thread_id( ) == m_game_thread.load( std::memory_order_relaxed );
		const std::uint64_t frame       = m_frames.present( game_thread, steady_ns( ) );
		t_present_sequence              = m_handoff.hand( { frame, traced } );

		if( layer_device_t* device = enter( ) ) {
			marker( *device, frame, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV );
			marker( *device, frame, VK_LATENCY_MARKER_PRESENT_START_NV );
		}

		leave( );
		return frame;
	}

	void VulkanLayer::present_end( std::uint64_t frame ) noexcept {
		t_present_sequence = 0;
		if( !frame )
			return;

		if( layer_device_t* device = enter( ) )
			marker( *device, frame, VK_LATENCY_MARKER_PRESENT_END_NV );

		leave( );
	}

	void VulkanLayer::collect_timings( bool on ) noexcept {
		if( on ) {
			m_sample_count = 0;
			m_timed_up_to  = 0;
		}

		m_collecting.store( on, std::memory_order_relaxed );
	}

	void VulkanLayer::read_timings( layer_device_t& device ) noexcept {
		const VkSwapchainKHR swapchain = device.m_swapchain.load( );
		if( !swapchain || !device.m_get_timings )
			return;

		VkLatencyTimingsFrameReportNV reports[ kept_timings ]{ };
		for( VkLatencyTimingsFrameReportNV& report : reports )
			report.sType = VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV;

		VkGetLatencyMarkerInfoNV info{ };
		info.sType       = VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV;
		info.timingCount = kept_timings;
		info.pTimings    = reports;
		device.m_get_timings( device.m_device, swapchain, &info );

		// each finished frame once.
		std::uint64_t newest = m_timed_up_to;
		for( std::uint32_t index = 0; index < std::min( info.timingCount, kept_timings ); ++index ) {
			const VkLatencyTimingsFrameReportNV& report = reports[ index ];
			const std::uint64_t                  start  = report.simStartTimeUs;
			const std::uint64_t                  end    = report.gpuRenderEndTimeUs;
			if( report.presentID <= m_timed_up_to || !start || end <= start || end - start >= max_timing_us )
				continue;

			newest = std::max( newest, report.presentID );
			keep_timing( report );
		}

		m_timed_up_to = newest;
	}

	void VulkanLayer::keep_timing( const VkLatencyTimingsFrameReportNV& report ) noexcept {
		// the HUD's render time is the summary's GPU end.
		const std::uint64_t start = report.simStartTimeUs;
		if( m_live_timings && m_live_count < live_render_times )
			m_live_render[ m_live_count++ ] = ms_from( start, report.gpuRenderEndTimeUs );

		if( !m_collecting.load( std::memory_order_relaxed ) || m_sample_count >= timing_capacity )
			return;

		const std::uint64_t ends[ timing_stages ]{ report.simEndTimeUs,           report.renderSubmitEndTimeUs,
		                                           report.presentEndTimeUs,       report.driverEndTimeUs,
		                                           report.osRenderQueueEndTimeUs, report.gpuRenderStartTimeUs,
		                                           report.gpuRenderEndTimeUs };

		timing_sample_t& sample = m_samples[ m_sample_count++ ];
		for( std::size_t stage = 0; stage < timing_stages; ++stage )
			sample.m_stage[ stage ] = ends[ stage ] >= start ? ms_from( start, ends[ stage ] ) : -1.0f;
	}

	std::size_t VulkanLayer::take_render_times( latency_reading_t* out, std::size_t max ) noexcept {
		const std::size_t count = std::min< std::size_t >( m_live_count, max );
		for( std::size_t index = 0; index < count; ++index )
			out[ index ] = { m_live_render[ index ], latency_kind_t::render };

		m_live_count = 0;
		return count;
	}

	// over the frames that have the stage; -1 when none does.
	float VulkanLayer::stage_percentile( std::size_t stage, std::size_t percent ) noexcept {
		std::size_t count = 0;
		for( std::size_t index = 0; index < m_sample_count; ++index )
			if( m_samples[ index ].m_stage[ stage ] >= 0.0f )
				m_scratch[ count++ ] = m_samples[ index ].m_stage[ stage ];

		if( !count )
			return -1.0f;

		float* const at = m_scratch + std::min( count - 1, count * percent / 100 );
		std::nth_element( m_scratch, at, m_scratch + count );

		return *at;
	}

	bool VulkanLayer::timings_summary( char* out, std::size_t size ) noexcept {
		if( !m_sample_count || !size )
			return false;

		constexpr std::size_t gpu_end{ timing_stages - 1 };
		double                median[ timing_stages ];
		for( std::size_t stage = 0; stage < timing_stages; ++stage )
			median[ stage ] = stage_percentile( stage, 50 );

		std::snprintf(
		    out, size,
		    "%zu frames; from the frame's start, p50 ms: simulation end %.3f, render submit end %.3f, present call end "
		    "%.3f, driver end %.3f, OS queue end %.3f, GPU start %.3f, GPU end %.3f; GPU end p90 %.3f p99 %.3f",
		    m_sample_count, median[ 0 ], median[ 1 ], median[ 2 ], median[ 3 ], median[ 4 ], median[ 5 ],
		    median[ gpu_end ], stage_percentile( gpu_end, 90 ), stage_percentile( gpu_end, 99 ) );

		return true;
	}

	const char* VulkanLayer::display_problem( ) const noexcept {
		if( m_boot_problem.load( std::memory_order_acquire ) || !loaded( ) )
			return "the client's Vulkan layer isn't loaded";

		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		if( !device )
			return "the game's Vulkan device isn't up yet";

		return device->m_present_wait ? nullptr : "the device has no present wait (VK_KHR_present_wait)";
	}

	void VulkanLayer::queue_display_wait( const display_wait_t& wait ) noexcept {
		if( !wait.m_device->m_wait_for_present || !m_metrics.load( std::memory_order_acquire ) )
			return;

		// full (the driver stopped showing frames): that frame has no time.
		if( !m_display_waits.push( wait ) )
			return;

		// the thread starts with the first traced present and ends once nothing is traced;
		// queued first, so a thread that is ending sees the wait or a new one takes it.
		if( !m_display_started.exchange( true ) ) {
			std::thread( [ this ] { wait_for_displays( ); } ).detach( );
			return;
		}

		std::atomic_thread_fence( std::memory_order_seq_cst );

		if( m_display_idle.load( ) )
			m_display_wake.notify_one( );
	}

	void VulkanLayer::wait_for_displays( ) noexcept {
		// the time is taken when the driver wakes this thread.
		os::raise_thread_priority( );

		display_wait_t wait{ };
		while( next_display_wait( wait ) )
			time_display( wait );
	}

	// waits for the next one; false when the thread should end.
	bool VulkanLayer::next_display_wait( display_wait_t& wait ) noexcept {
		for( ;; ) {
			if( const display_wait_t* next = m_display_waits.front( ) ) {
				wait = *next;
				m_display_waits.pop( );

				return true;
			}

			// nothing traced any more: the thread ends, unless a wait came in
			// meanwhile and no new thread took it.
			const FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
			if( !metrics || !metrics->collecting( ) ) {
				m_display_started.store( false );

				if( m_display_waits.empty( ) || m_display_started.exchange( true ) )
					return false;

				continue;
			}

			std::unique_lock lock{ m_display_mutex };
			m_display_idle.store( true );
			std::atomic_thread_fence( std::memory_order_seq_cst );

			if( m_display_waits.empty( ) )
				m_display_wake.wait_for( lock, std::chrono::milliseconds( 2 ) );

			m_display_idle.store( false );
		}
	}

	void VulkanLayer::time_display( const display_wait_t& wait ) noexcept {
		// a swapchain or device retired after this check waits for the slice
		// to end (retire_display_waits).
		m_waiting_generation.store( wait.m_generation );

		VkResult      result = VK_TIMEOUT;
		std::uint64_t waited = 0;
		while( result == VK_TIMEOUT && waited < max_display_wait_ns && m_generation.load( ) == wait.m_generation ) {
			result = wait.m_device->m_wait_for_present( wait.m_device->m_device, wait.m_swapchain, wait.m_id,
			                                            display_slice_ns );
			waited += display_slice_ns;
		}

		const Qpc::tick_t shown = Qpc::now( );
		m_waiting_generation.store( 0 );

		FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
		if( metrics && ( result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR ) ) {
			metrics->record_displayed( wait.m_traced, shown );
			m_displayed.fetch_add( 1, std::memory_order_relaxed );
		}
	}

	void VulkanLayer::retire_display_waits( ) noexcept {
		// until the display thread is out of every wait of this generation or before.
		const std::uint32_t retired = m_generation.fetch_add( 1 );
		std::uint32_t       waiting = m_waiting_generation.load( );
		while( waiting && waiting <= retired ) {
			std::this_thread::yield( );
			waiting = m_waiting_generation.load( );
		}
	}
}
