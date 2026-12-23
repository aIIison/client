#pragma once

#include "abi.h"
#include "detour.h"
#include "hook.h"
#include "console_commands.h"
#include "interfaces/material_system.h"
#include "portal2_context.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct fixes_signatures_t;
	}

	// frame_queue_depth: lets two recorded frames wait for the render thread instead of one (docs/performance.md).
	//
	// with mat_queue_mode 2 CMaterialSystem::EndFrame flips between two queued contexts, so a slow render job stalls
	// the main thread. this flips over a ring of three; in any other state it drains the ring and lets the engine flip.
	class QueuedFrames {
	public:
		~QueuedFrames( );

		QueuedFrames( )                                = default;
		QueuedFrames( const QueuedFrames& )            = delete;
		QueuedFrames& operator=( const QueuedFrames& ) = delete;

		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		// each frame while a savestate waits for the engine's threads: lets the third context go. on Linux it first has
		// the material system make its worker, so that every savestate has it (docs/re/savestates.md, "The render
		// queue's worker").
		void prepare_savestate( );

		// frames in flight on the render thread: 1 is the engine's behaviour.
		void set_depth( int depth ) noexcept {
			m_depth.store( std::clamp( depth, 1, 2 ), std::memory_order_relaxed );
		}

		int depth( ) const noexcept {
			return m_depth.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_end_frame.installed( );
		}

		std::uint64_t ring_frames( ) const noexcept {
			return m_ring_frames.load( std::memory_order_relaxed );
		}

		std::uint64_t drained_count( ) const noexcept {
			return m_drained.load( std::memory_order_relaxed );
		}

		// a frame job, on the worker thread: finishes the frame before this one, then replays this one.
		void execute_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous_job );

	private:
		// the engine's functions the hooks and the ring call.
		using end_frame_fn_t     = void( P2SR_THISCALL* )( void* );
		using begin_frame_fn_t   = void( P2SR_THISCALL* )( void*, float );
		using void_fn_t          = void( P2SR_THISCALL* )( void* );
		using job_finished_fn_t  = bool( P2SR_THISCALL* )( sdk::CJob* );
		using job_wait_fn_t      = bool( P2SR_THISCALL* )( void*, unsigned int );
		using queue_functor_fn_t = void( P2SR_THISCALL* )( void*, void*, void* );
		using begin_queue_fn_t   = void( P2SR_THISCALL* )( void*, void* );
		using end_queue_fn_t     = void( P2SR_THISCALL* )( void*, bool );
		using context_init_fn_t  = void( P2SR_THISCALL* )( void*, void*, void* );
		using context_shut_fn_t  = void( P2SR_THISCALL* )( void* );
		using context_ctor_fn_t  = void*(P2SR_THISCALL*)( void* );
		using stack_init_fn_t = bool( P2SR_THISCALL* )( void*, const char*, std::uint32_t, std::uint32_t, std::uint32_t,
		                                                std::uint32_t );
		using stack_term_fn_t = void( P2SR_THISCALL* )( void* );
		using allocate_fn_t   = void*(P2SR_CDECL*)( std::size_t );
		using job_construct_fn_t  = sdk::CJob*(P2SR_THISCALL*)( void*, void*, const char* );
		using thread_execute_fn_t = void( P2SR_THISCALL* )( void*, void* );
		using in_main_thread_fn_t = bool( P2SR_CDECL* )( );

		// GCC's build: tier0's CThreadEvent( manual reset ) and CThreadSyncObject::Wait( timeout ), and the material
		// system's getter of its own job pool.
		using event_construct_fn_t = void( P2SR_THISCALL* )( void*, bool );
		using event_wait_fn_t      = bool( P2SR_THISCALL* )( void*, std::uint32_t );
		using job_pool_fn_t        = sdk::IThreadPool*(P2SR_THISCALL*)( void* );

		// the OS's thread-local slot and wait functions the engine itself uses (fixes_signatures_t::thread_module):
		// kernel32's TLS slot by index and its wait on Windows, the ELF thread-local address on Linux.
		using tls_get_value_fn_t   = void*(P2SR_STDCALL*)( std::uint32_t );
		using tls_set_value_fn_t   = int( P2SR_STDCALL* )( std::uint32_t, void* );
		using wait_for_object_fn_t = std::uint32_t( P2SR_STDCALL* )( void*, std::uint32_t );
		using tls_address_fn_t     = void**(P2SR_CDECL*)( void* );

		static void P2SR_THISCALL_HOOK EndFrame( sdk::CMaterialSystem* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK BeginFrame( void* self P2SR_EDX, float frame_time );
		static void P2SR_THISCALL_HOOK ForceSingleThreaded( sdk::CMaterialSystem* self P2SR_EDX );

		// what install( ) finds of the material system by signature.
		struct code_t {
			Address m_end_frame;
			Address m_begin_frame;
			Address m_ctor;  // null where the vtable makes the contexts
			Address m_stack_init;
			Address m_stack_term;
			Address m_force_single;
			Address m_render_data_index;
			Address m_render_data_stacks;
		};

		// install( )'s steps, in their order; false: this build doesn't match.
		bool find_os_functions( const portal2_modules_t& modules, const game::fixes_signatures_t& game );
		bool find_code( const Module& module, const game::fixes_signatures_t& game, code_t& code ) const;
		bool read_end_frame( const portal2_modules_t& modules, const code_t& code );
		bool find_tls_slot( const Module& module, Address end_frame );
		bool read_job_functions( const portal2_modules_t& modules, Address end_frame );
		bool hook( void** end_slot, void** begin_slot, Address force_single, const game::fixes_signatures_t& game );

		// GCC's build of the material system, or MSVC's.
		bool gcc_build( ) const noexcept {
			return m_layout->build == material_system::build_t::gcc;
		}

		// whether this EndFrame is a queued frame flip the ring can do.
		bool fast_path_allowed( sdk::CMaterialSystem* materials ) const noexcept;

		// the frame flip, and the way back to the engine's two contexts.
		void run_ring( sdk::CMaterialSystem* materials );
		void adopt_engine_job( sdk::CMaterialSystem* materials, sdk::CMatQueuedRenderContext* recording );
		void drain( sdk::CMaterialSystem* materials );

		// the render context this thread records into, as the engine keeps it; recording_context( ): only one of the
		// ring's, or null.
		void*                         tls_context( ) const noexcept;
		sdk::CMatQueuedRenderContext* recording_context( ) const noexcept;
		void                          set_recording_context( void* context ) noexcept;

		// the third context. it refers to the engine's memory, so a savestate that brings an older state of that back
		// can't keep it: release_context( ) frees it once no frame is queued, and the next queued frame makes it again.
		bool                          make_context( sdk::CMaterialSystem* materials );
		sdk::CMatQueuedRenderContext* construct_context( sdk::CMaterialSystem* materials );
		void                          release_context( );

		// the render-data stacks: the engine's two, and the third.
		void* render_data_stack( std::size_t index ) const noexcept;
		bool  ensure_third_stack( );

		// the frame jobs.
		sdk::CJob* create_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous );
		sdk::CJob* build_job( void* functor ) noexcept;
		void       add_job( sdk::CMaterialSystem* materials, sdk::CJob* job );
		bool       job_finished( sdk::CJob* job ) const noexcept;
		void       wait_job( sdk::CJob* job ) const;
		void       wait_job_event( sdk::CJob* job ) const;
		void       finish_job( std::size_t index );

		// the context to record into next: the one whose job is oldest, or has none.
		std::size_t oldest_context( std::size_t recording_index ) const noexcept;

		// the context whose job is oldest, or m_contexts.size( ) without any job.
		std::size_t oldest_job( ) const noexcept;
		sdk::CJob*  newest_job( ) const noexcept;

		static QueuedFrames* m_instance;

		// the detour's trampoline outlives a remove( ) that another tool's later patch refused, so the hook reaches it
		// without the instance.
		static std::atomic< void_fn_t > m_force_single_original;

		VmtHook               m_end_frame;
		VmtHook               m_begin_frame;
		Detour                m_force_single;
		sdk::CMaterialSystem* m_materials{ };

		// the build's layout (engine_signatures_t::materials_layout).
		const material_system::layout_t* m_layout{ };

		// everything from here to the render data is read from CMaterialSystem::EndFrame's own body, or exported by the
		// OS and tier0. only the context's constructor has a signature of its own. first what decides whether the frame
		// is a queued one.
		in_main_thread_fn_t m_in_main_thread{ };
		const int*          m_vprof_enabled{ };
		ConVar**            m_queue_mode_cvar{ };
		sdk::CShaderAPI**   m_shader_api{ };

		// the slot that holds each thread's render context: MSVC's index, GCC's index entry.
		tls_get_value_fn_t m_tls_get_value{ };
		tls_set_value_fn_t m_tls_set_value{ };
		tls_address_fn_t   m_tls_address{ };
		std::uint32_t      m_tls_index{ };
		void*              m_tls_index_entry{ };

		// a queued context's life.
		context_ctor_fn_t   m_context_construct{ };
		context_init_fn_t   m_context_init{ };
		context_shut_fn_t   m_context_shutdown{ };
		begin_queue_fn_t    m_begin_queue{ };
		end_queue_fn_t      m_end_queue{ };
		thread_execute_fn_t m_thread_execute{ };

		// both builds' jobs.
		allocate_fn_t      m_allocate{ };
		sdk::IThreadPool** m_thread_pool{ };

		// MSVC's jobs, and the markers around a frame's calls.
		job_construct_fn_t   m_job_construct{ };
		job_finished_fn_t    m_job_finished{ };
		job_wait_fn_t        m_job_wait{ };
		wait_for_object_fn_t m_wait_for_object{ };
		ConVar**             m_priority_cvar{ };
		queue_functor_fn_t   m_queue_functor{ };
		void*                m_begin_marker{ };
		void*                m_end_marker{ };

		// GCC's jobs.
		event_construct_fn_t m_event_construct{ };
		event_wait_fn_t      m_event_wait{ };
		job_pool_fn_t        m_job_pool{ };
		void*                m_job_vtable{ };
		void*                m_job_vtable_secondary{ };

		// tier0's g_pMemAlloc, which frees GCC's private context.
		sdk::IMemAlloc** m_mem_alloc{ };

		// the engine double-buffers the render data its queued calls point into (bone matrices, decals) in two static
		// CMemoryStacks indexed by a static int; with three frames in flight a third is needed, and there is room for
		// it in the unused buffer that follows the two.
		int*            m_render_data_index{ };
		std::uint8_t*   m_render_data_stacks{ };
		stack_init_fn_t m_stack_init{ };
		stack_term_fn_t m_stack_term{ };
		bool            m_third_stack{ };

		// the stack the frame after the next BeginFrame records into, or -1 when the engine's own flip is right.
		int m_render_data_target{ -1 };

		// the ring: the engine's two queued contexts and the private third, each with its job, the job's age, and the
		// render-data stack its frames record into.
		std::array< sdk::CMatQueuedRenderContext*, 3 > m_contexts{ };
		std::array< sdk::CJob*, 3 >                    m_jobs{ };
		std::array< int, 3 >                           m_job_order{ };
		std::array< int, 3 >                           m_context_stack{ 0, 1, 2 };
		sdk::CMatQueuedRenderContext*                  m_private{ };
		int                                            m_order{ };
		bool                                           m_active{ };

		std::atomic_int              m_depth{ 2 };
		std::atomic< std::uint64_t > m_ring_frames{ };
		std::atomic< std::uint64_t > m_drained{ };
	};

}
