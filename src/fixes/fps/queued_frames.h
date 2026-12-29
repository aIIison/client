#pragma once

#include "events.h"
#include "feature.h"
#include "materialsystem/queued_contexts.h"
#include "portal2_context.h"
#include "tier0/memory.h"
#include "tier0/threads.h"
#include "tier0/vprof.h"
#include "tier1/memory_stack.h"
#include "typed_hook.h"
#include "vstdlib/job_thread.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// how the last frame went to the render thread.
	enum class frame_flip_t : std::uint8_t {
		unseen,       // there was none yet
		synchronous,  // it didn't: the game rendered it itself
		engine,       // the engine's way, with one frame in flight
		ring,         // over the client's ring, with two
	};

	// from the material system's thread mode as the frame ended, and whether the ring is in use.
	frame_flip_t flip_of( int thread_mode, bool ring ) noexcept;

	// what a demo says of it. asked is how many frames the player wants in flight, which the engine's way can't do.
	void report_flip( Report& report, bool works, frame_flip_t flip, int asked );

	// frame_queue_depth: lets two recorded frames wait for the render thread instead of one (docs/performance.md). with
	// mat_queue_mode 2 CMaterialSystem::EndFrame flips between two queued contexts; this flips over a ring of three. in
	// any other state it drains the ring and lets the engine flip.
	class QueuedFrames : public Feature< QueuedFrames > {
	public:
		QueuedFrames( );
		~QueuedFrames( ) override;

		void install( ) override;
		void remove( ) override;

		// frames in flight on the render thread: 1 is the engine's behaviour.
		void follow( ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		// each frame while a savestate waits for the engine's threads (Multicore::hold), whatever the row says: lets the
		// third context go. on Linux it first has the material system make its worker, so that every savestate has it
		// (docs/re/savestates.md, "The render queue's worker").
		void on_frame( const frame_event_t& event );

		// a frame job, on the worker thread: finishes the frame before this one, then replays this one.
		void execute_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous_job );

	private:
		bool hears( ) const noexcept override {
			return true;
		}

		static void EndFrame( sdk::CMaterialSystem* materials );
		static void BeginFrame( sdk::CMaterialSystem* materials, float frame_time );
		static void ForceSingleThreaded( sdk::CMaterialSystem* materials );

		// finds everything and hooks it; false: this build doesn't match. its steps come after it, in their order.
		bool set_up( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		bool find_variables( const Module& module );
		bool find_render_data( const Module& module );
		bool hook( const Module& module );

		// whether this EndFrame is a queued frame flip the ring can do.
		bool fast_path_allowed( sdk::CMaterialSystem* materials ) const noexcept;

		// the frame flip, and the way back to the engine's two contexts.
		void run_ring( sdk::CMaterialSystem* materials );
		void adopt_engine_job( sdk::CMaterialSystem* materials, sdk::CMatQueuedRenderContext* recording );
		void drain( sdk::CMaterialSystem* materials );

		// the render context this thread records into, as the engine keeps it; recording_context( ): only one of the
		// ring's, or null.
		void*                         thread_context( ) const noexcept;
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

		// what decides whether the frame is a queued one: the profiler, mat_queue_mode and the shader API.
		const sdk::CVProfile* m_profiler{ };
		const sdk::ConVar*    m_queue_mode{ };
		sdk::CShaderAPI**     m_shader_api{ };

		// where each thread's render context is: the index of its value, or on Linux its index entry.
		Address m_context_index;

		// the jobs: the engine's pool, mat_queue_priority (Windows; may be null), and a CFunctorJob's VMT (Linux).
		sdk::IThreadPool** m_thread_pool{ };
		const sdk::ConVar* m_queue_priority{ };
		void**             m_job_vmt{ };

		// the engine's allocator, for a job, and on Linux for the private context.
		sdk::IMemAlloc** m_allocator{ };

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

		std::atomic_int              m_depth{ 1 };
		std::atomic< frame_flip_t >  m_flip{ frame_flip_t::unseen };
		std::atomic< std::uint64_t > m_ring_frames{ };
		std::atomic< std::uint64_t > m_drained{ };
	};

}
