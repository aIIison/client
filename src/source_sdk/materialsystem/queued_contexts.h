#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"
#include "materialsystem/material_system.h"
#include "signature.h"
#include "tier1/memory_stack.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// how the material system records a frame in one context while a job replays the frame before it: what the frame-queue
// ring (fixes/fps/queued_frames) works with (docs/re/fixes.md, "The layout").
namespace p2sr::sdk {

	class CJob;

	// the shader API, for the one question EndFrame asks it.
	class CShaderAPI final : public Interface {
	public:
		union {
			// whether it lets the material system use threads. the name is ours.
			Virtual< bool( ), 143 > threading_allowed;
		};
	};
	static_assert( sizeof( CShaderAPI ) == 1, "nothing may stand before a Virtual" );

	// a render context that records a frame's calls for a job to replay.
	class CMatQueuedRenderContext final : public Interface {
	public:
		static constexpr std::size_t size{ os::linux_build ? 0x2a0 : 0x2b8 };

		union {
			// what EndFrame runs on the context it recorded into. the name is ours.
			Virtual< void( ), 221 > end_frame_hook;

			// the queue its own calls go to, not GetCallQueue's external one. the name is ours.
			Virtual< void*( ), 225 > own_call_queue;
		};

		// its constructor. GCC has it inside IMaterialSystem::CreateRenderContext, which makes one there.
		static inline Function< void*( void* memory ) > construct{
		    material_system,
		    "56 57 8B F1 E8 ? ? ? ? 8D 8E F0 01 00 00 C7 06 ? ? ? ? C7 46 04 ? ? ? ? E8 ? ? ? ? 0F 57 C0 33 FF F3 0F "
		    "11 86 50 02 00 00",
		    on_linux( nullptr ) };

		// its call queue's. it is reserved when the context is made, and only its destructor lets it go.
		CMemoryStack* call_stack( ) noexcept {
			return &field< CMemoryStack >( 0x1f8 );
		}
	};
	static_assert( sizeof( CMatQueuedRenderContext ) == 1, "nothing may stand before a Virtual" );

	// what is behind IMaterialSystem: its state around the two queued contexts.
	class CMaterialSystem final : public IMaterialSystem {
	public:
		static inline Function< void( CMaterialSystem* materials ) > EndFrame{
		    material_system,
		    "55 8B EC 83 EC 0C 56 8B F1 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 90 00 02 00 00 8B CE FF D2 84 C0 "
		    "0F 84",
		    on_linux( "55 89 E5 57 56 53 83 EC 2C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? "
		              "0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0" ) };

		// it also moves on to the other of the two render data stacks.
		static inline Function< void( CMaterialSystem* materials, float frame_time ) > BeginFrame{
		    material_system,
		    "55 8B EC 83 EC 0C 57 8B F9 FF 15 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 07 8B 90 00 02 00 00 8B CF FF D2 84 C0 "
		    "0F 85",
		    on_linux( "55 89 E5 57 56 53 83 EC 1C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? "
		              "0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0" ) };

		// empties the queue and renders without it from then on. a save, a load or a config change calls it outside
		// EndFrame. it returns at once when there is no queue, and ends the game on any thread but the main one.
		static inline Function< void( CMaterialSystem* materials ) > ForceSingleThreaded{
		    material_system,
		    "57 8B F9 FF 15 ? ? ? ? | 84 C0 75 0E 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 04 8B 07 8B 50 38 8B CF FF D2 85 C0 "
		    "0F 84 ? ? ? ? 8B 8F BC 2B 00 00",
		    on_linux( "57 56 53 83 EC 10 | 8B 74 24 20 E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 40 38 3D ? ? ? ? 0F 85 "
		              "? ? ? ? 8B 86 74 2A 00 00" ) };

		// the render data that queued calls point to (bone matrices, decals), in LockRenderData, or on Linux in its
		// allocator: 1 is which of the CMemoryStacks is in use, 2 the first of them. the engine has two.
		static constexpr Signature render_data{
		    material_system,
		    "55 8B EC 51 A1 [1: ? ? ? ?] 53 56 8D 34 80 8B 04 F5 ? ? ? ? 89 4D FC 8B 4D 08 8D 34 F5 [2: ? ? ? ?] 3B "
		    "C8 0F 46 C8",
		    on_linux( "55 57 56 53 83 EC 0C 8B 35 [1: ? ? ? ?] 8B 54 24 24 8B 6C 24 20 89 F0 C1 E0 05 8D 88 "
		              "[2: ? ? ? ?] 8B B8 ? ? ? ? 8B 59 1C" ) };

		// what lies after the two stacks, which a third one can use: on Windows a path that is only read while the
		// first context is made, on Linux the count of out-of-memory warnings and bytes that nothing refers to.
		static constexpr std::size_t bytes_after_stacks{ os::linux_build ? 0x20 : 0x104 };

		void* hardware_context( ) noexcept {
			return &field< std::uint8_t >( os::linux_build ? 0x22f0 : 0x22f4 );
		}

		// 0 or 1.
		CMatQueuedRenderContext* queued_context( int index ) noexcept {
			constexpr std::ptrdiff_t first{ os::linux_build ? 0x2530 : 0x2534 };
			constexpr auto           size = static_cast< std::ptrdiff_t >( CMatQueuedRenderContext::size );

			return &field< CMatQueuedRenderContext >( first + index * size );
		}

		// the one of the two that is recorded into.
		int& current_context_index( ) noexcept {
			return field< int >( os::linux_build ? 0x2a70 : 0x2aa4 );
		}

		// as mat_queue_mode counts them.
		int thread_mode( ) noexcept {
			return field< int >( os::linux_build ? 0x2a74 : 0x2aa8 );
		}

		int default_thread_mode( ) noexcept {
			return field< int >( os::linux_build ? 0x2a78 : 0x2aac );
		}

		std::uint8_t& in_end_frame( ) noexcept {
			return field< std::uint8_t >( os::linux_build ? 0x2b7f : 0x2bb3 );
		}

		bool force_single_threaded( ) noexcept {
			return field< std::uint8_t >( os::linux_build ? 0x2b80 : 0x2bb4 ) != 0;
		}

		bool threading_allowed( ) noexcept {
			return field< std::uint8_t >( os::linux_build ? 0x2b81 : 0x2bb5 ) != 0;
		}

		CJob*& m_pActiveAsyncJob( ) noexcept {
			return field< CJob* >( os::linux_build ? 0x2b8c : 0x2bbc );
		}

		int pending_deletions( ) noexcept {
			return field< int >( os::linux_build ? 0x2b9c : 0x2bcc );
		}
	};
	static_assert( sizeof( CMaterialSystem ) == 1, "nothing may stand before a Virtual" );

}
