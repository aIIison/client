#pragma once

#include "spsc_ring.h"

#include <atomic>
#include <cstdint>

namespace p2sr {
	// which way Low latency holds frames back on this GPU (#1177): a vendor's
	// own path through the client's Vulkan layer (platform/vulkan_layer.h),
	// or the client's pacing (fixes/latency_pacer.h) on every other GPU.
	enum class latency_path_t : std::uint8_t {
		client,    // the client's pacing
		reflex,    // NVIDIA Reflex: VK_NV_low_latency2
		anti_lag,  // AMD Anti-Lag 2: VK_AMD_anti_lag
	};

	const char* latency_path_name( latency_path_t path ) noexcept;

	// the Low latency mode setting's stored ids (client, reflex, anti_lag);
	// an unknown id is the client's pacing.
	const char*    latency_path_id( latency_path_t path ) noexcept;
	latency_path_t latency_path_from_id( const char* id ) noexcept;

	// the PCI vendor ids Vulkan reports.
	constexpr std::uint32_t vendor_nvidia{ 0x10de };
	constexpr std::uint32_t vendor_amd{ 0x1002 };
	constexpr std::uint32_t vendor_intel{ 0x8086 };

	// what the game's Vulkan device can do, read in the layer at vkCreateDevice.
	struct latency_device_t {
		std::uint32_t m_vendor{ };
		bool          m_low_latency2{ };  // VK_NV_low_latency2
		bool          m_present_id{ };    // VK_KHR_present_id and its feature
		bool          m_timeline{ };      // timeline semaphores, enabled by the game's renderer
		bool          m_anti_lag{ };      // VK_AMD_anti_lag and its feature
	};

	// the path for a device, and why it is the client's when it is: a fixed
	// string, empty for a vendor path.
	struct latency_choice_t {
		latency_path_t m_path{ };
		const char*    m_why{ "" };
	};

	// Reflex where the driver has VK_NV_low_latency2 with present ids and the
	// device has timeline semaphores (its sleep signals one); else Anti-Lag 2
	// where the driver has VK_AMD_anti_lag; else the client's pacing, with
	// the reason for the GPU's vendor. Intel has no Vulkan low-latency
	// extension (XeLL is D3D12 only), so Intel GPUs always get the pacing.
	latency_choice_t choose_latency_path( const latency_device_t& device ) noexcept;

	// the present id a Present carries (VkPresentIdKHR), strictly above the
	// last one as Vulkan requires: a frame's own id spaced frame_id_stride
	// apart, so the Presents without a frame (a load's) take the ids between
	// two frames'. a frame whose id isn't above the last one any more (more
	// than a stride of loading Presents) takes the next free id, and its
	// markers simply don't match it.
	constexpr std::uint64_t frame_id_stride{ 1024 };

	constexpr std::uint64_t frame_present_id( std::uint64_t frame ) noexcept {
		return frame * frame_id_stride;
	}

	std::uint64_t next_present_id( std::uint64_t last, std::uint64_t frame ) noexcept;

	// which game frame each Present of the game's device shows (#1177), so the
	// Reflex markers of one frame and its Present carry one id.
	// - the game thread starts a frame (begin) and ends it at CEngine::Frame's
	//   tail (end);
	// - a Present on the game thread (queued rendering off, a load) shows the
	//   frame that is running, once;
	// - a Present on the render thread (mat_queue_mode 2) shows the oldest
	//   frame that ended and has no Present yet. frames hand over in order
	//   through a lock-free ring, and a frame that never got a Present
	//   expires after stale_ns, so the pairing heals by itself.
	// begin and end on the game thread, present on the presenting thread.
	class LatencyFrames {
	public:
		static constexpr std::int64_t stale_ns{ 100'000'000 };

		// a frame starts; its id, counted from 1.
		std::uint64_t begin( ) noexcept;

		// the running frame ended at now (steady clock, ns).
		void end( std::int64_t now ) noexcept;

		// the frame a Present at now shows; 0 for none.
		std::uint64_t present( bool game_thread, std::int64_t now ) noexcept;

		// the frame begin( ) gives next.
		std::uint64_t next( ) const noexcept {
			return m_last + 1;
		}

		// the frame between begin( ) and end( ); 0 for none.
		std::uint64_t running( ) const noexcept {
			return m_running;
		}

	private:
		struct ended_t {
			std::uint64_t m_frame;
			std::int64_t  m_ended;
		};

		std::uint64_t           m_last{ };
		std::uint64_t           m_running{ };
		bool                    m_running_presented{ };
		SpscRing< ended_t, 16 > m_ended;
	};

	// which game frame each vkQueuePresentKHR shows (#1177). DXVK presents a
	// D3D9 Present on its own thread later, in order, at most once (none when
	// it couldn't take a swapchain image, which always recreates the
	// swapchain before the next one is shown). so each D3D9 Present hands its
	// frame over in a ring and each vkQueuePresentKHR takes the oldest; a
	// swapchain created inside the D3D9 Present with sequence n drops the
	// older ones (resync), as everything before it was shown or never will be.
	// each hand-off carries two numbers: the vendor path's frame and the
	// frame trace's (core/frame_metrics.h, #1176), 0 for none.
	// hand on the presenting thread, take on DXVK's.
	struct handed_frames_t {
		std::uint64_t m_frame{ };
		std::uint32_t m_traced{ };
	};

	class PresentHandoff {
	public:
		// a D3D9 Present of these frames starts; its sequence number.
		std::uint64_t hand( handed_frames_t frames ) noexcept;

		// a swapchain was created inside the D3D9 Present with this sequence
		// (or outside any with the next one): older hand-offs are stale.
		void resync( std::uint64_t first_valid ) noexcept;

		// the sequence the next hand( ) gets.
		std::uint64_t next_sequence( ) const noexcept {
			return m_handed.load( std::memory_order_relaxed ) + 1;
		}

		// the frames a vkQueuePresentKHR shows; zeros for none.
		handed_frames_t take( ) noexcept;

	private:
		struct handed_t {
			std::uint64_t   m_sequence;
			handed_frames_t m_frames;
		};

		std::atomic< std::uint64_t > m_handed{ };
		std::atomic< std::uint64_t > m_first_valid{ };
		SpscRing< handed_t, 64 >     m_ring;
	};
}
