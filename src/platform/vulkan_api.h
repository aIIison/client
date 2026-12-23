#pragma once

#include "abi.h"

#include <cstdint>

// the few Vulkan declarations the client's layer (vulkan_layer.h) uses,
// written from the public Vulkan specification and its loader-layer
// interface (vk_layer.h) instead of vendoring the headers. names and values
// are the specification's; only what the layer reads or writes is declared.
// VKAPI_CALL is __stdcall on 32-bit Windows and the default elsewhere, which
// is P2SR_STDCALL (os/abi.h).
namespace p2sr::vk {
	using VkResult = std::int32_t;
	using VkBool32 = std::uint32_t;
	using VkFlags  = std::uint32_t;

	constexpr VkResult VK_SUCCESS                     = 0;
	constexpr VkResult VK_TIMEOUT                     = 2;
	constexpr VkResult VK_ERROR_INITIALIZATION_FAILED = -3;
	constexpr VkResult VK_SUBOPTIMAL_KHR              = 1000001003;
	constexpr VkBool32 VK_TRUE                        = 1;
	constexpr VkBool32 VK_FALSE                       = 0;

	// dispatchable handles are pointers; the rest are 64-bit on every platform.
	struct VkInstance_T;
	struct VkPhysicalDevice_T;
	struct VkDevice_T;
	struct VkQueue_T;
	using VkInstance       = VkInstance_T*;
	using VkPhysicalDevice = VkPhysicalDevice_T*;
	using VkDevice         = VkDevice_T*;
	using VkQueue          = VkQueue_T*;
	using VkSwapchainKHR   = std::uint64_t;
	using VkSemaphore      = std::uint64_t;

	enum VkStructureType : std::int32_t {
		VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO                          = 3,
		VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO                       = 9,
		VK_STRUCTURE_TYPE_APPLICATION_INFO                            = 0,
		VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO                        = 1,
		VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO                 = 47,
		VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO                   = 48,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES         = 51,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2                  = 1000059000,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES = 1000207000,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR   = 1000248000,
		VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO                  = 1000207002,
		VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO                         = 1000207004,
		VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR                   = 1000001000,
		VK_STRUCTURE_TYPE_PRESENT_INFO_KHR                            = 1000001001,
		VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_KHR     = 1000275002,
		VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR             = 1000275003,
		VK_STRUCTURE_TYPE_PRESENT_ID_KHR                              = 1000294000,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR     = 1000294001,
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD       = 1000476000,
		VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD                           = 1000476001,
		VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD              = 1000476002,
		VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR                            = 1000479001,
		VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV                  = 1000505000,
		VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV                       = 1000505001,
		VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV                  = 1000505002,
		VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV                  = 1000505003,
		VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV             = 1000505004,
		VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV            = 1000505007,
	};

	enum VkPresentModeKHR : std::int32_t {
		VK_PRESENT_MODE_IMMEDIATE_KHR    = 0,
		VK_PRESENT_MODE_MAILBOX_KHR      = 1,
		VK_PRESENT_MODE_FIFO_KHR         = 2,
		VK_PRESENT_MODE_FIFO_RELAXED_KHR = 3,
	};

	enum VkLatencyMarkerNV : std::int32_t {
		VK_LATENCY_MARKER_SIMULATION_START_NV   = 0,
		VK_LATENCY_MARKER_SIMULATION_END_NV     = 1,
		VK_LATENCY_MARKER_RENDERSUBMIT_START_NV = 2,
		VK_LATENCY_MARKER_RENDERSUBMIT_END_NV   = 3,
		VK_LATENCY_MARKER_PRESENT_START_NV      = 4,
		VK_LATENCY_MARKER_PRESENT_END_NV        = 5,
		VK_LATENCY_MARKER_INPUT_SAMPLE_NV       = 6,
	};

	enum VkAntiLagModeAMD : std::int32_t {
		VK_ANTI_LAG_MODE_DRIVER_CONTROL_AMD = 0,
		VK_ANTI_LAG_MODE_ON_AMD             = 1,
		VK_ANTI_LAG_MODE_OFF_AMD            = 2,
	};

	enum VkAntiLagStageAMD : std::int32_t {
		VK_ANTI_LAG_STAGE_INPUT_AMD   = 0,
		VK_ANTI_LAG_STAGE_PRESENT_AMD = 1,
	};

	constexpr std::int32_t VK_SEMAPHORE_TYPE_TIMELINE = 1;

	using PFN_vkVoidFunction = void( P2SR_STDCALL* )( );

	struct VkBaseInStructure {
		VkStructureType          sType;
		const VkBaseInStructure* pNext;
	};

	struct VkBaseOutStructure {
		VkStructureType     sType;
		VkBaseOutStructure* pNext;
	};

	struct VkExtensionProperties {
		char          extensionName[ 256 ];
		std::uint32_t specVersion;
	};

	// the head of VkPhysicalDeviceProperties: the rest (limits) is read into
	// a large enough buffer and ignored.
	// the probe's own instance (vulkan_layer.cpp, start_latency_probe).
	struct VkApplicationInfo {
		VkStructureType sType;
		const void*     pNext;
		const char*     pApplicationName;
		std::uint32_t   applicationVersion;
		const char*     pEngineName;
		std::uint32_t   engineVersion;
		std::uint32_t   apiVersion;
	};

	struct VkInstanceCreateInfo {
		VkStructureType          sType;
		const void*              pNext;
		std::uint32_t            flags;
		const VkApplicationInfo* pApplicationInfo;
		std::uint32_t            enabledLayerCount;
		const char* const*       ppEnabledLayerNames;
		std::uint32_t            enabledExtensionCount;
		const char* const*       ppEnabledExtensionNames;
	};

	struct VkPhysicalDevicePropertiesHead {
		std::uint32_t apiVersion;
		std::uint32_t driverVersion;
		std::uint32_t vendorID;
		std::uint32_t deviceID;
		std::int32_t  deviceType;
		char          deviceName[ 256 ];
	};

	struct VkDeviceCreateInfo {
		VkStructureType    sType;
		const void*        pNext;
		VkFlags            flags;
		std::uint32_t      queueCreateInfoCount;
		const void*        pQueueCreateInfos;
		std::uint32_t      enabledLayerCount;
		const char* const* ppEnabledLayerNames;
		std::uint32_t      enabledExtensionCount;
		const char* const* ppEnabledExtensionNames;
		const void*        pEnabledFeatures;
	};

	struct VkPhysicalDeviceFeatures2Head {
		VkStructureType sType;
		void*           pNext;
	};

	// VkPhysicalDeviceVulkan12Features up to timelineSemaphore, its 38th flag.
	struct VkPhysicalDeviceVulkan12FeaturesHead {
		VkStructureType sType;
		void*           pNext;
		VkBool32        before_timeline[ 37 ];
		VkBool32        timelineSemaphore;
	};

	// the one-flag feature structures share this shape: the timeline
	// semaphore, present id and anti-lag features.
	struct VkPhysicalDeviceFlagFeature {
		VkStructureType sType;
		void*           pNext;
		VkBool32        enabled;
	};

	struct VkSwapchainCreateInfoKHRHead {
		VkStructureType sType;
		const void*     pNext;
	};

	// the whole VkSwapchainCreateInfoKHR, for its present mode: the 64-bit
	// handles align as each OS's C ABI says, as in the real header.
	struct VkSwapchainCreateInfoKHR {
		VkStructureType      sType;
		const void*          pNext;
		VkFlags              flags;
		std::uint64_t        surface;
		std::uint32_t        minImageCount;
		std::int32_t         imageFormat;
		std::int32_t         imageColorSpace;
		std::uint32_t        imageExtent[ 2 ];
		std::uint32_t        imageArrayLayers;
		VkFlags              imageUsage;
		std::int32_t         imageSharingMode;
		std::uint32_t        queueFamilyIndexCount;
		const std::uint32_t* pQueueFamilyIndices;
		std::int32_t         preTransform;
		std::int32_t         compositeAlpha;
		VkPresentModeKHR     presentMode;
		VkBool32             clipped;
		VkSwapchainKHR       oldSwapchain;
	};

	struct VkPresentInfoKHR {
		VkStructureType       sType;
		const void*           pNext;
		std::uint32_t         waitSemaphoreCount;
		const VkSemaphore*    pWaitSemaphores;
		std::uint32_t         swapchainCount;
		const VkSwapchainKHR* pSwapchains;
		const std::uint32_t*  pImageIndices;
		VkResult*             pResults;
	};

	struct VkPresentIdKHR {
		VkStructureType      sType;
		const void*          pNext;
		std::uint32_t        swapchainCount;
		const std::uint64_t* pPresentIds;
	};

	struct VkSwapchainPresentModeInfoKHR {
		VkStructureType         sType;
		const void*             pNext;
		std::uint32_t           swapchainCount;
		const VkPresentModeKHR* pPresentModes;
	};

	struct VkSwapchainPresentModesCreateInfoKHR {
		VkStructureType         sType;
		const void*             pNext;
		std::uint32_t           presentModeCount;
		const VkPresentModeKHR* pPresentModes;
	};

	struct VkSwapchainLatencyCreateInfoNV {
		VkStructureType sType;
		const void*     pNext;
		VkBool32        latencyModeEnable;
	};

	struct VkLatencySleepModeInfoNV {
		VkStructureType sType;
		const void*     pNext;
		VkBool32        lowLatencyMode;
		VkBool32        lowLatencyBoost;
		std::uint32_t   minimumIntervalUs;
	};

	struct VkLatencySleepInfoNV {
		VkStructureType sType;
		const void*     pNext;
		VkSemaphore     signalSemaphore;
		std::uint64_t   value;
	};

	struct VkSetLatencyMarkerInfoNV {
		VkStructureType   sType;
		const void*       pNext;
		std::uint64_t     presentID;
		VkLatencyMarkerNV marker;
	};

	struct VkLatencyTimingsFrameReportNV {
		VkStructureType sType;
		void*           pNext;
		std::uint64_t   presentID;
		std::uint64_t   inputSampleTimeUs;
		std::uint64_t   simStartTimeUs;
		std::uint64_t   simEndTimeUs;
		std::uint64_t   renderSubmitStartTimeUs;
		std::uint64_t   renderSubmitEndTimeUs;
		std::uint64_t   presentStartTimeUs;
		std::uint64_t   presentEndTimeUs;
		std::uint64_t   driverStartTimeUs;
		std::uint64_t   driverEndTimeUs;
		std::uint64_t   osRenderQueueStartTimeUs;
		std::uint64_t   osRenderQueueEndTimeUs;
		std::uint64_t   gpuRenderStartTimeUs;
		std::uint64_t   gpuRenderEndTimeUs;
	};

	struct VkGetLatencyMarkerInfoNV {
		VkStructureType                sType;
		const void*                    pNext;
		std::uint32_t                  timingCount;
		VkLatencyTimingsFrameReportNV* pTimings;
	};

	struct VkAntiLagPresentationInfoAMD {
		VkStructureType   sType;
		void*             pNext;
		VkAntiLagStageAMD stage;
		std::uint64_t     frameIndex;
	};

	struct VkAntiLagDataAMD {
		VkStructureType                     sType;
		const void*                         pNext;
		VkAntiLagModeAMD                    mode;
		std::uint32_t                       maxFPS;
		const VkAntiLagPresentationInfoAMD* pPresentationInfo;
	};

	struct VkSemaphoreTypeCreateInfo {
		VkStructureType sType;
		const void*     pNext;
		std::int32_t    semaphoreType;
		std::uint64_t   initialValue;
	};

	struct VkSemaphoreCreateInfo {
		VkStructureType sType;
		const void*     pNext;
		VkFlags         flags;
	};

	struct VkSemaphoreWaitInfo {
		VkStructureType      sType;
		const void*          pNext;
		VkFlags              flags;
		std::uint32_t        semaphoreCount;
		const VkSemaphore*   pSemaphores;
		const std::uint64_t* pValues;
	};

	// the loader-layer interface (vk_layer.h).
	using PFN_vkGetInstanceProcAddr = PFN_vkVoidFunction( P2SR_STDCALL* )( VkInstance, const char* );
	using PFN_vkGetDeviceProcAddr   = PFN_vkVoidFunction( P2SR_STDCALL* )( VkDevice, const char* );

	enum VkNegotiateLayerStructType : std::int32_t {
		LAYER_NEGOTIATE_INTERFACE_STRUCT = 1,
	};

	struct VkNegotiateLayerInterface {
		VkNegotiateLayerStructType sType;
		void*                      pNext;
		std::uint32_t              loaderLayerInterfaceVersion;
		PFN_vkGetInstanceProcAddr  pfnGetInstanceProcAddr;
		PFN_vkGetDeviceProcAddr    pfnGetDeviceProcAddr;
		void*                      pfnGetPhysicalDeviceProcAddr;
	};

	enum VkLayerFunction : std::int32_t {
		VK_LAYER_LINK_INFO = 0,
	};

	struct VkLayerInstanceLink {
		VkLayerInstanceLink*      pNext;
		PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
		void*                     pfnNextGetPhysicalDeviceProcAddr;
	};

	struct VkLayerInstanceCreateInfo {
		VkStructureType sType;
		const void*     pNext;
		VkLayerFunction function;
		union {
			VkLayerInstanceLink* pLayerInfo;
		} u;
	};

	struct VkLayerDeviceLink {
		VkLayerDeviceLink*        pNext;
		PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
		PFN_vkGetDeviceProcAddr   pfnNextGetDeviceProcAddr;
	};

	struct VkLayerDeviceCreateInfo {
		VkStructureType sType;
		const void*     pNext;
		VkLayerFunction function;
		union {
			VkLayerDeviceLink* pLayerInfo;
		} u;
	};

	// the instance and device functions the layer calls down to.
	using PFN_vkCreateInstance  = VkResult( P2SR_STDCALL* )( const void* create_info, const void* allocator,
                                                            VkInstance* instance );
	using PFN_vkDestroyInstance = void( P2SR_STDCALL* )( VkInstance, const void* allocator );
	using PFN_vkCreateDevice    = VkResult( P2SR_STDCALL* )( VkPhysicalDevice, const VkDeviceCreateInfo*,
                                                          const void* allocator, VkDevice* device );
	using PFN_vkDestroyDevice   = void( P2SR_STDCALL* )( VkDevice, const void* allocator );
	using PFN_vkEnumerateDeviceExtensionProperties = VkResult( P2SR_STDCALL* )(
	    VkPhysicalDevice, const char* layer, std::uint32_t* count, VkExtensionProperties* properties );
	using PFN_vkGetPhysicalDeviceProperties = void( P2SR_STDCALL* )( VkPhysicalDevice, void* properties );
	using PFN_vkEnumeratePhysicalDevices    = VkResult( P2SR_STDCALL* )( VkInstance, std::uint32_t* count,
                                                                      VkPhysicalDevice* devices );
	using PFN_vkGetPhysicalDeviceFeatures2  = void( P2SR_STDCALL* )( VkPhysicalDevice, void* features );
	using PFN_vkCreateSwapchainKHR          = VkResult( P2SR_STDCALL* )( VkDevice, const void* create_info,
                                                                const void* allocator, VkSwapchainKHR* swapchain );
	using PFN_vkDestroySwapchainKHR         = void( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR, const void* allocator );
	using PFN_vkQueuePresentKHR             = VkResult( P2SR_STDCALL* )( VkQueue, const VkPresentInfoKHR* );
	using PFN_vkWaitForPresentKHR     = VkResult( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR, std::uint64_t present_id,
                                                               std::uint64_t timeout );
	using PFN_vkCreateSemaphore       = VkResult( P2SR_STDCALL* )( VkDevice, const VkSemaphoreCreateInfo*,
                                                             const void* allocator, VkSemaphore* semaphore );
	using PFN_vkDestroySemaphore      = void( P2SR_STDCALL* )( VkDevice, VkSemaphore, const void* allocator );
	using PFN_vkWaitSemaphores        = VkResult( P2SR_STDCALL* )( VkDevice, const VkSemaphoreWaitInfo*,
                                                            std::uint64_t timeout );
	using PFN_vkSetLatencySleepModeNV = VkResult( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR,
	                                                               const VkLatencySleepModeInfoNV* );
	using PFN_vkLatencySleepNV     = VkResult( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR, const VkLatencySleepInfoNV* );
	using PFN_vkSetLatencyMarkerNV = void( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR, const VkSetLatencyMarkerInfoNV* );
	using PFN_vkGetLatencyTimingsNV = void( P2SR_STDCALL* )( VkDevice, VkSwapchainKHR, VkGetLatencyMarkerInfoNV* );
	using PFN_vkAntiLagUpdateAMD    = void( P2SR_STDCALL* )( VkDevice, const VkAntiLagDataAMD* );

	// the extensions, as the specification names them.
	constexpr const char* nv_low_latency2_name      = "VK_NV_low_latency2";
	constexpr const char* khr_present_id_name       = "VK_KHR_present_id";
	constexpr const char* khr_present_wait_name     = "VK_KHR_present_wait";
	constexpr const char* amd_anti_lag_name         = "VK_AMD_anti_lag";
	constexpr const char* khr_swapchain_maint1_name = "VK_KHR_swapchain_maintenance1";
	constexpr const char* ext_swapchain_maint1_name = "VK_EXT_swapchain_maintenance1";
}
