#pragma once

#include "abi.h"

#include <cstdint>

// the few Vulkan declarations the client's layer (vulkan_layer.h) uses, written from the public
// Vulkan specification and its loader-layer interface (vk_layer.h) instead of vendoring the
// headers. names and values are the specification's. its VKAPI_CALL is __stdcall (os/abi.h).
namespace p2sr::vk {
	using VkResult = std::int32_t;
	using VkBool32 = std::uint32_t;
	using VkFlags  = std::uint32_t;

	inline constexpr VkResult VK_SUCCESS                     = 0;
	inline constexpr VkResult VK_TIMEOUT                     = 2;
	inline constexpr VkResult VK_ERROR_INITIALIZATION_FAILED = -3;
	inline constexpr VkResult VK_SUBOPTIMAL_KHR              = 1000001003;
	inline constexpr VkBool32 VK_TRUE                        = 1;
	inline constexpr VkBool32 VK_FALSE                       = 0;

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
	using VkFence          = std::uint64_t;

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
		VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV            = 1000505005,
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

	inline constexpr std::int32_t VK_SEMAPHORE_TYPE_TIMELINE = 1;

	using PFN_vkVoidFunction = void( __stdcall* )( );

	struct VkBaseInStructure {
		VkStructureType          sType;
		const VkBaseInStructure* pNext;
	};

	struct VkExtensionProperties {
		char          extensionName[ 256 ];
		std::uint32_t specVersion;
	};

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

	inline constexpr std::int32_t VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU = 2;

	// the head of VkPhysicalDeviceProperties; the rest is the limits.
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

	// the shape the one-flag feature structures share: the timeline semaphore, present id,
	// present wait and anti-lag features.
	struct VkPhysicalDeviceFlagFeature {
		VkStructureType sType;
		void*           pNext;
		VkBool32        enabled;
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

	struct VkSemaphoreSubmitInfo {
		VkStructureType sType;
		const void*     pNext;
		VkSemaphore     semaphore;
		std::uint64_t   value;
		std::uint64_t   stageMask;
		std::uint32_t   deviceIndex;
	};

	struct VkSubmitInfo2 {
		VkStructureType              sType;
		const void*                  pNext;
		VkFlags                      flags;
		std::uint32_t                waitSemaphoreInfoCount;
		const VkSemaphoreSubmitInfo* pWaitSemaphoreInfos;
		std::uint32_t                commandBufferInfoCount;
		const void*                  pCommandBufferInfos;
		std::uint32_t                signalSemaphoreInfoCount;
		const VkSemaphoreSubmitInfo* pSignalSemaphoreInfos;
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

	struct VkLatencySubmissionPresentIdNV {
		VkStructureType sType;
		const void*     pNext;
		std::uint64_t   presentID;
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
	using PFN_vkGetInstanceProcAddr = PFN_vkVoidFunction( __stdcall* )( VkInstance, const char* );
	using PFN_vkGetDeviceProcAddr   = PFN_vkVoidFunction( __stdcall* )( VkDevice, const char* );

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
	using PFN_vkCreateInstance                     = VkResult( __stdcall* )( const void* create_info, const void* allocator, VkInstance* instance );
	using PFN_vkDestroyInstance                    = void( __stdcall* )( VkInstance, const void* allocator );
	using PFN_vkCreateDevice                       = VkResult( __stdcall* )( VkPhysicalDevice, const VkDeviceCreateInfo*, const void* allocator, VkDevice* device );
	using PFN_vkDestroyDevice                      = void( __stdcall* )( VkDevice, const void* allocator );
	using PFN_vkEnumerateDeviceExtensionProperties = VkResult( __stdcall* )( VkPhysicalDevice, const char* layer, std::uint32_t* count, VkExtensionProperties* properties );
	using PFN_vkGetPhysicalDeviceProperties        = void( __stdcall* )( VkPhysicalDevice, void* properties );
	using PFN_vkEnumeratePhysicalDevices           = VkResult( __stdcall* )( VkInstance, std::uint32_t* count, VkPhysicalDevice* devices );
	using PFN_vkGetPhysicalDeviceFeatures2         = void( __stdcall* )( VkPhysicalDevice, void* features );
	using PFN_vkCreateSwapchainKHR                 = VkResult( __stdcall* )( VkDevice, const void* create_info, const void* allocator, VkSwapchainKHR* swapchain );
	using PFN_vkDestroySwapchainKHR                = void( __stdcall* )( VkDevice, VkSwapchainKHR, const void* allocator );
	using PFN_vkQueueSubmit2                       = VkResult( __stdcall* )( VkQueue, std::uint32_t count, const VkSubmitInfo2* submits, VkFence fence );
	using PFN_vkQueuePresentKHR                    = VkResult( __stdcall* )( VkQueue, const VkPresentInfoKHR* );
	using PFN_vkWaitForPresentKHR                  = VkResult( __stdcall* )( VkDevice, VkSwapchainKHR, std::uint64_t present_id, std::uint64_t timeout );
	using PFN_vkCreateSemaphore                    = VkResult( __stdcall* )( VkDevice, const VkSemaphoreCreateInfo*, const void* allocator, VkSemaphore* semaphore );
	using PFN_vkDestroySemaphore                   = void( __stdcall* )( VkDevice, VkSemaphore, const void* allocator );
	using PFN_vkWaitSemaphores                     = VkResult( __stdcall* )( VkDevice, const VkSemaphoreWaitInfo*, std::uint64_t timeout );
	using PFN_vkSetLatencySleepModeNV              = VkResult( __stdcall* )( VkDevice, VkSwapchainKHR, const VkLatencySleepModeInfoNV* );
	using PFN_vkLatencySleepNV                     = VkResult( __stdcall* )( VkDevice, VkSwapchainKHR, const VkLatencySleepInfoNV* );
	using PFN_vkSetLatencyMarkerNV                 = void( __stdcall* )( VkDevice, VkSwapchainKHR, const VkSetLatencyMarkerInfoNV* );
	using PFN_vkGetLatencyTimingsNV                = void( __stdcall* )( VkDevice, VkSwapchainKHR, VkGetLatencyMarkerInfoNV* );
	using PFN_vkAntiLagUpdateAMD                   = void( __stdcall* )( VkDevice, const VkAntiLagDataAMD* );

	// Vulkan 1.3: timeline semaphores are core there.
	inline constexpr std::uint32_t VK_API_VERSION_1_3{ ( 1u << 22 ) | ( 3u << 12 ) };

	// the extensions, as the specification names them.
	inline constexpr const char* VK_NV_LOW_LATENCY_2_EXTENSION_NAME = "VK_NV_low_latency2";
	inline constexpr const char* VK_KHR_PRESENT_ID_EXTENSION_NAME   = "VK_KHR_present_id";
	inline constexpr const char* VK_KHR_PRESENT_WAIT_EXTENSION_NAME = "VK_KHR_present_wait";
	inline constexpr const char* VK_AMD_ANTI_LAG_EXTENSION_NAME     = "VK_AMD_anti_lag";
}
