#include "vulkan_layer_device.h"

#include <algorithm>
#include <cstring>

namespace p2sr {
	using namespace vk;

	namespace {
		template < typename function_t >
		void find_function( const layer_device_t& device, function_t& function, const char* name ) noexcept {
			function = reinterpret_cast< function_t >( device.m_next( device.m_device, name ) );
		}

		bool lists_extension( const std::vector< VkExtensionProperties >& extensions, const char* name ) noexcept {
			for( const VkExtensionProperties& extension : extensions )
				if( std::strcmp( extension.extensionName, name ) == 0 )
					return true;

			return false;
		}

		bool enables_extension( const VkDeviceCreateInfo& create_info, const char* name ) noexcept {
			for( std::uint32_t index = 0; index < create_info.enabledExtensionCount; ++index ) {
				const char* const enabled = create_info.ppEnabledExtensionNames[ index ];
				if( enabled && std::strcmp( enabled, name ) == 0 )
					return true;
			}

			return false;
		}

		bool enables_feature( const VkDeviceCreateInfo& create_info, VkStructureType type ) noexcept {
			const auto* feature = find_in_chain< const VkPhysicalDeviceFlagFeature >( create_info.pNext, type );
			return feature && feature->enabled;
		}

		VkPhysicalDevicePropertiesHead read_properties( const layer_instance_t& instance, VkPhysicalDevice physical ) {
			// VkPhysicalDeviceProperties, of which only the head is read.
			alignas( 8 ) unsigned char properties[ 2048 ]{ };
			instance.m_properties( physical, properties );

			VkPhysicalDevicePropertiesHead head{ };
			std::memcpy( &head, properties, sizeof( head ) );

			return head;
		}

		std::vector< VkExtensionProperties > read_extensions( const layer_instance_t& instance,
		                                                      VkPhysicalDevice        physical ) {
			std::uint32_t count{ };
			if( !instance.m_extensions || instance.m_extensions( physical, nullptr, &count, nullptr ) != VK_SUCCESS )
				return { };

			std::vector< VkExtensionProperties > extensions( count );
			if( !count || instance.m_extensions( physical, nullptr, &count, extensions.data( ) ) < 0 )
				return { };

			// the driver may have fewer the second time.
			extensions.resize( std::min< std::size_t >( count, extensions.size( ) ) );
			return extensions;
		}

		// the two vendors' features, asked for only where the extension is there.
		void read_features( const layer_instance_t& instance, VkPhysicalDevice physical,
		                    const std::vector< VkExtensionProperties >& extensions, latency_device_t& device ) {
			const bool id_listed  = lists_extension( extensions, VK_KHR_PRESENT_ID_EXTENSION_NAME );
			const bool lag_listed = lists_extension( extensions, VK_AMD_ANTI_LAG_EXTENSION_NAME );
			if( !instance.m_features || ( !id_listed && !lag_listed ) )
				return;

			// VkPhysicalDeviceFeatures2: the head, then 55 flags; room to spare.
			struct {
				VkPhysicalDeviceFeatures2Head m_head;
				VkBool32                      m_features[ 64 ];
			} features{ };
			features.m_head.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;

			VkPhysicalDeviceFlagFeature id_feature{ };
			VkPhysicalDeviceFlagFeature lag_feature{ };
			id_feature.sType  = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
			lag_feature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD;

			void** tail = &features.m_head.pNext;
			if( id_listed ) {
				*tail = &id_feature;
				tail  = &id_feature.pNext;
			}

			if( lag_listed )
				*tail = &lag_feature;

			instance.m_features( physical, &features );
			device.m_present_id = id_listed && id_feature.enabled;
			device.m_anti_lag   = lag_listed && lag_feature.enabled;
		}

		// the path of DXVK's first adapter: the first discrete GPU, else the first.
		latency_path_t first_adapter_path( const layer_instance_t&        instance,
		                                   PFN_vkEnumeratePhysicalDevices enumerate ) {
			constexpr std::uint32_t max_devices{ 8 };
			VkPhysicalDevice        devices[ max_devices ]{ };
			std::uint32_t           count = max_devices;
			if( enumerate( instance.m_instance, &count, devices ) < 0 || !count )
				return latency_path_t::client;

			VkPhysicalDevice chosen = devices[ 0 ];
			for( std::uint32_t index = 0; index < std::min( count, max_devices ); ++index ) {
				if( read_properties( instance, devices[ index ] ).deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ) {
					chosen = devices[ index ];
					break;
				}
			}

			return choose_latency_path( read_device( instance, chosen, true ) ).m_path;
		}
	}

	VendorRequest::VendorRequest( const VkDeviceCreateInfo& renderer )
	    : m_info{ renderer }, m_extensions( renderer.ppEnabledExtensionNames,
	                                        renderer.ppEnabledExtensionNames + renderer.enabledExtensionCount ) {
	}

	void VendorRequest::enable( const char* name ) {
		if( !enables_extension( m_info, name ) )
			m_extensions.push_back( name );
	}

	void VendorRequest::add( latency_path_t path ) {
		VkStructureType feature = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD;
		if( path == latency_path_t::reflex ) {
			feature = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
			enable( VK_NV_LOW_LATENCY_2_EXTENSION_NAME );
			enable( VK_KHR_PRESENT_ID_EXTENSION_NAME );
		}
		else
			enable( VK_AMD_ANTI_LAG_EXTENSION_NAME );

		m_info.enabledExtensionCount   = static_cast< std::uint32_t >( m_extensions.size( ) );
		m_info.ppEnabledExtensionNames = m_extensions.data( );

		// the renderer's own feature structure is switched on in place (DXVK asks for
		// every feature its device has); a missing one goes in front of the chain.
		m_existing = find_in_chain< VkPhysicalDeviceFlagFeature >( m_info.pNext, feature );
		if( m_existing ) {
			m_existing_was      = m_existing->enabled;
			m_existing->enabled = VK_TRUE;

			return;
		}

		m_added      = { feature, const_cast< void* >( m_info.pNext ), VK_TRUE };
		m_info.pNext = &m_added;
	}

	void VendorRequest::restore( ) noexcept {
		if( m_existing )
			m_existing->enabled = m_existing_was;
	}

	void fill_instance( layer_instance_t& own, VkInstance instance, PFN_vkGetInstanceProcAddr next ) noexcept {
		own.m_instance   = instance;
		own.m_next       = next;
		own.m_destroy    = next_function< PFN_vkDestroyInstance >( next, instance, "vkDestroyInstance" );
		own.m_extensions = next_function< PFN_vkEnumerateDeviceExtensionProperties >(
		    next, instance, "vkEnumerateDeviceExtensionProperties" );
		own.m_properties = next_function< PFN_vkGetPhysicalDeviceProperties >( next, instance,
		                                                                       "vkGetPhysicalDeviceProperties" );
		own.m_features   = next_function< PFN_vkGetPhysicalDeviceFeatures2 >( next, instance,
		                                                                      "vkGetPhysicalDeviceFeatures2" );
	}

	void start_device( layer_device_t& own, VkDevice device, PFN_vkGetDeviceProcAddr next ) noexcept {
		own.m_device = device;
		own.m_next   = next;
		find_function( own, own.m_destroy, "vkDestroyDevice" );
		find_function( own, own.m_create_swapchain, "vkCreateSwapchainKHR" );
		find_function( own, own.m_destroy_swapchain, "vkDestroySwapchainKHR" );
		find_function( own, own.m_submit, "vkQueueSubmit2" );
		find_function( own, own.m_present, "vkQueuePresentKHR" );
		find_function( own, own.m_wait_for_present, "vkWaitForPresentKHR" );
		find_function( own, own.m_destroy_semaphore, "vkDestroySemaphore" );
		find_function( own, own.m_wait_semaphores, "vkWaitSemaphores" );
		find_function( own, own.m_set_sleep_mode, "vkSetLatencySleepModeNV" );
		find_function( own, own.m_latency_sleep, "vkLatencySleepNV" );
		find_function( own, own.m_set_marker, "vkSetLatencyMarkerNV" );
		find_function( own, own.m_get_timings, "vkGetLatencyTimingsNV" );
		find_function( own, own.m_anti_lag, "vkAntiLagUpdateAMD" );

		// what an earlier device left in the slot.
		own.m_semaphore   = 0;
		own.m_sleep_value = 0;
		own.m_last_id.store( 0, std::memory_order_relaxed );
		own.m_last_frame      = 0;
		own.m_frame_submitted = false;
		own.m_done            = { };
		own.m_drawn           = { };
		own.m_copied          = false;
		own.m_swapchain.store( 0, std::memory_order_relaxed );
		own.m_modes.store( 0, std::memory_order_relaxed );
		own.m_base_mode.store( -1, std::memory_order_relaxed );
		own.m_last_mode.store( -1, std::memory_order_relaxed );

		for( std::size_t index = 0; index < layer_device_t::id_slots; ++index ) {
			own.m_dxvk_ids[ index ].store( 0, std::memory_order_relaxed );
			own.m_own_ids[ index ].store( 0, std::memory_order_relaxed );
		}
	}

	latency_device_t read_device( const layer_instance_t& instance, VkPhysicalDevice physical, bool timeline ) {
		latency_device_t device{ };
		device.m_timeline = timeline;
		if( instance.m_properties )
			device.m_vendor = read_properties( instance, physical ).vendorID;

		const std::vector< VkExtensionProperties > extensions = read_extensions( instance, physical );
		device.m_low_latency2                                 = lists_extension( extensions, VK_NV_LOW_LATENCY_2_EXTENSION_NAME );
		read_features( instance, physical, extensions, device );

		return device;
	}

	bool enables_timeline( const VkDeviceCreateInfo& create_info ) noexcept {
		const auto* vulkan12 = find_in_chain< const VkPhysicalDeviceVulkan12FeaturesHead >(
		    create_info.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES );

		return ( vulkan12 && vulkan12->timelineSemaphore ) ||
		       enables_feature( create_info, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES );
	}

	bool waits_for_presents( const VkDeviceCreateInfo& made ) noexcept {
		// DXVK turns both on where the driver has them (it waits for its own FIFO presents).
		const bool ids = enables_extension( made, VK_KHR_PRESENT_ID_EXTENSION_NAME ) &&
		                 enables_feature( made, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR );

		return ids && enables_extension( made, VK_KHR_PRESENT_WAIT_EXTENSION_NAME ) &&
		       enables_feature( made, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR );
	}

	latency_choice_t ready_path( layer_device_t& own, latency_choice_t choice ) noexcept {
		if( choice.m_path == latency_path_t::anti_lag && !own.m_anti_lag )
			return { latency_path_t::client, "the AMD driver lacks vkAntiLagUpdateAMD" };

		if( choice.m_path != latency_path_t::reflex )
			return choice;

		PFN_vkCreateSemaphore create_semaphore{ };
		find_function( own, create_semaphore, "vkCreateSemaphore" );
		const bool semaphores = create_semaphore && own.m_destroy_semaphore && own.m_wait_semaphores;
		if( !semaphores || !own.m_set_sleep_mode || !own.m_latency_sleep || !own.m_set_marker )
			return { latency_path_t::client, "the NVIDIA driver lacks a Reflex function" };

		// Reflex's sleep signals a timeline semaphore of the layer's own.
		VkSemaphoreTypeCreateInfo timeline{ };
		timeline.sType         = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
		timeline.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;

		VkSemaphoreCreateInfo semaphore{ };
		semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		semaphore.pNext = &timeline;
		if( create_semaphore( own.m_device, &semaphore, nullptr, &own.m_semaphore ) != VK_SUCCESS )
			return { latency_path_t::client, "Reflex's semaphore couldn't be made" };

		return choice;
	}

	latency_path_t probe_path( PFN_vkGetInstanceProcAddr loader ) {
		const auto create = loader ? next_function< PFN_vkCreateInstance >( loader, nullptr, "vkCreateInstance" )
		                           : nullptr;
		if( !create )
			return latency_path_t::client;

		VkApplicationInfo application{ };
		application.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		application.pApplicationName   = "p2sr";
		application.applicationVersion = 1;
		application.pEngineName        = "p2sr";
		application.engineVersion      = 1;
		application.apiVersion         = VK_API_VERSION_1_3;  // as DXVK asks for

		VkInstanceCreateInfo info{ };
		info.sType            = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		info.pApplicationInfo = &application;

		VkInstance instance{ };
		if( create( &info, nullptr, &instance ) != VK_SUCCESS || !instance )
			return latency_path_t::client;

		layer_instance_t functions;
		fill_instance( functions, instance, loader );
		const auto enumerate = next_function< PFN_vkEnumeratePhysicalDevices >( loader, instance,
		                                                                        "vkEnumeratePhysicalDevices" );

		latency_path_t found = latency_path_t::client;
		if( enumerate && functions.m_properties )
			found = first_adapter_path( functions, enumerate );

		if( functions.m_destroy )
			functions.m_destroy( instance, nullptr );

		return found;
	}
}
