#pragma once

#include "frame_ends.h"
#include "latency_vendor.h"
#include "vulkan/vulkan_api.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// what the client's Vulkan layer keeps per Vulkan instance and device, and what it finds
// out about a device. for the vulkan_layer*.cpp files only.
namespace p2sr {
	struct layer_instance_t {
		std::atomic< const void* >    m_key{ };
		vk::VkInstance                m_instance{ };
		vk::PFN_vkGetInstanceProcAddr m_next{ };
		vk::PFN_vkGetDeviceProcAddr   m_next_device{ };  // the loader's, when the layer sits under the renderer
		vk::PFN_vkDestroyInstance     m_destroy{ };

		vk::PFN_vkEnumerateDeviceExtensionProperties m_extensions{ };
		vk::PFN_vkGetPhysicalDeviceProperties        m_properties{ };
		vk::PFN_vkGetPhysicalDeviceFeatures2         m_features{ };
	};

	struct layer_device_t {
		static constexpr std::size_t id_slots{ 128 };

		std::atomic< const void* >      m_key{ };
		vk::VkDevice                    m_device{ };
		vk::PFN_vkGetDeviceProcAddr     m_next{ };
		vk::PFN_vkDestroyDevice         m_destroy{ };
		vk::PFN_vkCreateSwapchainKHR    m_create_swapchain{ };
		vk::PFN_vkDestroySwapchainKHR   m_destroy_swapchain{ };
		vk::PFN_vkQueueSubmit2          m_submit{ };
		vk::PFN_vkQueuePresentKHR       m_present{ };
		vk::PFN_vkWaitForPresentKHR     m_wait_for_present{ };
		vk::PFN_vkDestroySemaphore      m_destroy_semaphore{ };
		vk::PFN_vkWaitSemaphores        m_wait_semaphores{ };
		vk::PFN_vkSetLatencySleepModeNV m_set_sleep_mode{ };
		vk::PFN_vkLatencySleepNV        m_latency_sleep{ };
		vk::PFN_vkSetLatencyMarkerNV    m_set_marker{ };
		vk::PFN_vkGetLatencyTimingsNV   m_get_timings{ };
		vk::PFN_vkAntiLagUpdateAMD      m_anti_lag{ };

		// the path the device was made for. it never changes, so the Presents keep their
		// ids and hand-offs when a call gives up.
		latency_path_t m_made_for{ };
		latency_path_t m_offers{ };        // what its GPU has, made for it or not (the setting's list)
		bool           m_present_wait{ };  // present ids and vkWaitForPresentKHR on

		std::atomic< std::uint8_t >       m_modes{ };         // the swapchain's present modes, a bit each
		std::atomic< std::int32_t >       m_base_mode{ -1 };  // the swapchain's own
		std::atomic< std::int32_t >       m_last_mode{ -1 };  // the last present's
		std::atomic< latency_path_t >     m_path{ };
		std::atomic< const char* >        m_why{ "" };
		vk::VkSemaphore                   m_semaphore{ };
		std::uint64_t                     m_sleep_value{ };  // game thread
		std::atomic< vk::VkSwapchainKHR > m_swapchain{ };
		std::atomic< std::uint64_t >      m_last_id{ };  // written by DXVK's presenting thread

		// DXVK's presenting thread only, which submits all of the game's work too: the frame it last presented, whether
		// something of the next one was submitted, and what the GPU signals after the last submission, and after the last
		// one that drew the frame. the ones after that only copy it to the screen's picture and end it.
		std::uint64_t   m_last_frame{ };
		bool            m_frame_submitted{ };
		gpu_signal_t    m_done{ };
		gpu_signal_t    m_drawn{ };
		bool            m_copied{ };
		std::int64_t    m_submitted_ns{ };

		// DXVK's present ids and the ones the layer gave the same Presents, for its
		// vkWaitForPresentKHR: a slot per id, DXVK's written last.
		std::array< std::atomic< std::uint64_t >, id_slots > m_dxvk_ids{ };
		std::array< std::atomic< std::uint64_t >, id_slots > m_own_ids{ };
	};

	constexpr std::uint8_t present_mode_bit( vk::VkPresentModeKHR mode ) noexcept {
		return mode >= 0 && mode < 8 ? static_cast< std::uint8_t >( 1u << mode ) : 0;
	}

	// the first structure of type in a pNext chain, null when there is none. the caller
	// says whether it will write to it.
	template < typename structure_t >
	structure_t* find_in_chain( const void* chain, vk::VkStructureType type ) noexcept {
		for( auto* item = static_cast< const vk::VkBaseInStructure* >( chain ); item; item = item->pNext )
			if( item->sType == type )
				return reinterpret_cast< structure_t* >( const_cast< vk::VkBaseInStructure* >( item ) );

		return nullptr;
	}

	template < typename function_t >
	function_t next_function( vk::PFN_vkGetInstanceProcAddr next, vk::VkInstance instance, const char* name ) noexcept {
		return reinterpret_cast< function_t >( next( instance, name ) );
	}

	// the renderer's device creation with a vendor path's extensions and feature turned on.
	class VendorRequest {
	public:
		explicit VendorRequest( const vk::VkDeviceCreateInfo& renderer );

		void add( latency_path_t path );

		// the renderer's own structure as it was.
		void restore( ) noexcept;

		const vk::VkDeviceCreateInfo& info( ) const noexcept {
			return m_info;
		}

	private:
		void enable( const char* name );

		vk::VkDeviceCreateInfo           m_info;
		std::vector< const char* >       m_extensions;
		vk::VkPhysicalDeviceFlagFeature  m_added{ };
		vk::VkPhysicalDeviceFlagFeature* m_existing{ };
		vk::VkBool32                     m_existing_was{ };
	};

	// the instance and its functions, from the next layer; everything but its key.
	void fill_instance( layer_instance_t& own, vk::VkInstance instance, vk::PFN_vkGetInstanceProcAddr next ) noexcept;

	// a slot as a new device starts, but for its key: the next layer's functions, no
	// swapchain and no present ids yet.
	void start_device( layer_device_t& own, vk::VkDevice device, vk::PFN_vkGetDeviceProcAddr next ) noexcept;

	// the sequence (PresentHandoff) of the D3D9 Present this thread is inside, 0 outside one.
	std::uint64_t presenting_sequence( ) noexcept;

	// what the physical device allows; timeline: whether the device gets timeline semaphores.
	latency_device_t read_device( const layer_instance_t& instance, vk::VkPhysicalDevice physical, bool timeline );

	// whether the renderer turns timeline semaphores on (DXVK always does).
	bool enables_timeline( const vk::VkDeviceCreateInfo& create_info ) noexcept;

	// whether the device gets what the display times need: present ids and their wait.
	bool waits_for_presents( const vk::VkDeviceCreateInfo& made ) noexcept;

	// the chosen path when the driver has what it runs on, or the client's and why.
	latency_choice_t ready_path( layer_device_t& own, latency_choice_t choice ) noexcept;

	// the vendor path of the GPU DXVK picks, through an instance of the client's own.
	// loader may be null.
	latency_path_t probe_path( vk::PFN_vkGetInstanceProcAddr loader );
}
