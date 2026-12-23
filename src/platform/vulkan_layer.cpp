#include "vulkan_layer.h"

#include "frame_metrics.h"
#include "hook.h"
#include "image.h"
#include "os.h"
#include "precise_wait.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace p2sr {
	using namespace vk;

	struct layer_instance_t {
		std::atomic< const void* > m_key{ };
		VkInstance                 m_instance{ };
		PFN_vkGetInstanceProcAddr  m_next{ };
		PFN_vkGetDeviceProcAddr    m_next_device{ };  // the loader's, when the layer sits under the renderer
		PFN_vkDestroyInstance      m_destroy{ };
		PFN_vkEnumerateDeviceExtensionProperties m_extensions{ };
		PFN_vkGetPhysicalDeviceProperties        m_properties{ };
		PFN_vkGetPhysicalDeviceFeatures2         m_features{ };
	};

	struct layer_device_t {
		// DXVK's present ids and the ones the layer gave the same Presents,
		// for its vkWaitForPresentKHR: a slot per id, the id last.
		static constexpr std::size_t id_slots{ 128 };

		std::atomic< const void* >  m_key{ };
		VkDevice                    m_device{ };
		PFN_vkGetDeviceProcAddr     m_next{ };
		PFN_vkDestroyDevice         m_destroy{ };
		PFN_vkCreateSwapchainKHR    m_create_swapchain{ };
		PFN_vkDestroySwapchainKHR   m_destroy_swapchain{ };
		PFN_vkQueuePresentKHR       m_present{ };
		PFN_vkWaitForPresentKHR     m_wait_for_present{ };
		PFN_vkDestroySemaphore      m_destroy_semaphore{ };
		PFN_vkWaitSemaphores        m_wait_semaphores{ };
		PFN_vkSetLatencySleepModeNV m_set_sleep_mode{ };
		PFN_vkLatencySleepNV        m_latency_sleep{ };
		PFN_vkSetLatencyMarkerNV    m_set_marker{ };
		PFN_vkGetLatencyTimingsNV   m_get_timings{ };
		PFN_vkAntiLagUpdateAMD      m_anti_lag{ };

		// the path the device was made for; it never changes, so the
		// Presents keep their ids and hand-offs when a call gives up. the
		// vendor path its GPU has, made for it or not (the setting's list).
		latency_path_t                m_made_for{ };
		latency_path_t                m_offers{ };
		bool                          m_present_wait{ };  // present ids and vkWaitForPresentKHR on
		std::atomic< std::uint8_t >   m_modes{ };         // the swapchain's present modes, a bit each
		std::atomic< std::int32_t >   m_base_mode{ -1 };  // the swapchain's own
		std::atomic< std::int32_t >   m_last_mode{ -1 };  // the last present's
		std::atomic< latency_path_t > m_path{ };
		std::atomic< const char* >    m_why{ "" };
		VkSemaphore                   m_semaphore{ };
		std::uint64_t                 m_sleep_value{ };  // game thread
		std::atomic< VkSwapchainKHR > m_swapchain{ };
		std::atomic< std::uint64_t >  m_last_id{ };  // written by DXVK's presenting thread
		std::array< std::atomic< std::uint64_t >, id_slots > m_dxvk_ids{ };
		std::array< std::atomic< std::uint64_t >, id_slots > m_own_ids{ };
	};

	namespace {
		// DXVK makes one instance and one device per D3D9 device; a few spare.
		constexpr std::size_t max_instances{ 8 };
		constexpr std::size_t max_devices{ 8 };

		// the longest the game thread waits for the driver's sleep: Low
		// latency's pacing never holds a frame longer either.
		constexpr std::uint64_t sleep_timeout_ns{ 100'000'000 };

		// sleeps in a row that time out before Reflex is given up.
		constexpr std::int32_t max_timeouts_in_row{ 3 };

		// the display thread waits for a present in slices, so a swapchain
		// going away waits for it at most one slice; a present not shown
		// within max_display_wait_ns is given up.
		constexpr std::uint64_t display_slice_ns{ 5'000'000 };
		constexpr std::uint64_t max_display_wait_ns{ 200'000'000 };

		constexpr std::uint8_t mode_bit( VkPresentModeKHR mode ) noexcept {
			return mode >= 0 && mode < 8 ? static_cast< std::uint8_t >( 1u << mode ) : 0;
		}

		std::array< layer_instance_t, max_instances > g_instances;
		std::array< layer_device_t, max_devices >     g_devices;
		VulkanLayer                                   g_layer;

		// when the layer sits straight under the renderer (place_under): the
		// renderer's import of GetProcAddress, and the loader's
		// vkGetInstanceProcAddr it found, which the layer calls next.
		VmtHook                                  g_lookup;
		std::atomic< PFN_vkGetInstanceProcAddr > g_loader{ };

		// the sequence of the D3D9 Present this thread is inside, 0 outside one.
		thread_local std::uint64_t t_present_sequence{ };

		// the loader's dispatch key: the first pointer of a dispatchable handle.
		const void* dispatch_key( const void* handle ) noexcept {
			return handle ? *static_cast< const void* const* >( handle ) : nullptr;
		}

		std::int64_t steady_ns( ) noexcept {
			return std::chrono::duration_cast< os::wait_duration_t >( os::wait_clock_t::now( ).time_since_epoch( ) )
			    .count( );
		}

		// the first structure of type in a pNext chain.
		const VkBaseInStructure* find_in_chain( const void* chain, VkStructureType type ) noexcept {
			for( auto* item = static_cast< const VkBaseInStructure* >( chain ); item; item = item->pNext ) {
				if( item->sType == type )
					return item;
			}

			return nullptr;
		}

		template < typename function_t >
		function_t next_function( PFN_vkGetInstanceProcAddr next, VkInstance instance, const char* name ) noexcept {
			return reinterpret_cast< function_t >( next( instance, name ) );
		}

		template < typename function_t >
		function_t device_function( const layer_device_t& device, const char* name ) noexcept {
			return reinterpret_cast< function_t >( device.m_next( device.m_device, name ) );
		}

		layer_instance_t* find_instance( const void* handle ) noexcept {
			const void* key = dispatch_key( handle );

			for( layer_instance_t& instance : g_instances ) {
				if( key && instance.m_key.load( std::memory_order_acquire ) == key )
					return &instance;
			}

			return nullptr;
		}

		layer_device_t* find_device( const void* handle ) noexcept {
			const void* key = dispatch_key( handle );

			for( layer_device_t& device : g_devices ) {
				if( key && device.m_key.load( std::memory_order_acquire ) == key )
					return &device;
			}

			return nullptr;
		}

		bool has_extension( const std::vector< VkExtensionProperties >& extensions, const char* name ) noexcept {
			for( const VkExtensionProperties& extension : extensions ) {
				if( std::strcmp( extension.extensionName, name ) == 0 )
					return true;
			}

			return false;
		}

		bool enables_extension( const VkDeviceCreateInfo& create_info, const char* name ) noexcept {
			for( std::uint32_t index = 0; index < create_info.enabledExtensionCount; ++index ) {
				if( create_info.ppEnabledExtensionNames[ index ] &&
				    std::strcmp( create_info.ppEnabledExtensionNames[ index ], name ) == 0 )
					return true;
			}

			return false;
		}

		// whether the renderer turns timeline semaphores on (DXVK always does).
		bool enables_timeline( const VkDeviceCreateInfo& create_info ) noexcept {
			if( const auto* vulkan12 = reinterpret_cast< const VkPhysicalDeviceVulkan12FeaturesHead* >(
			        find_in_chain( create_info.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES ) );
			    vulkan12 && vulkan12->timelineSemaphore )
				return true;

			const auto* timeline = reinterpret_cast< const VkPhysicalDeviceFlagFeature* >(
			    find_in_chain( create_info.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES ) );

			return timeline && timeline->enabled;
		}

		// what the physical device allows, through the functions of an
		// instance (the layer's, or the probe's own); timeline: whether the
		// device gets timeline semaphores.
		latency_device_t read_device( const layer_instance_t& instance, VkPhysicalDevice physical, bool timeline ) {
			latency_device_t device{ };

			if( instance.m_properties ) {
				// VkPhysicalDeviceProperties, of which only the head is read.
				alignas( 8 ) unsigned char properties[ 2048 ]{ };
				instance.m_properties( physical, properties );
				device.m_vendor = reinterpret_cast< const VkPhysicalDevicePropertiesHead* >( properties )->vendorID;
			}

			std::vector< VkExtensionProperties > extensions;
			std::uint32_t                        count{ };
			if( instance.m_extensions && instance.m_extensions( physical, nullptr, &count, nullptr ) == VK_SUCCESS &&
			    count ) {
				extensions.resize( count );

				if( instance.m_extensions( physical, nullptr, &count, extensions.data( ) ) < 0 )
					extensions.clear( );

				extensions.resize( count < extensions.size( ) ? count : extensions.size( ) );
			}

			// the features, asked for only where the extension is there.
			VkPhysicalDeviceFlagFeature present_id{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, nullptr,
			                                        VK_FALSE };
			VkPhysicalDeviceFlagFeature anti_lag{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD, nullptr,
			                                      VK_FALSE };
			const bool                  has_present_id = has_extension( extensions, khr_present_id_name );

			const bool has_anti_lag = has_extension( extensions, amd_anti_lag_name );
			if( instance.m_features && ( has_present_id || has_anti_lag ) ) {
				// VkPhysicalDeviceFeatures2: the head, then 55 flags; room to spare.
				struct {
					VkPhysicalDeviceFeatures2Head m_head;
					VkBool32                      m_features[ 64 ];
				} features{ { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, nullptr }, {} };
				void** tail = &features.m_head.pNext;

				if( has_present_id ) {
					*tail = &present_id;
					tail  = &present_id.pNext;
				}

				if( has_anti_lag )
					*tail = &anti_lag;

				instance.m_features( physical, &features );
			}

			device.m_low_latency2 = has_extension( extensions, nv_low_latency2_name );
			device.m_present_id   = has_present_id && present_id.enabled;
			device.m_timeline     = timeline;
			device.m_anti_lag     = has_anti_lag && anti_lag.enabled;

			return device;
		}

		// the path of DXVK's first adapter: the first discrete GPU, else the first.
		latency_path_t first_adapter_path( const layer_instance_t& functions, VkInstance instance,
		                                   PFN_vkEnumeratePhysicalDevices enumerate ) {
			VkPhysicalDevice devices[ 8 ]{ };
			std::uint32_t    count = 8;
			if( enumerate( instance, &count, devices ) < 0 || !count )
				return latency_path_t::client;

			VkPhysicalDevice chosen = devices[ 0 ];

			for( std::uint32_t index = 0; index < count && index < 8; ++index ) {
				alignas( 8 ) unsigned char properties[ 2048 ]{ };
				functions.m_properties( devices[ index ], properties );

				if( reinterpret_cast< const VkPhysicalDevicePropertiesHead* >( properties )->deviceType == 2 ) {
					chosen = devices[ index ];
					break;
				}
			}

			return choose_latency_path( read_device( functions, chosen, true ) ).m_path;
		}

		// the renderer's device creation with a vendor path's extensions and
		// feature turned on.
		struct vendor_request_t {
			explicit vendor_request_t( const VkDeviceCreateInfo& renderer )
			    : m_info{ renderer },
			      m_extensions( renderer.ppEnabledExtensionNames,
			                    renderer.ppEnabledExtensionNames + renderer.enabledExtensionCount ) {
			}

			void add( latency_path_t path ) {
				if( path == latency_path_t::reflex ) {
					enable( nv_low_latency2_name );
					enable( khr_present_id_name );
				}
				else {
					enable( amd_anti_lag_name );
				}

				// the renderer's own feature structure is switched on in place
				// (DXVK asks for every feature its device has, so on NVIDIA it
				// already asks for present ids); a missing one goes in front of
				// the chain.
				const VkStructureType feature = path == latency_path_t::reflex
				                                    ? VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR
				                                    : VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD;
				m_existing                    = reinterpret_cast< VkPhysicalDeviceFlagFeature* >(
                    const_cast< VkBaseInStructure* >( find_in_chain( m_info.pNext, feature ) ) );
				if( m_existing ) {
					m_existing_was      = m_existing->enabled;
					m_existing->enabled = VK_TRUE;
				}
				else {
					m_added      = { feature, const_cast< void* >( m_info.pNext ), VK_TRUE };
					m_info.pNext = &m_added;
				}

				m_info.enabledExtensionCount   = static_cast< std::uint32_t >( m_extensions.size( ) );
				m_info.ppEnabledExtensionNames = m_extensions.data( );
			}

			// the renderer's own structure as it was.
			void restore( ) noexcept {
				if( m_existing )
					m_existing->enabled = m_existing_was;
			}

			VkDeviceCreateInfo m_info;

		private:
			void enable( const char* name ) {
				if( !enables_extension( m_info, name ) )
					m_extensions.push_back( name );
			}

			std::vector< const char* >   m_extensions;
			VkPhysicalDeviceFlagFeature  m_added{ };
			VkPhysicalDeviceFlagFeature* m_existing{ };
			VkBool32                     m_existing_was{ };
		};

		// null when every slot is taken; call under the layer's mutex.
		layer_device_t* free_device_slot( ) noexcept {
			for( layer_device_t& slot : g_devices ) {
				if( !slot.m_key.load( std::memory_order_relaxed ) )
					return &slot;
			}

			return nullptr;
		}

		// a slot as a new device starts: the next layer's functions, no
		// swapchain and no present ids yet.
		void start_device( layer_device_t& own, VkDevice device, PFN_vkGetDeviceProcAddr next ) noexcept {
			own.m_device            = device;
			own.m_next              = next;
			own.m_destroy           = device_function< PFN_vkDestroyDevice >( own, "vkDestroyDevice" );
			own.m_create_swapchain  = device_function< PFN_vkCreateSwapchainKHR >( own, "vkCreateSwapchainKHR" );
			own.m_destroy_swapchain = device_function< PFN_vkDestroySwapchainKHR >( own, "vkDestroySwapchainKHR" );
			own.m_present           = device_function< PFN_vkQueuePresentKHR >( own, "vkQueuePresentKHR" );
			own.m_wait_for_present  = device_function< PFN_vkWaitForPresentKHR >( own, "vkWaitForPresentKHR" );
			own.m_destroy_semaphore = device_function< PFN_vkDestroySemaphore >( own, "vkDestroySemaphore" );
			own.m_wait_semaphores   = device_function< PFN_vkWaitSemaphores >( own, "vkWaitSemaphores" );
			own.m_set_sleep_mode    = device_function< PFN_vkSetLatencySleepModeNV >( own, "vkSetLatencySleepModeNV" );
			own.m_latency_sleep     = device_function< PFN_vkLatencySleepNV >( own, "vkLatencySleepNV" );
			own.m_set_marker        = device_function< PFN_vkSetLatencyMarkerNV >( own, "vkSetLatencyMarkerNV" );
			own.m_get_timings       = device_function< PFN_vkGetLatencyTimingsNV >( own, "vkGetLatencyTimingsNV" );
			own.m_anti_lag          = device_function< PFN_vkAntiLagUpdateAMD >( own, "vkAntiLagUpdateAMD" );
			own.m_semaphore         = 0;
			own.m_sleep_value       = 0;
			own.m_last_id.store( 0, std::memory_order_relaxed );
			own.m_swapchain.store( 0, std::memory_order_relaxed );

			for( std::size_t index = 0; index < layer_device_t::id_slots; ++index ) {
				own.m_dxvk_ids[ index ].store( 0, std::memory_order_relaxed );
				own.m_own_ids[ index ].store( 0, std::memory_order_relaxed );
			}
		}

		// the chosen path when the driver has what it runs on, or the client's
		// and why. Reflex's sleep signals a timeline semaphore of the layer's own.
		latency_choice_t ready_path( layer_device_t& own, latency_choice_t choice ) noexcept {
			if( choice.m_path == latency_path_t::reflex ) {
				const auto create_semaphore = device_function< PFN_vkCreateSemaphore >( own, "vkCreateSemaphore" );
				VkSemaphoreTypeCreateInfo timeline{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr,
				                                    VK_SEMAPHORE_TYPE_TIMELINE, 0 };
				VkSemaphoreCreateInfo     semaphore{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &timeline, 0 };

				if( !own.m_set_sleep_mode || !own.m_latency_sleep || !own.m_set_marker || !own.m_wait_semaphores ||
				    !own.m_destroy_semaphore || !create_semaphore )
					choice = { latency_path_t::client, "the NVIDIA driver lacks a Reflex function" };
				else if( create_semaphore( own.m_device, &semaphore, nullptr, &own.m_semaphore ) != VK_SUCCESS )
					choice = { latency_path_t::client, "Reflex's semaphore couldn't be made" };
			}
			else if( choice.m_path == latency_path_t::anti_lag && !own.m_anti_lag ) {
				choice = { latency_path_t::client, "the AMD driver lacks vkAntiLagUpdateAMD" };
			}

			return choice;
		}

		// the display times need present ids and their wait: DXVK turns both
		// on where the driver has them (it waits for its own FIFO presents).
		bool waits_for_presents( const VkDeviceCreateInfo& made ) noexcept {
			const auto feature_on = [ & ]( VkStructureType type ) {
				const auto* feature =
				    reinterpret_cast< const VkPhysicalDeviceFlagFeature* >( find_in_chain( made.pNext, type ) );

				return feature && feature->enabled;
			};

			return enables_extension( made, khr_present_id_name ) && enables_extension( made, khr_present_wait_name ) &&
			       feature_on( VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR ) &&
			       feature_on( VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR );
		}

		// a window with mat_vsync on: FIFO, where the swapchain may switch to
		// it. DXVK names the mode of each present (it asks for immediate
		// presents in a window); the layer swaps it for this present only, or
		// adds one. lives until the present returns.
		struct window_vsync_t {
			window_vsync_t( const VkPresentInfoKHR& present, VkPresentInfoKHR& changed ) noexcept
			    : m_changed{ changed },
			      m_chained{ reinterpret_cast< VkSwapchainPresentModeInfoKHR* >( const_cast< VkBaseInStructure* >(
			          find_in_chain( present.pNext, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR ) ) ) } {
			}

			void apply( layer_device_t& device, bool vsync ) noexcept {
				std::int32_t mode = device.m_base_mode.load( std::memory_order_relaxed );

				if( m_chained && m_chained->swapchainCount == 1 && m_chained->pPresentModes )
					mode = m_chained->pPresentModes[ 0 ];

				if( vsync && ( device.m_modes.load( std::memory_order_relaxed ) & mode_bit( fifo ) ) &&
				    mode != VK_PRESENT_MODE_FIFO_KHR && mode != VK_PRESENT_MODE_FIFO_RELAXED_KHR ) {
					if( !m_chained ) {
						m_added = { VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR, m_changed.pNext, 1, &fifo };
						m_changed.pNext = &m_added;
						mode            = fifo;
					}
					else if( m_chained->swapchainCount == 1 ) {
						m_restore                = m_chained->pPresentModes;
						m_chained->pPresentModes = &fifo;
						mode                     = fifo;
					}
				}

				device.m_last_mode.store( mode, std::memory_order_relaxed );
			}

			// DXVK's own structure as it was.
			void restore( ) noexcept {
				if( m_restore )
					m_chained->pPresentModes = m_restore;
			}

		private:
			static constexpr VkPresentModeKHR fifo{ VK_PRESENT_MODE_FIFO_KHR };

			VkPresentInfoKHR&              m_changed;
			VkSwapchainPresentModeInfoKHR* m_chained;
			VkSwapchainPresentModeInfoKHR  m_added{ };
			const VkPresentModeKHR*        m_restore{ };
		};
	}

	VulkanLayer& vulkan_layer( ) noexcept {
		return g_layer;
	}

	// a thread of its own: loading the Vulkan driver takes a moment, and
	// nothing waits for the answer but the setting's list.
	void VulkanLayer::start_probe( ) noexcept {
		std::thread( [] { g_layer.probe( ); } ).detach( );
	}

	void VulkanLayer::probe( ) noexcept {
		latency_path_t found   = latency_path_t::client;
		void*          library = os::load_library( "vulkan-1.dll" );
		if( !library )
			library = os::load_library( "libvulkan.so.1" );

		const auto loader = library ? reinterpret_cast< PFN_vkGetInstanceProcAddr >(
		                                  os::library_symbol( library, "vkGetInstanceProcAddr" ) )
		                            : nullptr;
		const auto create = loader ? reinterpret_cast< PFN_vkCreateInstance >( loader( nullptr, "vkCreateInstance" ) )
		                           : nullptr;

		// Vulkan 1.3, as DXVK asks for: timeline semaphores are core there.
		const VkApplicationInfo    application{ VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "p2sr", 1, "p2sr", 1,
                                             ( 1u << 22 ) | ( 3u << 12 ) };
		const VkInstanceCreateInfo info{
		    VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &application, 0, nullptr, 0, nullptr };
		VkInstance instance{ };
		if( create && create( &info, nullptr, &instance ) == VK_SUCCESS && instance ) {
			layer_instance_t functions;
			functions.m_destroy = reinterpret_cast< PFN_vkDestroyInstance >( loader( instance, "vkDestroyInstance" ) );
			functions.m_extensions = reinterpret_cast< PFN_vkEnumerateDeviceExtensionProperties >(
			    loader( instance, "vkEnumerateDeviceExtensionProperties" ) );
			functions.m_properties = reinterpret_cast< PFN_vkGetPhysicalDeviceProperties >(
			    loader( instance, "vkGetPhysicalDeviceProperties" ) );
			functions.m_features = reinterpret_cast< PFN_vkGetPhysicalDeviceFeatures2 >(
			    loader( instance, "vkGetPhysicalDeviceFeatures2" ) );
			const auto enumerate =
			    reinterpret_cast< PFN_vkEnumeratePhysicalDevices >( loader( instance, "vkEnumeratePhysicalDevices" ) );

			if( enumerate && functions.m_properties )
				found = first_adapter_path( functions, instance, enumerate );

			if( functions.m_destroy )
				functions.m_destroy( instance, nullptr );
		}

		if( library )
			os::free_library( library );

		m_probed.store( found, std::memory_order_relaxed );
		m_probe_done.store( true, std::memory_order_release );
	}

	bool VulkanLayer::place_under( std::uintptr_t renderer ) noexcept {
		void** const slot = image::pe_import( Address{ renderer }, "GetProcAddress" );
		return slot && g_lookup.install( slot, reinterpret_cast< void* >( &FindFunction ) );
	}

	void* P2SR_STDCALL VulkanLayer::FindFunction( void* module, const char* name ) {
		// the lookup itself goes through the client's own import: under
		// Control Flow Guard a call through a pointer to kernel32's
		// GetProcAddress isn't a valid target and ends the process.
		void* const found = os::module_export( reinterpret_cast< std::uintptr_t >( module ), name );

		// a name, not an ordinal (which fits in the low word).
		if( !found || reinterpret_cast< std::uintptr_t >( name ) <= 0xffff ||
		    std::strcmp( name, "vkGetInstanceProcAddr" ) != 0 )
			return found;

		g_loader.store( reinterpret_cast< PFN_vkGetInstanceProcAddr >( found ), std::memory_order_release );
		return reinterpret_cast< void* >( &GetInstanceProcAddr );
	}

	VkResult VulkanLayer::negotiate( VkNegotiateLayerInterface* version ) noexcept {
		// interface 2 hands the loader the two functions; older loaders read
		// exports by name, which the core doesn't have: they skip the layer.
		if( !version || version->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT || version->loaderLayerInterfaceVersion < 2 )
			return VK_ERROR_INITIALIZATION_FAILED;

		version->loaderLayerInterfaceVersion  = 2;
		version->pfnGetInstanceProcAddr       = &GetInstanceProcAddr;
		version->pfnGetDeviceProcAddr         = &GetDeviceProcAddr;
		version->pfnGetPhysicalDeviceProcAddr = nullptr;

		return VK_SUCCESS;
	}

	PFN_vkVoidFunction P2SR_STDCALL VulkanLayer::GetInstanceProcAddr( VkInstance instance, const char* name ) {
		if( !name )
			return nullptr;

		// the device's functions are asked for here too; they forward
		// whatever device they get.
		if( std::strcmp( name, "vkGetInstanceProcAddr" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &GetInstanceProcAddr );

		if( std::strcmp( name, "vkCreateInstance" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &CreateInstance );

		if( std::strcmp( name, "vkDestroyInstance" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &DestroyInstance );

		if( std::strcmp( name, "vkCreateDevice" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &CreateDevice );

		if( std::strcmp( name, "vkGetDeviceProcAddr" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &GetDeviceProcAddr );

		if( std::strcmp( name, "vkDestroyDevice" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &DestroyDevice );

		// under the renderer, the global functions (no instance) are the loader's.
		const layer_instance_t* own = find_instance( instance );
		if( own )
			return own->m_next( instance, name );

		const PFN_vkGetInstanceProcAddr loader = g_loader.load( std::memory_order_acquire );
		return !instance && loader ? loader( nullptr, name ) : nullptr;
	}

	PFN_vkVoidFunction P2SR_STDCALL VulkanLayer::GetDeviceProcAddr( VkDevice device, const char* name ) {
		layer_device_t* own = find_device( device );
		if( !own || !name )
			return nullptr;

		if( std::strcmp( name, "vkGetDeviceProcAddr" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &GetDeviceProcAddr );

		if( std::strcmp( name, "vkDestroyDevice" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &DestroyDevice );

		// every device's presents (a window's vsync, the display times);
		// only Reflex rewrites the present ids DXVK waits for.
		if( std::strcmp( name, "vkCreateSwapchainKHR" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &CreateSwapchainKHR );

		if( std::strcmp( name, "vkDestroySwapchainKHR" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &DestroySwapchainKHR );

		if( std::strcmp( name, "vkQueuePresentKHR" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &QueuePresentKHR );

		if( own->m_made_for == latency_path_t::reflex && std::strcmp( name, "vkWaitForPresentKHR" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &WaitForPresentKHR );

		return own->m_next( device, name );
	}

	VkResult P2SR_STDCALL VulkanLayer::CreateInstance( const void* create_info, const void* allocator,
	                                                   VkInstance* instance ) {
		// the loader's link to the next layer, which this layer moves on by
		// one; under the renderer there is none, and the loader comes next.
		const auto* chain = reinterpret_cast< const VkLayerInstanceCreateInfo* >(
		    create_info ? find_in_chain( static_cast< const VkBaseInStructure* >( create_info )->pNext,
		                                 VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO )
		                : nullptr );
		while( chain && chain->function != VK_LAYER_LINK_INFO )
			chain = reinterpret_cast< const VkLayerInstanceCreateInfo* >(
			    find_in_chain( chain->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO ) );

		PFN_vkGetInstanceProcAddr next{ };

		if( chain && chain->u.pLayerInfo ) {
			next = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
			const_cast< VkLayerInstanceCreateInfo* >( chain )->u.pLayerInfo = chain->u.pLayerInfo->pNext;
		}
		else if( !chain ) {
			next = g_loader.load( std::memory_order_acquire );
		}

		const auto create = next ? next_function< PFN_vkCreateInstance >( next, nullptr, "vkCreateInstance" ) : nullptr;
		if( !create )
			return VK_ERROR_INITIALIZATION_FAILED;

		const VkResult result = create( create_info, allocator, instance );
		if( result != VK_SUCCESS )
			return result;

		const std::lock_guard lock{ g_layer.m_mutex };

		for( layer_instance_t& own : g_instances ) {
			if( own.m_key.load( std::memory_order_relaxed ) )
				continue;

			own.m_instance = *instance;
			own.m_next     = next;
			own.m_next_device =
			    chain ? nullptr : next_function< PFN_vkGetDeviceProcAddr >( next, *instance, "vkGetDeviceProcAddr" );
			own.m_destroy    = next_function< PFN_vkDestroyInstance >( next, *instance, "vkDestroyInstance" );
			own.m_extensions = next_function< PFN_vkEnumerateDeviceExtensionProperties >(
			    next, *instance, "vkEnumerateDeviceExtensionProperties" );
			own.m_properties = next_function< PFN_vkGetPhysicalDeviceProperties >( next, *instance,
			                                                                       "vkGetPhysicalDeviceProperties" );
			own.m_features   = next_function< PFN_vkGetPhysicalDeviceFeatures2 >( next, *instance,
			                                                                      "vkGetPhysicalDeviceFeatures2" );
			own.m_key.store( dispatch_key( *instance ), std::memory_order_release );
			g_layer.m_loaded.store( true, std::memory_order_release );

			return VK_SUCCESS;
		}

		// no room: the instance works, but its devices can't be followed.
		g_layer.m_device_problem.store( "the client's Vulkan layer had no room for another instance",
		                                std::memory_order_release );

		return VK_SUCCESS;
	}

	void P2SR_STDCALL VulkanLayer::DestroyInstance( VkInstance instance, const void* allocator ) {
		layer_instance_t* own = find_instance( instance );
		if( !own )
			return;

		const PFN_vkDestroyInstance destroy = own->m_destroy;
		{
			const std::lock_guard lock{ g_layer.m_mutex };
			own->m_key.store( nullptr, std::memory_order_release );
		}

		if( destroy )
			destroy( instance, allocator );
	}

	VkResult P2SR_STDCALL VulkanLayer::CreateDevice( VkPhysicalDevice physical, const VkDeviceCreateInfo* create_info,
	                                                 const void* allocator, VkDevice* device ) {
		const auto* chain = reinterpret_cast< const VkLayerDeviceCreateInfo* >(
		    create_info ? find_in_chain( create_info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO ) : nullptr );
		while( chain && chain->function != VK_LAYER_LINK_INFO )
			chain = reinterpret_cast< const VkLayerDeviceCreateInfo* >(
			    find_in_chain( chain->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO ) );

		// the next layer's functions from the loader's link, or, under the
		// renderer, the loader's own, kept with the instance.
		layer_instance_t*         instance = find_instance( physical );
		VkLayerDeviceLink* const  link     = chain ? chain->u.pLayerInfo : nullptr;
		PFN_vkGetInstanceProcAddr next_instance{ };
		PFN_vkGetDeviceProcAddr   next_device{ };

		if( link ) {
			next_instance                                                 = link->pfnNextGetInstanceProcAddr;
			next_device                                                   = link->pfnNextGetDeviceProcAddr;
			const_cast< VkLayerDeviceCreateInfo* >( chain )->u.pLayerInfo = link->pNext;
		}
		else if( !chain && instance ) {
			next_instance = instance->m_next;
			next_device   = instance->m_next_device;
		}

		const auto create = next_instance && next_device
		                        ? next_function< PFN_vkCreateDevice >(
		                              next_instance, instance ? instance->m_instance : nullptr, "vkCreateDevice" )
		                        : nullptr;
		if( !create )
			return VK_ERROR_INITIALIZATION_FAILED;

		// the path this device can have, and what it needs turned on.
		const latency_device_t caps   = instance ? read_device( *instance, physical, enables_timeline( *create_info ) )
		                                         : latency_device_t{ };
		latency_choice_t       choice = instance ? choose_latency_path( caps )
		                                         : latency_choice_t{ latency_path_t::client,
                                                               "the client's Vulkan layer missed the game's instance" };
		// a vendor's extensions wherever the GPU has them, whatever the rows
		// say: the rows switch the per-frame mode live.
		const latency_path_t offers = choice.m_path;

		vendor_request_t request{ *create_info };

		if( choice.m_path != latency_path_t::client )
			request.add( choice.m_path );

		const VkDeviceCreateInfo* made   = &request.m_info;
		VkResult                  result = create( physical, &request.m_info, allocator, device );
		if( result != VK_SUCCESS && choice.m_path != latency_path_t::client ) {
			// the driver refused what was added: the renderer's own request,
			// through the same link again.
			request.restore( );

			if( link )
				const_cast< VkLayerDeviceCreateInfo* >( chain )->u.pLayerInfo = link->pNext;

			choice = { latency_path_t::client, "the driver refused the low-latency extension at device creation" };
			made   = create_info;
			result = create( physical, create_info, allocator, device );
		}

		if( result != VK_SUCCESS )
			return result;

		// a device made for a vendor path keeps its Present hooks even when
		// a call below fails, so its present ids stay in step.
		const latency_path_t  made_for = choice.m_path;
		const std::lock_guard lock{ g_layer.m_mutex };

		layer_device_t* const own = free_device_slot( );
		if( !own ) {
			// it can't be followed, so its functions can't be forwarded
			// either: the renderer's own request would have worked, but a
			// device this layer can't serve must not be used.
			g_layer.m_device_problem.store( "the client's Vulkan layer had no room for another device",
			                                std::memory_order_release );

			return VK_ERROR_INITIALIZATION_FAILED;
		}

		start_device( *own, *device, next_device );
		choice              = ready_path( *own, choice );
		own->m_present_wait = waits_for_presents( *made );
		own->m_modes.store( 0, std::memory_order_relaxed );
		own->m_base_mode.store( -1, std::memory_order_relaxed );
		own->m_last_mode.store( -1, std::memory_order_relaxed );
		own->m_made_for = made_for;
		own->m_offers   = offers;
		own->m_path.store( choice.m_path, std::memory_order_relaxed );
		own->m_why.store( choice.m_why, std::memory_order_relaxed );

		if( choice.m_path == latency_path_t::client )
			g_layer.m_device_problem.store( choice.m_why, std::memory_order_release );

		own->m_key.store( dispatch_key( *device ), std::memory_order_release );
		return VK_SUCCESS;
	}

	void P2SR_STDCALL VulkanLayer::DestroyDevice( VkDevice device, const void* allocator ) {
		layer_device_t* own = find_device( device );
		if( !own )
			return;

		// nobody of the client's may be inside it any more.
		layer_device_t* expected = own;
		g_layer.m_active.compare_exchange_strong( expected, nullptr );
		own->m_swapchain.store( 0 );
		g_layer.wait_for_users( );
		g_layer.retire_display_waits( );

		if( own->m_semaphore && own->m_destroy_semaphore )
			own->m_destroy_semaphore( device, own->m_semaphore, nullptr );

		own->m_semaphore = 0;

		const PFN_vkDestroyDevice destroy = own->m_destroy;
		{
			const std::lock_guard lock{ g_layer.m_mutex };
			own->m_key.store( nullptr, std::memory_order_release );
		}

		if( destroy )
			destroy( device, allocator );
	}

	VkResult P2SR_STDCALL VulkanLayer::CreateSwapchainKHR( VkDevice device, const void* create_info,
	                                                       const void* allocator, VkSwapchainKHR* swapchain ) {
		layer_device_t* own = find_device( device );
		if( !own || !own->m_create_swapchain )
			return VK_ERROR_INITIALIZATION_FAILED;

		// Reflex works on swapchains made for it. DXVK chains its own
		// structures in front of the create info's; ours goes first and
		// the renderer's chain comes back as it was.
		auto*       head = static_cast< VkSwapchainCreateInfoKHRHead* >( const_cast< void* >( create_info ) );
		const void* rest = head ? head->pNext : nullptr;
		VkSwapchainLatencyCreateInfoNV latency{ VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV, rest, VK_TRUE };

		const bool chain = head && own->m_made_for == latency_path_t::reflex &&
		                   !find_in_chain( rest, VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV );
		if( chain )
			head->pNext = &latency;

		const VkResult result = own->m_create_swapchain( device, create_info, allocator, swapchain );

		if( chain )
			head->pNext = rest;

		if( result != VK_SUCCESS || !head )
			return result;

		// the modes its presents may switch between: its own, and the
		// ones DXVK listed for VK_KHR_swapchain_maintenance1.
		std::uint8_t modes = mode_bit( static_cast< const VkSwapchainCreateInfoKHR* >( create_info )->presentMode );

		if( const auto* listed = reinterpret_cast< const VkSwapchainPresentModesCreateInfoKHR* >(
		        find_in_chain( rest, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_KHR ) );
		    listed && listed->pPresentModes ) {
			for( std::uint32_t index = 0; index < listed->presentModeCount; ++index )
				modes |= mode_bit( listed->pPresentModes[ index ] );
		}

		own->m_modes.store( modes, std::memory_order_relaxed );
		own->m_base_mode.store( static_cast< const VkSwapchainCreateInfoKHR* >( create_info )->presentMode,
		                        std::memory_order_relaxed );

		// everything handed over before the D3D9 Present that made it (or
		// before any, outside one) was shown or never will be.
		g_layer.m_handoff.resync( t_present_sequence ? t_present_sequence : g_layer.m_handoff.next_sequence( ) );
		own->m_swapchain.store( *swapchain );
		g_layer.m_active.store( own );

		if( own->m_path.load( std::memory_order_relaxed ) == latency_path_t::reflex )
			g_layer.apply_sleep_mode( *own, *swapchain );

		return result;
	}

	void P2SR_STDCALL VulkanLayer::DestroySwapchainKHR( VkDevice device, VkSwapchainKHR swapchain,
	                                                    const void* allocator ) {
		layer_device_t* own = find_device( device );
		if( !own || !own->m_destroy_swapchain )
			return;

		// a client call or the display thread may still hold the old swapchain.
		VkSwapchainKHR expected = swapchain;
		own->m_swapchain.compare_exchange_strong( expected, 0 );
		g_layer.wait_for_users( );
		g_layer.retire_display_waits( );
		own->m_destroy_swapchain( device, swapchain, allocator );
	}

	VkResult P2SR_STDCALL VulkanLayer::QueuePresentKHR( VkQueue queue, const VkPresentInfoKHR* present ) {
		layer_device_t* own = find_device( queue );
		if( !own || !own->m_present )
			return VK_ERROR_INITIALIZATION_FAILED;

		if( !present || present->swapchainCount != 1 || !present->pSwapchains )
			return own->m_present( queue, present );

		// the game frames this Present shows, handed over by its D3D9 Present.
		const handed_frames_t handed  = g_layer.m_handoff.take( );
		const std::uint64_t   frame   = handed.m_frame;
		VkPresentInfoKHR      changed = *present;

		window_vsync_t window_vsync{ *present, changed };
		window_vsync.apply( *own, g_layer.m_window_vsync.load( std::memory_order_relaxed ) );

		if( own->m_made_for == latency_path_t::anti_lag && frame )
			g_layer.anti_lag_present( *own, frame );

		// the present id the driver sees, for the display time: DXVK's own,
		// or for Reflex the frame's, which the frame's markers carry. DXVK
		// waits for its ids with vkWaitForPresentKHR: Reflex swaps it for
		// this Present only and remembers it for that wait.
		auto* const chained_id = reinterpret_cast< VkPresentIdKHR* >(
		    const_cast< VkBaseInStructure* >( find_in_chain( present->pNext, VK_STRUCTURE_TYPE_PRESENT_ID_KHR ) ) );
		const bool           one_id      = chained_id && chained_id->swapchainCount == 1 && chained_id->pPresentIds;
		const std::uint64_t* restore_ids = nullptr;
		std::uint64_t        id          = one_id ? chained_id->pPresentIds[ 0 ] : 0;
		VkPresentIdKHR       added_id{ };

		if( own->m_made_for == latency_path_t::reflex ) {
			const std::uint64_t own_id = next_present_id( own->m_last_id.load( std::memory_order_relaxed ), frame );
			own->m_last_id.store( own_id, std::memory_order_relaxed );

			if( one_id ) {
				const std::uint64_t dxvk = id;
				const std::size_t   slot = static_cast< std::size_t >( dxvk % layer_device_t::id_slots );
				own->m_own_ids[ slot ].store( own_id, std::memory_order_relaxed );
				own->m_dxvk_ids[ slot ].store( dxvk, std::memory_order_release );
				id                      = own_id;
				restore_ids             = chained_id->pPresentIds;
				chained_id->pPresentIds = &id;
			}
			else if( !chained_id && !find_in_chain( present->pNext, VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR ) ) {
				// DXVK without present ids of its own (or with present_id2,
				// which this layer doesn't enable): the layer's id in front.
				id            = own_id;
				added_id      = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR, changed.pNext, 1, &id };
				changed.pNext = &added_id;
			}
		}

		const VkResult result = own->m_present( queue, &changed );

		if( restore_ids )
			chained_id->pPresentIds = restore_ids;

		window_vsync.restore( );

		if( handed.m_traced && id && result >= 0 && own->m_present_wait )
			g_layer.queue_display_wait( *own, present->pSwapchains[ 0 ], id, handed.m_traced );

		return result;
	}

	void VulkanLayer::anti_lag_present( layer_device_t& device, std::uint64_t frame ) noexcept {
		if( device.m_path.load( std::memory_order_relaxed ) != latency_path_t::anti_lag ||
		    !m_low_latency.load( std::memory_order_relaxed ) )
			return;

		VkAntiLagPresentationInfoAMD stage{ VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD, nullptr,
		                                    VK_ANTI_LAG_STAGE_PRESENT_AMD, frame };
		VkAntiLagDataAMD data{ VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, nullptr, VK_ANTI_LAG_MODE_ON_AMD, 0, &stage };
		device.m_anti_lag( device.m_device, &data );
	}

	VkResult P2SR_STDCALL VulkanLayer::WaitForPresentKHR( VkDevice device, VkSwapchainKHR swapchain,
	                                                      std::uint64_t present_id, std::uint64_t timeout ) {
		layer_device_t* own = find_device( device );
		if( !own || !own->m_wait_for_present )
			return VK_ERROR_INITIALIZATION_FAILED;

		// DXVK's id, as the Present it gave it got the layer's; an id too old
		// to be remembered waits for the newest instead.
		const std::size_t slot = static_cast< std::size_t >( present_id % layer_device_t::id_slots );
		std::uint64_t     id   = own->m_own_ids[ slot ].load( std::memory_order_relaxed );
		if( own->m_dxvk_ids[ slot ].load( std::memory_order_acquire ) != present_id || !id )
			id = own->m_last_id.load( std::memory_order_relaxed );

		return own->m_wait_for_present( device, swapchain, id, timeout );
	}

	layer_device_t* VulkanLayer::enter( ) noexcept {
		m_users.fetch_add( 1 );
		return m_active.load( );
	}

	void VulkanLayer::leave( ) noexcept {
		m_users.fetch_sub( 1 );
	}

	void VulkanLayer::wait_for_users( ) noexcept {
		while( m_users.load( ) != 0 )
			std::this_thread::yield( );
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
		if( device && !device->m_swapchain.load( std::memory_order_relaxed ) )
			return "the game has no swapchain";

		if( device && device->m_path.load( std::memory_order_relaxed ) != latency_path_t::client )
			return "NVIDIA Reflex and AMD Anti-Lag 2 are off (Video)";

		if( device )
			return device->m_why.load( std::memory_order_relaxed );

		const char* why = m_device_problem.load( std::memory_order_acquire );
		return why ? why : "the game's Vulkan device isn't up yet";
	}

	std::int32_t VulkanLayer::presented_mode( ) const noexcept {
		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		return device && device->m_swapchain.load( std::memory_order_relaxed )
		           ? device->m_last_mode.load( std::memory_order_relaxed )
		           : -1;
	}

	bool VulkanLayer::window_vsync_possible( ) const noexcept {
		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		return device && ( device->m_modes.load( std::memory_order_relaxed ) & mode_bit( VK_PRESENT_MODE_FIFO_KHR ) );
	}

	const char* VulkanLayer::display_problem( ) const noexcept {
		if( m_boot_problem.load( std::memory_order_acquire ) || !loaded( ) )
			return "the client's Vulkan layer isn't loaded";

		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		if( !device )
			return "the game's Vulkan device isn't up yet";

		if( !device->m_present_wait )
			return "the device has no present wait (VK_KHR_present_wait)";

		return nullptr;
	}

	void VulkanLayer::queue_display_wait( layer_device_t& device, VkSwapchainKHR swapchain, std::uint64_t id,
	                                      std::uint32_t traced ) noexcept {
		if( !device.m_wait_for_present || !m_metrics.load( std::memory_order_acquire ) )
			return;

		// full (the driver stopped showing frames): that frame has no time.
		if( !m_display_waits.push( { &device, swapchain, id, traced, m_generation.load( ) } ) )
			return;

		// the thread starts with the first traced present and ends once no
		// trace or live reader is left (wait_for_displays); queued first, so
		// a thread that is ending sees the wait or a new one takes it.
		if( !m_display_started.exchange( true ) ) {
			std::thread( [] { g_layer.wait_for_displays( ); } ).detach( );
			return;
		}

		std::atomic_thread_fence( std::memory_order_seq_cst );

		if( m_display_idle.load( ) )
			m_display_wake.notify_one( );
	}

	void VulkanLayer::wait_for_displays( ) noexcept {
		// the time is taken when the driver wakes this thread.
		os::raise_thread_priority( );

		for( ;; ) {
			const display_wait_t* next = m_display_waits.front( );
			if( !next ) {
				// nothing traced any more: the thread ends, unless a wait came
				// in meanwhile and no new thread took it.
				const FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
				if( !metrics || !metrics->collecting( ) ) {
					m_display_started.store( false );

					if( m_display_waits.empty( ) || m_display_started.exchange( true ) )
						return;

					continue;
				}

				std::unique_lock lock{ m_display_mutex };
				m_display_idle.store( true );
				std::atomic_thread_fence( std::memory_order_seq_cst );

				if( m_display_waits.empty( ) )
					m_display_wake.wait_for( lock, std::chrono::milliseconds( 2 ) );

				m_display_idle.store( false );
				continue;
			}

			const display_wait_t wait = *next;
			m_display_waits.pop( );

			// a swapchain or device retired after this check waits for the
			// slice to end (retire_display_waits).
			m_waiting_generation.store( wait.m_generation );
			VkResult result = VK_TIMEOUT;

			for( std::uint64_t waited = 0;
			     result == VK_TIMEOUT && waited < max_display_wait_ns && m_generation.load( ) == wait.m_generation;
			     waited += display_slice_ns )
				result = wait.m_device->m_wait_for_present( wait.m_device->m_device, wait.m_swapchain, wait.m_id,
				                                            display_slice_ns );

			const Qpc::tick_t shown = Qpc::now( );
			m_waiting_generation.store( 0 );

			FrameMetrics* metrics = m_metrics.load( std::memory_order_acquire );
			if( metrics && ( result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR ) ) {
				metrics->record_displayed( wait.m_traced, shown );
				m_displayed.fetch_add( 1, std::memory_order_relaxed );
			}
		}
	}

	void VulkanLayer::retire_display_waits( ) noexcept {
		const std::uint32_t retired = m_generation.fetch_add( 1 );
		for( std::uint32_t waiting = m_waiting_generation.load( ); waiting && waiting <= retired;
		     waiting               = m_waiting_generation.load( ) )
            std::this_thread::yield( );
	}

	void VulkanLayer::apply_sleep_mode( layer_device_t& device, VkSwapchainKHR swapchain ) noexcept {
		// boost keeps the GPU's clocks up, only where the row asks for it
		// (On + Boost).
		const bool on    = m_low_latency.load( std::memory_order_relaxed );
		const bool boost = on && m_boost.load( std::memory_order_relaxed );

		VkLatencySleepModeInfoNV mode{ VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV, nullptr, on ? VK_TRUE : VK_FALSE,
		                               boost ? VK_TRUE : VK_FALSE, 0 };
		if( device.m_set_sleep_mode( device.m_device, swapchain, &mode ) != VK_SUCCESS && on )
			give_up( device, "the NVIDIA driver refused Reflex's sleep mode" );
	}

	void VulkanLayer::give_up( layer_device_t& device, const char* why ) noexcept {
		device.m_why.store( why, std::memory_order_relaxed );
		device.m_path.store( latency_path_t::client, std::memory_order_relaxed );
	}

	void VulkanLayer::marker( layer_device_t& device, std::uint64_t frame, VkLatencyMarkerNV which ) noexcept {
		const VkSwapchainKHR swapchain = device.m_swapchain.load( );
		if( !frame || !swapchain || device.m_path.load( std::memory_order_relaxed ) != latency_path_t::reflex ||
		    !( m_low_latency.load( std::memory_order_relaxed ) || m_collecting.load( std::memory_order_relaxed ) ) )
			return;

		VkSetLatencyMarkerInfoNV info{ VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV, nullptr, frame_present_id( frame ),
		                               which };
		device.m_set_marker( device.m_device, swapchain, &info );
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

		layer_device_t* device = enter( );
		if( device ) {
			const VkSwapchainKHR swapchain = device->m_swapchain.load( );
			if( swapchain && device->m_path.load( std::memory_order_relaxed ) == latency_path_t::reflex ) {
				apply_sleep_mode( *device, swapchain );
			}
			else if( !enabled && device->m_path.load( std::memory_order_relaxed ) == latency_path_t::anti_lag ) {
				VkAntiLagDataAMD off{ VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, nullptr, VK_ANTI_LAG_MODE_OFF_AMD, 0,
				                      nullptr };
				device->m_anti_lag( device->m_device, &off );
			}
		}

		leave( );
	}

	bool VulkanLayer::sleep( ) noexcept {
		layer_device_t*      device    = enter( );
		const VkSwapchainKHR swapchain = device ? device->m_swapchain.load( ) : 0;
		const latency_path_t path  = device ? device->m_path.load( std::memory_order_relaxed ) : latency_path_t::client;
		bool                 slept = false;

		if( swapchain && path == latency_path_t::reflex ) {
			// the driver signals the semaphore when the frame should start.
			const std::uint64_t  value = ++device->m_sleep_value;
			VkLatencySleepInfoNV info{ VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV, nullptr, device->m_semaphore, value };
			if( device->m_latency_sleep( device->m_device, swapchain, &info ) != VK_SUCCESS ) {
				give_up( *device, "Reflex's sleep failed" );
			}
			else {
				VkSemaphoreWaitInfo wait{
				    VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &device->m_semaphore, &value };
				const VkResult result = device->m_wait_semaphores( device->m_device, &wait, sleep_timeout_ns );
				if( result == VK_TIMEOUT ) {
					m_timeouts.fetch_add( 1, std::memory_order_relaxed );

					if( ++m_timeouts_in_row >= max_timeouts_in_row )
						give_up( *device, "Reflex's sleep timed out" );
				}
				else {
					m_timeouts_in_row = 0;
				}

				slept = result == VK_SUCCESS;
			}
		}
		else if( path == latency_path_t::anti_lag ) {
			// Anti-Lag 2 waits inside its input stage.
			VkAntiLagPresentationInfoAMD stage{ VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD, nullptr,
			                                    VK_ANTI_LAG_STAGE_INPUT_AMD, m_frames.next( ) };
			VkAntiLagDataAMD data{ VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, nullptr, VK_ANTI_LAG_MODE_ON_AMD, 0, &stage };
			device->m_anti_lag( device->m_device, &data );
			slept = true;
		}

		leave( );

		if( slept )
			m_sleeps.fetch_add( 1, std::memory_order_relaxed );

		return slept;
	}

	void VulkanLayer::collect_timings( bool on ) noexcept {
		if( on ) {
			m_sample_count = 0;
			m_timed_up_to  = 0;
		}

		m_collecting.store( on, std::memory_order_relaxed );
	}

	std::size_t VulkanLayer::take_render_times( latency_reading_t* out, std::size_t max ) noexcept {
		const std::size_t count = std::min< std::size_t >( m_live_count, max );
		for( std::size_t index = 0; index < count; ++index )
			out[ index ] = { m_live_render[ index ], latency_kind_t::render };

		m_live_count = 0;
		return count;
	}

	void VulkanLayer::read_timings( layer_device_t& device ) noexcept {
		// the driver keeps its last 64 frames; read every 16th frame, each
		// finished frame once.
		constexpr std::uint32_t       kept = 64;
		VkLatencyTimingsFrameReportNV reports[ kept ]{ };

		for( VkLatencyTimingsFrameReportNV& report : reports )
			report.sType = VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV;

		VkGetLatencyMarkerInfoNV info{ VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV, nullptr, kept, reports };
		const VkSwapchainKHR     swapchain = device.m_swapchain.load( );
		if( !swapchain || !device.m_get_timings )
			return;

		device.m_get_timings( device.m_device, swapchain, &info );
		const bool    collecting = m_collecting.load( std::memory_order_relaxed );
		std::uint64_t newest     = m_timed_up_to;

		for( std::uint32_t index = 0; index < info.timingCount && index < kept; ++index ) {
			const VkLatencyTimingsFrameReportNV& report = reports[ index ];

			// a frame the driver paired with a long gone start (a span over
			// a second) says nothing about the delay.
			const std::uint64_t start = report.simStartTimeUs;
			if( report.presentID <= m_timed_up_to || !start || report.gpuRenderEndTimeUs <= start ||
			    report.gpuRenderEndTimeUs - start >= 1'000'000 )
				continue;

			newest = std::max( newest, report.presentID );

			// the HUD's render time is the summary's GPU end.
			if( m_live_timings && m_live_count < live_render_times )
				m_live_render[ m_live_count++ ] = static_cast< float >( report.gpuRenderEndTimeUs - start ) / 1000.0f;

			if( !collecting || m_sample_count >= timing_capacity )
				continue;

			const std::uint64_t ends[ timing_stages ]{ report.simEndTimeUs,           report.renderSubmitEndTimeUs,
			                                           report.presentEndTimeUs,       report.driverEndTimeUs,
			                                           report.osRenderQueueEndTimeUs, report.gpuRenderStartTimeUs,
			                                           report.gpuRenderEndTimeUs };
			timing_sample_t&    sample = m_samples[ m_sample_count++ ];

			for( std::size_t stage = 0; stage < timing_stages; ++stage )
				sample.m_stage[ stage ] =
				    ends[ stage ] >= start ? static_cast< float >( ends[ stage ] - start ) / 1000.0f : -1.0f;
		}

		m_timed_up_to = newest;
	}

	bool VulkanLayer::timings_summary( char* out, std::size_t size ) noexcept {
		// the median of one stage over the frames that have it, or -1.
		const auto percentile = [ this ]( std::size_t stage, std::size_t percent ) {
			std::size_t count = 0;

			for( std::size_t index = 0; index < m_sample_count; ++index ) {
				if( m_samples[ index ].m_stage[ stage ] >= 0.0f )
					m_scratch[ count++ ] = m_samples[ index ].m_stage[ stage ];
			}

			if( !count )
				return -1.0;

			float* const at = m_scratch + std::min( count - 1, count * percent / 100 );
			std::nth_element( m_scratch, at, m_scratch + count );

			return static_cast< double >( *at );
		};

		if( !m_sample_count || !size )
			return false;

		std::snprintf(
		    out, size,
		    "%zu frames; from the frame's start, p50 ms: simulation end %.3f, render submit end %.3f, present call end "
		    "%.3f, driver end %.3f, OS queue end %.3f, GPU start %.3f, GPU end %.3f; GPU end p90 %.3f p99 %.3f",
		    m_sample_count, percentile( 0, 50 ), percentile( 1, 50 ), percentile( 2, 50 ), percentile( 3, 50 ),
		    percentile( 4, 50 ), percentile( 5, 50 ), percentile( 6, 50 ), percentile( 6, 90 ), percentile( 6, 99 ) );

		return true;
	}

	std::uint64_t VulkanLayer::frame_begin( ) noexcept {
		m_game_thread.store( os::current_thread_id( ), std::memory_order_relaxed );
		const std::uint64_t frame = m_frames.begin( );

		layer_device_t* device = enter( );
		if( device ) {
			marker( *device, frame, VK_LATENCY_MARKER_SIMULATION_START_NV );

			// the HUD's render time only while Reflex runs, whose markers are set then.
			const bool timing = m_collecting.load( std::memory_order_relaxed ) ||
			                    ( m_live_timings && m_low_latency.load( std::memory_order_relaxed ) );
			if( timing && frame % 16 == 0 && device->m_made_for == latency_path_t::reflex )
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
		layer_device_t* device = enter( );
		if( device ) {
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

		layer_device_t* device = enter( );
		if( device ) {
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

		layer_device_t* device = enter( );
		if( device )
			marker( *device, frame, VK_LATENCY_MARKER_PRESENT_END_NV );

		leave( );
	}
}
