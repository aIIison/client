#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "materialsystem/material_system.h"
#include "signature.h"
#include "tier1/memory_stack.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// how the material system records a frame in one context while a job replays the frame before it: what the frame-queue
// ring (fixes/fps/queued_frames) works with (docs/re/fixes.md, "What EndFrame uses").
namespace p2sr::sdk {

	class CJob;
	class CMaterialSystem;
	class IThreadPool;

	// the shader API, for what EndFrame asks and tells it. the names are ours.
	class CShaderAPI final : public Interface {
	public:
		union {
			// whether it lets the material system use threads.
			Virtual< bool( ), 143 > threading_allowed;

			// what MSVC's EndFrame puts around the calls of each frame.
			Virtual< void( ), 211, windows_only > begin_frame_calls;
			Virtual< void( ), 212, windows_only > end_frame_calls;
		};
	};
	static_assert( sizeof( CShaderAPI ) == 1, "nothing may stand before a Virtual" );

	inline constexpr Global< CShaderAPI* > g_pShaderAPI{
	    material_system,
	    "[? ? ? ?] 8B 11 8B 86 48",
	    "8B 1D [? ? ? ?] 8B 03 8B B0",
	};

	// the queue that a render context's own calls go to.
	class CMatCallQueue {
	public:
		// queues a call of a method of the shader API. GCC has it inside others.
		static inline Method< void( CMatCallQueue* queue, CShaderAPI* shader_api, void* method ) > QueueCall{
		    material_system,
		    "D2 8B C8 [E8 ? ? ? ?] EB",
		    nullptr,
		};
	};

	// a render context that records a frame's calls for a job to replay.
	class CMatQueuedRenderContext final : public Interface {
	public:
		static constexpr std::size_t size{ os::linux_build ? 0x2a0 : 0x2b8 };

		union {
			// what EndFrame runs on the context it recorded into. the name is ours.
			Virtual< void( ), 221 > end_frame_hook;

			// the queue its own calls go to, not GetCallQueue's external one. the name is ours.
			Virtual< CMatCallQueue*( ), 225 > own_call_queue;
		};

		// its constructor. GCC has it inside IMaterialSystem::CreateRenderContext, which makes one there.
		static inline Method< void*( void* memory ) > construct{
		    material_system,
		    "56 57 8B F1 E8 ? ? ? ? 8D",
		    nullptr,
		};
		static inline Method< void( void* context, CMaterialSystem* materials, void* hardware_context ) > Init{
		    material_system,
		    "55 8B EC 53 56 57 8B F9 E8",
		    nullptr,
		};
		static inline Method< void( CMatQueuedRenderContext* context ) > Shutdown{
		    material_system,
		    "56 57 8B F1 33 FF 39 BE 38",
		    "53 83 EC 08 8B 5C 24 10 8B 83 30",
		};

		// starts to record, with the state of the context that was recorded before it.
		static inline Method< void( CMatQueuedRenderContext* context, CMatQueuedRenderContext* recorded ) > BeginQueue{
		    material_system,
		    "55 8B EC 56 57 8B 7D 08 8B F1 85 FF 75",
		    "56 53 83 EC 04 8B 74 24 14 8B 5C 24 10 85 F6 74 6F",
		};

		// stops, and replays what was recorded on this thread when asked to.
		static inline Method< void( CMatQueuedRenderContext* context, bool replay ) > EndQueue{
		    material_system,
		    "55 8B EC 53 33 DB 56 8B F1 38",
		    "56 53 83 EC 04 80 7C",
		};

		// its call queue's. it is reserved when the context is made, and only its destructor lets it go.
		CMemoryStack* call_stack( ) noexcept {
			return &field< CMemoryStack >( 0x1f8 );
		}
	};
	static_assert( sizeof( CMatQueuedRenderContext ) == 1, "nothing may stand before a Virtual" );

	// what is behind IMaterialSystem: its state around the two queued contexts.
	class CMaterialSystem final : public IMaterialSystem {
	public:
		static inline Method< void( CMaterialSystem* materials ) > EndFrame{
		    material_system,
		    "55 8B EC 83 EC 0C 56 8B F1 FF",
		    "55 89 E5 57 56 53 83 EC 2C 8B 75 08 E8 ? ? ? ? 84 C0 74 1E 8B 06 8B 80 00 02 00 00 3D ? ? ? ? 0F 85 ? ? ? ? 0F B6 86 7F 2B 00 00 84 C0",
		};

		// it also moves on to the other of the two render data stacks.
		static inline Method< void( CMaterialSystem* materials, float frame_time ) > BeginFrame{
		    material_system,
		    "55 8B EC 83 EC 0C 57",
		    "55 89 E5 57 56 53 83 EC 1C 8B 75 08 E8",
		};

		// empties the queue and renders without it from then on. a save, a load or a config change calls it outside
		// EndFrame. it returns at once when there is no queue, and ends the game on any thread but the main one.
		static inline Method< void( CMaterialSystem* materials ) > ForceSingleThreaded{
		    material_system,
		    "57 8B F9 FF 15 ? ? ? ? | 84 C0 75",
		    "57 56 53 83 EC 10 | 8B 74 24 20 E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 8B 06 8B 40 38 3D ? ? ? ? 0F 85 ? ? ? ? 8B 86 74 2A 00 00",
		};

		// what a frame's job runs: the replay of that context.
		static inline Method< void( CMaterialSystem* materials, CMatQueuedRenderContext* context ) > ThreadExecute{
		    material_system,
		    "55 8B EC 53 56 57 8B F1 FF",
		    "56 53 BB ? ? ? ? 81 C3 79 DC",
		};

		// GCC's build: its own pool of one thread for those jobs, which it makes when it is first asked for. MSVC's
		// gives them to g_pThreadPool. the name is ours.
		static inline Method< IThreadPool*( CMaterialSystem* materials ) > job_pool{
		    material_system,
		    nullptr,
		    "53 81 EC 28 01 00 00 8B 9C 24 30 01 00 00 8B",
		};

		// code that asks for this thread's render context. MSVC: 1 is the variable with the index of TlsGetValue. GCC:
		// 1 is the address of the next instruction, 2 how far the GOT is from there, and 3 how far tls_get_addr's index
		// entry is from that.
		static constexpr Signature thread_context{
		    material_system,
		    "56 57 8B F9 B9 [1: ? ? ? ?]",
		    "24 14 BB [1: ? ? ? ?] 81 C3 [2: ? ? ? ?] 8D 04 1D [3: ? ? ? ?]",
		};

		// that variable, or that entry. null when it isn't found.
		static Address thread_context_index( ) {
			const found_signature_t code  = thread_context.find( );
			const Address           index = code.mark( 1 ).lead( );

			return os::linux_build ? index.add( code.mark( 2 ).value< std::int32_t >( ) + code.mark( 3 ).value< std::int32_t >( ) )
			                       : index;
		}

		// the render data that queued calls point to (bone matrices, decals), in LockRenderData, or on Linux in its
		// allocator: 1 is which of the CMemoryStacks is in use, 2 the first of them. the engine has two.
		static constexpr Signature render_data{
		    material_system,
		    "[1: ? ? ? ?] 53 56 8D 34 80 8B 04 F5 ? ? ? ? 89 4D FC 8B 4D 08 8D 34 F5 [2: ? ? ? ?]",
		    "[1: ? ? ? ?] 8B 54 24 24 8B 6C 24 20 89 F0 C1 E0 05 8D 88 [2: ? ? ? ?]",
		};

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
