#pragma once

#include "console_commands.h"
#include "materialsystem/end_frame.h"
#include "materialsystem/queued_contexts.h"
#include "portal2_context.h"
#include "tier0/memory.h"
#include "tier0/threads.h"
#include "tier1/memory_stack.h"
#include "typed_hook.h"
#include "vstdlib/job_thread.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace p2sr {

	// frame_queue_depth: lets two recorded frames wait for the render thread instead of one (docs/performance.md). with
	// mat_queue_mode 2 CMaterialSystem::EndFrame flips between two queued contexts; this flips over a ring of three. in
	// any other state it drains the ring and lets the engine flip.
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
			return m_EndFrame.installed( );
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
		static void EndFrame( sdk::CMaterialSystem* materials );
		static void BeginFrame( sdk::CMaterialSystem* materials, float frame_time );
		static void ForceSingleThreaded( sdk::CMaterialSystem* materials );

		// install( )'s steps, in their order; false: this build doesn't match. code: EndFrame's.
		bool find_os_functions( );
		bool find_render_data( const Module& module );
		bool read_end_frame( const portal2_modules_t& modules, Address code );
		bool read_job_functions( const portal2_modules_t& modules, Address code );
		bool find_tls_slot( const Module& module, Address code );
		bool hook( Address code, const Module& module );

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
		sdk::CMemoryStack* render_data_stack( std::size_t index ) const noexcept;
		bool               ensure_third_stack( );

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

		static inline Hook< void( sdk::CMaterialSystem* materials ) >                   m_EndFrame;
		static inline Hook< void( sdk::CMaterialSystem* materials, float frame_time ) > m_BeginFrame;
		static inline Hook< void( sdk::CMaterialSystem* materials ) >                   m_ForceSingleThreaded;

		sdk::CMaterialSystem* m_materials{ };

		// everything from here to the render data is read from CMaterialSystem::EndFrame's own code
		// (materialsystem/end_frame.h), or exported by the OS and tier0. first what decides whether the frame is a
		// queued one.
		function_pointer_t< sdk::end_frame::in_main_thread_t > m_in_main_thread{ };
		const int*                                             m_vprof_enabled{ };
		ConVar**                                               m_queue_mode_cvar{ };
		sdk::CShaderAPI**                                      m_shader_api{ };

		// the slot that holds each thread's render context: MSVC's index, GCC's index entry.
		decltype( &sdk::TlsGetValue )  m_tls_get_value{ };
		decltype( &sdk::TlsSetValue )  m_tls_set_value{ };
		decltype( &sdk::tls_get_addr ) m_tls_get_addr{ };
		std::uint32_t                  m_tls_index{ };
		void*                          m_tls_index_entry{ };

		// a queued context's life. Init is MSVC's only.
		function_pointer_t< sdk::end_frame::context_init_t >     m_context_init{ };
		function_pointer_t< sdk::end_frame::context_shutdown_t > m_context_shutdown{ };
		function_pointer_t< sdk::end_frame::begin_queue_t >      m_begin_queue{ };
		function_pointer_t< sdk::end_frame::end_queue_t >        m_end_queue{ };
		function_pointer_t< sdk::end_frame::thread_execute_t >   m_thread_execute{ };

		// both builds' jobs.
		function_pointer_t< sdk::end_frame::allocate_t > m_allocate{ };
		sdk::IThreadPool**                               m_thread_pool{ };

		// MSVC's jobs, and the markers around a frame's calls.
		function_pointer_t< sdk::end_frame::job_construct_t > m_job_construct{ };
		function_pointer_t< sdk::end_frame::job_finished_t >  m_job_finished{ };
		function_pointer_t< sdk::end_frame::job_wait_t >      m_job_wait{ };
		function_pointer_t< sdk::end_frame::queue_functor_t > m_queue_functor{ };
		decltype( &sdk::WaitForSingleObject )                 m_wait_for_object{ };
		ConVar**                                              m_priority_cvar{ };
		void*                                                 m_begin_marker{ };
		void*                                                 m_end_marker{ };

		// GCC's jobs.
		function_pointer_t< sdk::end_frame::event_construct_t > m_event_construct{ };
		function_pointer_t< sdk::end_frame::job_pool_t >        m_job_pool{ };
		decltype( &sdk::CThreadSyncObject::Wait )               m_event_wait{ };
		void*                                                   m_job_vtable{ };
		void*                                                   m_job_vtable_secondary{ };

		// what frees GCC's private context.
		sdk::IMemAlloc** m_mem_alloc{ };

		// the engine double-buffers the render data its queued calls point into (bone matrices, decals) in two static
		// CMemoryStacks indexed by a static int; with three frames in flight a third is needed, and there is room for
		// it in what follows the two.
		int*          m_render_data_index{ };
		std::uint8_t* m_render_data_stacks{ };
		bool          m_third_stack{ };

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
