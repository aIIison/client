#include "vulkan_layer.h"

#include "game_modules.h"
#include "hook.h"
#include "image.h"
#include "os.h"
#include "precise_wait.h"
#include "vulkan_layer_device.h"

#include <array>
#include <cstring>
#include <thread>

namespace p2sr {
	using namespace vk;

	namespace {
		// DXVK makes one instance and one device per D3D9 device; a few spare.
		std::array< layer_instance_t, 8 > g_instances;
		std::array< layer_device_t, 8 >   g_devices;
		VulkanLayer                       g_layer;

		// when the layer sits straight under the renderer (place_under): the renderer's import
		// of GetProcAddress, and the loader's vkGetInstanceProcAddr it found, which comes next.
		VmtHook                                  g_lookup;
		std::atomic< PFN_vkGetInstanceProcAddr > g_loader{ };

		// the loader's dispatch key: the first pointer of a dispatchable handle.
		const void* dispatch_key( const void* handle ) noexcept {
			return handle ? *static_cast< const void* const* >( handle ) : nullptr;
		}

		// the slot of the instance or device a handle belongs to (a physical device, a queue);
		// null for one the layer didn't see.
		template < typename slots_t >
		typename slots_t::value_type* find_slot( slots_t& slots, const void* handle ) noexcept {
			const void* key = dispatch_key( handle );
			for( auto& slot : slots )
				if( key && slot.m_key.load( std::memory_order_acquire ) == key )
					return &slot;

			return nullptr;
		}

		// null when every slot is taken; call under the layer's mutex.
		template < typename slots_t >
		typename slots_t::value_type* free_slot( slots_t& slots ) noexcept {
			for( auto& slot : slots )
				if( !slot.m_key.load( std::memory_order_relaxed ) )
					return &slot;

			return nullptr;
		}

		// the loader's entry in a create info's chain that links to the next layer.
		template < typename link_info_t >
		link_info_t* find_link( const void* chain, VkStructureType type ) noexcept {
			auto* info = find_in_chain< link_info_t >( chain, type );
			while( info && info->function != VK_LAYER_LINK_INFO )
				info = find_in_chain< link_info_t >( info->pNext, type );

			return info;
		}

		// what a device's creation goes on with: the next layer's functions from the loader's
		// link, or, under the renderer, the loader's own, kept with the instance.
		struct next_device_t {
			VkLayerDeviceCreateInfo*  m_info{ };
			VkLayerDeviceLink*        m_link{ };
			PFN_vkGetInstanceProcAddr m_instance{ };
			PFN_vkGetDeviceProcAddr   m_device{ };

			// the next layer finds its own link where this one found its.
			void hand_on( ) const noexcept {
				if( m_link )
					m_info->u.pLayerInfo = m_link->pNext;
			}
		};

		next_device_t next_for_device( const VkDeviceCreateInfo& create_info,
		                               const layer_instance_t*   instance ) noexcept {
			next_device_t next{ };
			next.m_info = find_link< VkLayerDeviceCreateInfo >( create_info.pNext,
			                                                    VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO );
			if( next.m_info ) {
				next.m_link = next.m_info->u.pLayerInfo;
				if( next.m_link ) {
					next.m_instance = next.m_link->pfnNextGetInstanceProcAddr;
					next.m_device   = next.m_link->pfnNextGetDeviceProcAddr;
				}
			}
			else if( instance ) {
				next.m_instance = instance->m_next;
				next.m_device   = instance->m_next_device;
			}

			return next;
		}

		// the modes a swapchain's presents may switch between: its own, and the ones DXVK
		// listed for VK_KHR_swapchain_maintenance1.
		std::uint8_t present_modes( const VkSwapchainCreateInfoKHR& info, const void* chain ) noexcept {
			std::uint8_t modes  = present_mode_bit( info.presentMode );
			const auto*  listed = find_in_chain< const VkSwapchainPresentModesCreateInfoKHR >(
                chain, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_KHR );
			if( !listed || !listed->pPresentModes )
				return modes;

			for( std::uint32_t index = 0; index < listed->presentModeCount; ++index )
				modes |= present_mode_bit( listed->pPresentModes[ index ] );

			return modes;
		}

		// a window with mat_vsync on: FIFO, where the swapchain may switch to it. DXVK names
		// the mode of each present (immediate in a window); the layer swaps it for this present
		// only, or adds one. lives until the present returns.
		class WindowVsync {
		public:
			WindowVsync( const VkPresentInfoKHR& present, VkPresentInfoKHR& changed ) noexcept
			    : m_changed{ changed }, m_chained{ find_in_chain< VkSwapchainPresentModeInfoKHR >(
			                                present.pNext, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR ) } {
			}

			void apply( layer_device_t& device, bool vsync ) noexcept {
				const bool   one_chained = m_chained && m_chained->swapchainCount == 1;
				std::int32_t mode        = device.m_base_mode.load( std::memory_order_relaxed );
				if( one_chained && m_chained->pPresentModes )
					mode = m_chained->pPresentModes[ 0 ];

				const bool waits  = mode == VK_PRESENT_MODE_FIFO_KHR || mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
				const bool can    = device.m_modes.load( std::memory_order_relaxed ) & present_mode_bit( fifo );
				const bool change = vsync && can && !waits && ( !m_chained || one_chained );
				if( change ) {
					mode = fifo;
					swap( );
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

			void swap( ) noexcept {
				if( m_chained ) {
					m_restore                = m_chained->pPresentModes;
					m_chained->pPresentModes = &fifo;

					return;
				}

				m_added         = { VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR, m_changed.pNext, 1, &fifo };
				m_changed.pNext = &m_added;
			}

			VkPresentInfoKHR&              m_changed;
			VkSwapchainPresentModeInfoKHR* m_chained;
			VkSwapchainPresentModeInfoKHR  m_added{ };
			const VkPresentModeKHR*        m_restore{ };
		};

		// the present id the driver sees, for the display time: DXVK's own, or for Reflex the
		// frame's, which the frame's markers carry. lives until the present returns.
		class PresentId {
		public:
			PresentId( const VkPresentInfoKHR& present, VkPresentInfoKHR& changed ) noexcept
			    : m_changed{ changed },
			      m_chained{ find_in_chain< VkPresentIdKHR >( present.pNext, VK_STRUCTURE_TYPE_PRESENT_ID_KHR ) },
			      m_chained_2{ find_in_chain< const void >( present.pNext, VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR ) !=
			                   nullptr } {
				m_one = m_chained && m_chained->swapchainCount == 1 && m_chained->pPresentIds;
				m_id  = m_one ? m_chained->pPresentIds[ 0 ] : 0;
			}

			// 0 for none.
			std::uint64_t value( ) const noexcept {
				return m_id;
			}

			void use_frame( layer_device_t& device, std::uint64_t frame ) noexcept {
				const std::uint64_t own = next_present_id( device.m_last_id.load( std::memory_order_relaxed ), frame );
				device.m_last_id.store( own, std::memory_order_relaxed );

				// DXVK waits for its ids with vkWaitForPresentKHR: its id is swapped for this
				// present only, and remembered for that wait.
				if( m_one ) {
					const std::size_t slot = static_cast< std::size_t >( m_id % layer_device_t::id_slots );
					device.m_own_ids[ slot ].store( own, std::memory_order_relaxed );
					device.m_dxvk_ids[ slot ].store( m_id, std::memory_order_release );
					m_id                   = own;
					m_restore              = m_chained->pPresentIds;
					m_chained->pPresentIds = &m_id;

					return;
				}

				// DXVK without present ids of its own (or with present_id2, which this layer
				// doesn't enable): the layer's id in front.
				if( !m_chained && !m_chained_2 ) {
					m_id            = own;
					m_added         = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR, m_changed.pNext, 1, &m_id };
					m_changed.pNext = &m_added;
				}
			}

			// DXVK's own structure as it was.
			void restore( ) noexcept {
				if( m_restore )
					m_chained->pPresentIds = m_restore;
			}

		private:
			VkPresentInfoKHR&    m_changed;
			VkPresentIdKHR*      m_chained;
			bool                 m_chained_2;
			bool                 m_one{ };
			std::uint64_t        m_id{ };
			const std::uint64_t* m_restore{ };
			VkPresentIdKHR       m_added{ };
		};

		struct layer_function_t {
			const char*        m_name;
			PFN_vkVoidFunction m_function;
		};

		template < typename function_t >
		layer_function_t layer_function( const char* name, function_t* function ) noexcept {
			return { name, reinterpret_cast< PFN_vkVoidFunction >( function ) };
		}

		// null for a name the table doesn't have.
		template < std::size_t count >
		PFN_vkVoidFunction find_function( const layer_function_t ( &functions )[ count ], const char* name ) noexcept {
			for( const layer_function_t& function : functions )
				if( std::strcmp( function.m_name, name ) == 0 )
					return function.m_function;

			return nullptr;
		}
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
		void* const    library = os::load_library( sdk::module_files::vulkan );
		latency_path_t found   = latency_path_t::client;

		if( library ) {
			found = probe_path( reinterpret_cast< PFN_vkGetInstanceProcAddr >(
			    os::library_symbol( library, "vkGetInstanceProcAddr" ) ) );
			os::free_library( library );
		}

		m_probed.store( found, std::memory_order_relaxed );
		m_probe_done.store( true, std::memory_order_release );
	}

	bool VulkanLayer::place_under( std::uintptr_t renderer ) noexcept {
		void** const slot = image::pe_import( Address{ renderer }, "GetProcAddress" );
		return slot && g_lookup.install( slot, reinterpret_cast< void* >( &FindFunction ) );
	}

	void* __stdcall VulkanLayer::FindFunction( void* module, const char* name ) {
		// the lookup itself goes through the client's own import: under Control Flow Guard a
		// call through a pointer to kernel32's GetProcAddress ends the process.
		void* const found = os::module_export( reinterpret_cast< std::uintptr_t >( module ), name );

		// a name, not an ordinal (which fits in the low word).
		const bool named = reinterpret_cast< std::uintptr_t >( name ) > 0xffff;
		if( !found || !named || std::strcmp( name, "vkGetInstanceProcAddr" ) != 0 )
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

	PFN_vkVoidFunction __stdcall VulkanLayer::GetInstanceProcAddr( VkInstance instance, const char* name ) {
		if( !name )
			return nullptr;

		// the device's functions are asked for here too; they forward
		// whatever device they get.
		const layer_function_t functions[]{
		    layer_function( "vkGetInstanceProcAddr", &GetInstanceProcAddr ),
		    layer_function( "vkCreateInstance", &CreateInstance ),
		    layer_function( "vkDestroyInstance", &DestroyInstance ),
		    layer_function( "vkCreateDevice", &CreateDevice ),
		    layer_function( "vkGetDeviceProcAddr", &GetDeviceProcAddr ),
		    layer_function( "vkDestroyDevice", &DestroyDevice ),
		};
		if( const PFN_vkVoidFunction function = find_function( functions, name ) )
			return function;

		if( const layer_instance_t* own = find_slot( g_instances, instance ) )
			return own->m_next( instance, name );

		// under the renderer, the global functions (no instance) are the loader's.
		const PFN_vkGetInstanceProcAddr loader = g_loader.load( std::memory_order_acquire );
		return !instance && loader ? loader( nullptr, name ) : nullptr;
	}

	PFN_vkVoidFunction __stdcall VulkanLayer::GetDeviceProcAddr( VkDevice device, const char* name ) {
		const layer_device_t* own = find_slot( g_devices, device );
		if( !own || !name )
			return nullptr;

		// every device's presents, for a window's vsync and how its frames end.
		const layer_function_t functions[]{
		    layer_function( "vkGetDeviceProcAddr", &GetDeviceProcAddr ),
		    layer_function( "vkDestroyDevice", &DestroyDevice ),
		    layer_function( "vkCreateSwapchainKHR", &CreateSwapchainKHR ),
		    layer_function( "vkDestroySwapchainKHR", &DestroySwapchainKHR ),
		    layer_function( "vkQueueSubmit2", &QueueSubmit2 ),
		    layer_function( "vkQueuePresentKHR", &QueuePresentKHR ),
		};
		if( const PFN_vkVoidFunction function = find_function( functions, name ) )
			return function;

		// only Reflex rewrites the present ids DXVK waits for.
		if( own->m_made_for == latency_path_t::reflex && std::strcmp( name, "vkWaitForPresentKHR" ) == 0 )
			return reinterpret_cast< PFN_vkVoidFunction >( &WaitForPresentKHR );

		return own->m_next( device, name );
	}

	VkResult __stdcall VulkanLayer::CreateInstance( const void* create_info, const void* allocator,
	                                                VkInstance* instance ) {
		const void* const chain = create_info ? static_cast< const VkBaseInStructure* >( create_info )->pNext : nullptr;
		constexpr auto    type  = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO;
		auto* const       info  = find_link< VkLayerInstanceCreateInfo >( chain, type );

		// the loader's link to the next layer, which this layer moves on by
		// one; under the renderer there is none, and the loader comes next.
		PFN_vkGetInstanceProcAddr next{ };
		if( !info )
			next = g_loader.load( std::memory_order_acquire );
		else if( info->u.pLayerInfo ) {
			next               = info->u.pLayerInfo->pfnNextGetInstanceProcAddr;
			info->u.pLayerInfo = info->u.pLayerInfo->pNext;
		}

		const auto create = next ? next_function< PFN_vkCreateInstance >( next, nullptr, "vkCreateInstance" ) : nullptr;
		if( !create )
			return VK_ERROR_INITIALIZATION_FAILED;

		const VkResult result = create( create_info, allocator, instance );
		if( result != VK_SUCCESS )
			return result;

		const std::lock_guard   lock{ g_layer.m_mutex };
		layer_instance_t* const own = free_slot( g_instances );
		if( !own ) {
			// the instance works, but its devices can't be followed.
			g_layer.m_device_problem.store( "the client's Vulkan layer had no room for another instance",
			                                std::memory_order_release );

			return VK_SUCCESS;
		}

		fill_instance( *own, *instance, next );
		own->m_next_device = info ? nullptr
		                          : next_function< PFN_vkGetDeviceProcAddr >( next, *instance, "vkGetDeviceProcAddr" );
		own->m_key.store( dispatch_key( *instance ), std::memory_order_release );
		g_layer.m_loaded.store( true, std::memory_order_release );

		return VK_SUCCESS;
	}

	void __stdcall VulkanLayer::DestroyInstance( VkInstance instance, const void* allocator ) {
		layer_instance_t* own = find_slot( g_instances, instance );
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

	VkResult __stdcall VulkanLayer::CreateDevice( VkPhysicalDevice physical, const VkDeviceCreateInfo* create_info,
	                                              const void* allocator, VkDevice* device ) {
		if( !create_info )
			return VK_ERROR_INITIALIZATION_FAILED;

		const layer_instance_t* const instance = find_slot( g_instances, physical );
		const next_device_t           next     = next_for_device( *create_info, instance );
		if( !next.m_instance || !next.m_device )
			return VK_ERROR_INITIALIZATION_FAILED;

		const auto create = next_function< PFN_vkCreateDevice >(
		    next.m_instance, instance ? instance->m_instance : nullptr, "vkCreateDevice" );
		if( !create )
			return VK_ERROR_INITIALIZATION_FAILED;

		// a vendor's extensions go on wherever the GPU has them, whatever the
		// rows say: the rows switch the per-frame mode live.
		latency_choice_t choice{ latency_path_t::client, "the client's Vulkan layer missed the game's instance" };
		if( instance )
			choice = choose_latency_path( read_device( *instance, physical, enables_timeline( *create_info ) ) );

		const latency_path_t offers = choice.m_path;
		VendorRequest        request{ *create_info };
		if( choice.m_path != latency_path_t::client )
			request.add( choice.m_path );

		next.hand_on( );
		const VkDeviceCreateInfo* made   = &request.info( );
		VkResult                  result = create( physical, made, allocator, device );
		if( result != VK_SUCCESS && choice.m_path != latency_path_t::client ) {
			// the driver refused what was added: the renderer's own request,
			// through the same link again.
			request.restore( );
			next.hand_on( );
			choice = { latency_path_t::client, "the driver refused the low-latency extension at device creation" };
			made   = create_info;
			result = create( physical, create_info, allocator, device );
		}

		if( result != VK_SUCCESS )
			return result;

		const std::lock_guard lock{ g_layer.m_mutex };
		layer_device_t* const own = free_slot( g_devices );
		if( !own ) {
			// a device this layer can't serve must not be used: its functions
			// couldn't be forwarded.
			g_layer.m_device_problem.store( "the client's Vulkan layer had no room for another device",
			                                std::memory_order_release );

			return VK_ERROR_INITIALIZATION_FAILED;
		}

		// a device made for a vendor path keeps its Present hooks even when
		// a call below fails, so its present ids stay in step.
		start_device( *own, *device, next.m_device );
		own->m_present_wait = waits_for_presents( *made );
		own->m_made_for     = choice.m_path;
		own->m_offers       = offers;
		choice              = ready_path( *own, choice );
		own->m_path.store( choice.m_path, std::memory_order_relaxed );
		own->m_why.store( choice.m_why, std::memory_order_relaxed );

		if( choice.m_path == latency_path_t::client )
			g_layer.m_device_problem.store( choice.m_why, std::memory_order_release );

		own->m_key.store( dispatch_key( *device ), std::memory_order_release );
		return VK_SUCCESS;
	}

	void __stdcall VulkanLayer::DestroyDevice( VkDevice device, const void* allocator ) {
		layer_device_t* own = find_slot( g_devices, device );
		if( !own )
			return;

		// nobody of the client's may be inside it any more.
		layer_device_t* expected = own;
		g_layer.m_active.compare_exchange_strong( expected, nullptr );
		own->m_swapchain.store( 0 );
		g_layer.wait_for_users( );
		g_layer.m_frame_ends.retire( );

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

	VkResult __stdcall VulkanLayer::CreateSwapchainKHR( VkDevice device, const void* create_info,
	                                                    const void* allocator, VkSwapchainKHR* swapchain ) {
		layer_device_t* own = find_slot( g_devices, device );
		if( !own || !own->m_create_swapchain )
			return VK_ERROR_INITIALIZATION_FAILED;

		// Reflex works on swapchains made for it: its structure goes first, and
		// the renderer's own chain comes back as it was.
		auto* const       info = static_cast< VkSwapchainCreateInfoKHR* >( const_cast< void* >( create_info ) );
		const void* const rest = info ? info->pNext : nullptr;
		const bool        add  = info && own->m_made_for == latency_path_t::reflex &&
		                 !find_in_chain< const void >( rest, VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV );
		VkSwapchainLatencyCreateInfoNV latency{ VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV, rest, VK_TRUE };
		if( add )
			info->pNext = &latency;

		const VkResult result = own->m_create_swapchain( device, create_info, allocator, swapchain );

		if( add )
			info->pNext = rest;

		if( result != VK_SUCCESS || !info )
			return result;

		own->m_modes.store( present_modes( *info, rest ), std::memory_order_relaxed );
		own->m_base_mode.store( info->presentMode, std::memory_order_relaxed );

		// everything handed over before the D3D9 Present that made it (or
		// before any, outside one) was shown or never will be.
		const std::uint64_t presenting = presenting_sequence( );
		g_layer.m_handoff.resync( presenting ? presenting : g_layer.m_handoff.next_sequence( ) );
		own->m_swapchain.store( *swapchain );
		g_layer.m_active.store( own );

		if( own->m_path.load( std::memory_order_relaxed ) == latency_path_t::reflex )
			g_layer.apply_sleep_mode( *own, *swapchain );

		return result;
	}

	void __stdcall VulkanLayer::DestroySwapchainKHR( VkDevice device, VkSwapchainKHR swapchain,
	                                                 const void* allocator ) {
		layer_device_t* own = find_slot( g_devices, device );
		if( !own || !own->m_destroy_swapchain )
			return;

		// a client call or the display thread may still hold the old swapchain.
		VkSwapchainKHR expected = swapchain;
		own->m_swapchain.compare_exchange_strong( expected, 0 );
		g_layer.wait_for_users( );
		g_layer.m_frame_ends.retire( );
		own->m_destroy_swapchain( device, swapchain, allocator );
	}

	VkResult __stdcall VulkanLayer::QueueSubmit2( VkQueue queue, std::uint32_t count, const VkSubmitInfo2* submits,
	                                              VkFence fence ) {
		layer_device_t* own = find_slot( g_devices, queue );
		if( !own || !own->m_submit )
			return VK_ERROR_INITIALIZATION_FAILED;

		if( count != 1 || !submits )
			return own->m_submit( queue, count, submits, fence );

		// the copy to the screen's picture waits until the display lets go of it: DXVK's only wait without a value.
		for( std::uint32_t index = 0; index < submits->waitSemaphoreInfoCount; ++index )
			own->m_copied |= submits->pWaitSemaphoreInfos[ index ].value == 0;

		// DXVK counts its submissions on a timeline semaphore.
		for( std::uint32_t index = 0; index < submits->signalSemaphoreInfoCount; ++index ) {
			const VkSemaphoreSubmitInfo& signal = submits->pSignalSemaphoreInfos[ index ];
			if( signal.value )
				own->m_done = { signal.semaphore, signal.value };
		}

		if( !own->m_copied )
			own->m_drawn = own->m_done;

		if( g_layer.m_frame_ends.pacing( ) )
			own->m_submitted_ns = os::steady_ns( );

		if( !g_layer.submits_to_reflex( *own ) )
			return own->m_submit( queue, count, submits, fence );

		// the frame it is for: the one waiting to be presented, or the one after the last.
		const std::uint64_t handed = g_layer.m_handoff.next_frame( );
		const std::uint64_t frame  = handed ? handed : own->m_last_frame + 1;

		if( !own->m_frame_submitted )
			g_layer.marker( *own, frame, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV );

		own->m_frame_submitted = true;

		// NVIDIA's driver counts a submission to the last frame below its id.
		VkSubmitInfo2                  changed = *submits;
		VkLatencySubmissionPresentIdNV id{ VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV, submits->pNext,
		                                   frame_present_id( frame ) + 1 };
		changed.pNext = &id;

		return own->m_submit( queue, count, &changed, fence );
	}

	VkResult __stdcall VulkanLayer::QueuePresentKHR( VkQueue queue, const VkPresentInfoKHR* present ) {
		layer_device_t* own = find_slot( g_devices, queue );
		if( !own || !own->m_present )
			return VK_ERROR_INITIALIZATION_FAILED;

		if( !present || present->swapchainCount != 1 || !present->pSwapchains )
			return own->m_present( queue, present );

		// the game frames this Present shows, handed over by its D3D9 Present.
		const handed_frames_t handed  = g_layer.m_handoff.take( );
		VkPresentInfoKHR      changed = *present;

		WindowVsync vsync{ *present, changed };
		vsync.apply( *own, g_layer.m_window_vsync.load( std::memory_order_relaxed ) );

		if( own->m_made_for == latency_path_t::anti_lag && handed.m_frame )
			g_layer.anti_lag_present( *own, handed.m_frame );

		PresentId id{ *present, changed };
		if( own->m_made_for == latency_path_t::reflex )
			id.use_frame( *own, handed.m_frame );

		FrameEnds::present_t followed{ };
		followed.m_device    = own;
		followed.m_swapchain = present->pSwapchains[ 0 ];
		followed.m_id        = own->m_present_wait && own->m_wait_for_present ? id.value( ) : 0;
		followed.m_frames    = handed;
		followed.m_submitted = own->m_submitted_ns;
		followed.m_vsync     = own->m_last_mode.load( std::memory_order_relaxed ) == VK_PRESENT_MODE_FIFO_KHR;
		if( own->m_wait_semaphores )
			followed.m_done = followed.m_vsync ? own->m_drawn : own->m_done;

		// before the present, which waits for the display when its queue is full.
		g_layer.m_frame_ends.follow( followed );

		g_layer.marker( *own, handed.m_frame, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV );
		g_layer.marker( *own, handed.m_frame, VK_LATENCY_MARKER_PRESENT_START_NV );
		const VkResult result = own->m_present( queue, &changed );
		g_layer.marker( *own, handed.m_frame, VK_LATENCY_MARKER_PRESENT_END_NV );

		id.restore( );
		vsync.restore( );

		own->m_frame_submitted = false;
		if( handed.m_frame )
			own->m_last_frame = handed.m_frame;

		own->m_drawn  = { };
		own->m_copied = false;

		return result;
	}

	VkResult __stdcall VulkanLayer::WaitForPresentKHR( VkDevice device, VkSwapchainKHR swapchain,
	                                                   std::uint64_t present_id, std::uint64_t timeout ) {
		layer_device_t* own = find_slot( g_devices, device );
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

	bool VulkanLayer::device_alive( ) const noexcept {
		for( const layer_device_t& device : g_devices )
			if( device.m_key.load( std::memory_order_acquire ) )
				return true;

		return false;
	}

	std::int32_t VulkanLayer::presented_mode( ) const noexcept {
		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		return device && device->m_swapchain.load( std::memory_order_relaxed )
		           ? device->m_last_mode.load( std::memory_order_relaxed )
		           : -1;
	}

	bool VulkanLayer::window_vsync_possible( ) const noexcept {
		const layer_device_t* device = m_active.load( std::memory_order_acquire );
		return device &&
		       ( device->m_modes.load( std::memory_order_relaxed ) & present_mode_bit( VK_PRESENT_MODE_FIFO_KHR ) );
	}
}
