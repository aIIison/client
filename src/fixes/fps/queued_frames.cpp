#include "queued_frames.h"

#include "fps/multicore.h"
#include "report.h"
#include "tier1/functor.h"
#include "linux_build.h"

#include <cstring>
#include <limits>
#include <new>
#include <thread>

// the frame-queue ring: the hooks, the flip, its contexts and its jobs. queued_frames_install.cpp finds the engine's
// side.
namespace p2sr {

	QueuedFrames* QueuedFrames::m_instance{ };

	namespace {
		// what the engine's own queued contexts are aligned to.
		constexpr std::align_val_t context_alignment{ 16 };

		// a job's order counts up from 1: these come before and after every job.
		constexpr int before_all{ -1 };
		constexpr int after_all{ ( std::numeric_limits< int >::max )( ) };

		// what a frame job runs: replay one recorded context after the job before it.
		class FrameFunctor final : public sdk::Functor< FrameFunctor > {
		public:
			FrameFunctor( QueuedFrames* owner, sdk::CMatQueuedRenderContext* context, sdk::CJob* previous ) noexcept
			    : m_owner{ owner }, m_context{ context }, m_previous{ previous } {
			}

			void Run( ) override {
				m_owner->execute_job( m_context, m_previous );
			}

		private:
			QueuedFrames*                 m_owner;
			sdk::CMatQueuedRenderContext* m_context;
			sdk::CJob*                    m_previous;
		};

		// how BeginFrame's hook steers the engine's flip of the render-data index.
		struct stack_flip_t {
			int m_before;   // the index before the flip
			int m_landing;  // the index the flip lands on
			int m_parked;   // which of the engine's two slots holds the third stack meanwhile; -1: neither
		};

		stack_flip_t plan_flip( int recorded, int target ) noexcept {
			stack_flip_t flip{ };
			flip.m_parked = -1;

			// the flip can only land on 0 or 1; for the third stack, on the one that wasn't just recorded.
			if( target < 2 )
				flip.m_landing = target;
			else
				flip.m_landing = recorded == 1 ? 0 : 1;

			flip.m_before = 1 - flip.m_landing;

			// is the third stack the one to record into, or the one just recorded?
			if( target == 2 )
				flip.m_parked = flip.m_landing;
			else if( recorded == 2 )
				flip.m_parked = flip.m_before;

			return flip;
		}
	}

	// -- what a demo says of it --

	frame_flip_t flip_of( int thread_mode, bool ring ) noexcept {
		// 2 is the engine's queued mode.
		if( thread_mode != 2 )
			return frame_flip_t::synchronous;

		return ring ? frame_flip_t::ring : frame_flip_t::engine;
	}

	void report_flip( Report& report, bool works, frame_flip_t flip, int asked ) {
		struct said_t {
			const char* m_word;
			const char* m_frames;  // in flight at most
		};

		// by frame_flip_t.
		static constexpr said_t said[]{ { "unknown", "unknown" }, { "synchronous", "0" }, { "queued", "1" }, { "queued", "2" } };
		const said_t&           now = said[ static_cast< std::size_t >( flip ) ];

		report.state( "frame_queue_depth", works ? now.m_word : "unavailable" );
		report.value( "frames", works ? now.m_frames : "unknown" );
		report.value( "asked", asked );
	}

	// -- the row --

	QueuedFrames::~QueuedFrames( ) {
		remove( );
	}

	void QueuedFrames::remove( ) {
		// back to the engine's two contexts first, while its functions are still there.
		if( m_active && sdk::ThreadInMainThread( ) )
			drain( m_materials );

		m_BeginFrame.remove( );

		// the third stack goes once nothing uses it.
		if( m_third_stack && !m_active && *m_render_data_index < 2 ) {
			sdk::CMemoryStack::Term( render_data_stack( 2 ) );
			std::memset( render_data_stack( 2 ), 0, sdk::CMemoryStack::size );
			m_third_stack = false;
		}

		m_EndFrame.remove( );
		m_ForceSingleThreaded.remove( );

		// and so does the third context.
		m_active = false;
		release_context( );

		m_contexts  = { };
		m_jobs      = { };
		m_materials = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void QueuedFrames::follow( ) {
		m_depth.store( on( ) ? value( ) : 1, std::memory_order_relaxed );
	}

	std::string QueuedFrames::detail( ) const {
		return std::to_string( m_ring_frames.load( std::memory_order_relaxed ) ) + " ring frames, " +
		       std::to_string( m_drained.load( std::memory_order_relaxed ) ) + " drains";
	}

	void QueuedFrames::report( Report& report ) const {
		report_flip( report, works( ), m_flip.load( std::memory_order_relaxed ), m_depth.load( std::memory_order_relaxed ) );
	}

	void QueuedFrames::on_frame( const frame_event_t& ) {
		if( !get< Multicore >( ).held( ) )
			return;

		// Windows has no such worker, and the call does nothing there.
		if( m_materials )
			sdk::CMaterialSystem::job_pool( m_materials );

		release_context( );
	}

	// -- the hooks --

	void QueuedFrames::EndFrame( sdk::CMaterialSystem* materials ) {
		QueuedFrames* ring = m_instance;

		// a queued frame flip goes over the ring, once there is a third context.
		if( ring && ring->fast_path_allowed( materials ) && ( ring->m_private || ring->make_context( materials ) ) ) {
			ring->run_ring( materials );
			ring->m_flip.store( flip_of( materials->thread_mode( ), ring->m_active ), std::memory_order_relaxed );
			return;
		}

		// anything else is the engine's.
		if( ring ) {
			ring->drain( materials );
			ring->m_flip.store( flip_of( materials->thread_mode( ), false ), std::memory_order_relaxed );
		}

		m_EndFrame.original( materials );
	}

	// the engine's flip (MarkRenderDataUnused) sets index = 1 - index, frees that stack, and BeginFrame records into
	// it. steer it onto the stack of the context recording this frame, whose job was waited for, so the flip never
	// resets a stack a job in flight still reads.
	void QueuedFrames::BeginFrame( sdk::CMaterialSystem* materials, float frame_time ) {
		QueuedFrames* ring   = m_instance;
		const int     target = ring && ring->m_active ? ring->m_render_data_target : -1;

		// without the ring the engine's own flip is right.
		if( target < 0 ) {
			m_BeginFrame.original( materials, frame_time );
			return;
		}

		// the slot named before the flip must hold the stack just recorded, as the engine leaves it
		// (CMatRenderContext::OnRenderDataUnreferenced frees the indexed stack whenever the shared lock count drops to
		// zero), and the slot the flip lands on must hold the target.
		int&               index    = *ring->m_render_data_index;
		const int          recorded = index;
		const stack_flip_t flip     = plan_flip( recorded, target );
		constexpr auto     size     = sdk::CMemoryStack::size;

		// the third stack has no slot of its own, so it is parked in the one that needs it.
		void* const  third  = ring->render_data_stack( 2 );
		void* const  parked = flip.m_parked >= 0 ? ring->render_data_stack( static_cast< std::size_t >( flip.m_parked ) )
		                                         : nullptr;
		std::uint8_t engine_stack[ size ];

		if( parked ) {
			std::memcpy( engine_stack, parked, size );
			std::memcpy( parked, third, size );
		}

		index = flip.m_before;
		m_BeginFrame.original( materials, frame_time );

		// BeginFrame returns early outside the main thread or mid-frame.
		const bool flipped = index == flip.m_landing;

		// and swapped back after the call.
		if( parked ) {
			std::memcpy( third, parked, size );
			std::memcpy( parked, engine_stack, size );
		}

		index = flipped ? target : recorded;
	}

	// CMaterialSystem::ForceSingleThreaded (a save, a load, a config change) waits for m_pActiveAsyncJob, replays and
	// shuts down the engine's two queued contexts, and renders on the hardware context from then on. it doesn't know
	// the third: a frame left in there would replay later, with functors whose objects are long gone.
	void QueuedFrames::ForceSingleThreaded( sdk::CMaterialSystem* materials ) {
		QueuedFrames* ring    = m_instance;
		const bool    running = ring && ring->m_active && materials == ring->m_materials;

		// so wait for every job and replay that frame first, in order.
		if( running && sdk::ThreadInMainThread( ) )
			ring->drain( materials );

		m_ForceSingleThreaded.original( materials );
	}

	// -- the ring --

	// EndFrame's own decision: queued threaded mode now and after this frame, no profiler scope to balance, and a frame
	// the engine would process at all.
	bool QueuedFrames::fast_path_allowed( sdk::CMaterialSystem* materials ) const noexcept {
		if( m_depth.load( std::memory_order_relaxed ) < 2 || !sdk::ThreadInMainThread( ) || materials->thread_mode( ) != 2 )
			return false;

		if( !materials->can_end_frame( ) )
			return false;

		if( m_profiler->IsEnabled( ) )
			return false;

		// the mode the next frame asks for.
		int desired = m_queue_mode->m_nValue;
		if( desired < 0 )
			desired = materials->default_thread_mode( );

		// does anything forbid threads?
		sdk::CShaderAPI* shader_api = *m_shader_api;
		if( !shader_api || !shader_api->threading_allowed( ) || !materials->threading_allowed( ) )
			return false;

		if( materials->force_single_threaded( ) || materials->pending_deletions( ) != 0 )
			return false;

		return desired == 2;
	}

	// one queued-mode frame flip with three contexts: hand the recorded context to a job, and record the next frame
	// into the context whose job is the oldest, after waiting for that one only.
	void QueuedFrames::run_ring( sdk::CMaterialSystem* materials ) {
		sdk::CMatQueuedRenderContext* recording = recording_context( );

		// not one of ours: the engine must be mid-switch; take its view.
		if( !recording ) {
			recording = materials->queued_context( materials->current_context_index( ) );
			set_recording_context( recording );
		}

		if( !m_active )
			adopt_engine_job( materials, recording );

		std::size_t recording_index = 0;
		while( recording_index < m_contexts.size( ) && m_contexts[ recording_index ] != recording )
			++recording_index;

		// EndFrame's own per-frame hooks on the recording context and the system.
		recording->end_frame_hook( );
		materials->frame_hook( 0 );

		// the system hook applies config changes, through ForceSingleThreaded when they need it, which drained the
		// ring: the engine then skips the flip, and its single-threaded tail runs in the next EndFrame.
		if( !m_active ) {
			materials->in_end_frame( ) = 0;
			return;
		}

		// make room: the next frame records into the context whose job is oldest, or that has none.
		const std::size_t next = oldest_context( recording_index );
		if( m_jobs[ next ] )
			finish_job( next );

		// the newest job is the one this frame's job must follow.
		sdk::CJob* const newest = newest_job( );

		// flip. only MSVC's EndFrame has two calls of the shader API around each frame's.
		sdk::CShaderAPI* shader_api = *m_shader_api;
		if( !os::linux_build )
			sdk::CMatCallQueue::QueueCall( recording->own_call_queue( ), shader_api,
			                               ( &shader_api->end_frame_calls ).function( ).as< void* >( ) );

		sdk::CMatQueuedRenderContext::BeginQueue( m_contexts[ next ], recording );

		if( !os::linux_build )
			sdk::CMatCallQueue::QueueCall( m_contexts[ next ]->own_call_queue( ), shader_api,
			                               ( &shader_api->begin_frame_calls ).function( ).as< void* >( ) );

		set_recording_context( m_contexts[ next ] );

		// the render-data stacks rotate with the contexts, so a stack is reused only after the job that read it. the
		// index moves in the BeginFrame hook: until then it stays on the stack just recorded, as the engine leaves it,
		// so the engine's single current-alloc-point still belongs to the indexed stack.
		m_render_data_target = m_context_stack[ next ];

		if( next < 2 )
			materials->current_context_index( ) = static_cast< int >( next );

		// hand the recorded frame to a job, which is also the engine's active one now.
		if( sdk::CJob* job = create_job( recording, newest ) ) {
			m_jobs[ recording_index ]      = job;
			m_job_order[ recording_index ] = ++m_order;
			job->AddRef( );

			sdk::CJob*& engine_job = materials->m_pActiveAsyncJob( );
			if( engine_job )
				engine_job->Release( );

			engine_job = job;
			add_job( materials, job );
		}

		materials->in_end_frame( ) = 0;
		m_ring_frames.fetch_add( 1, std::memory_order_relaxed );
	}

	// starts the ring from the engine's two contexts and its job in flight, if it has one.
	void QueuedFrames::adopt_engine_job( sdk::CMaterialSystem* materials, sdk::CMatQueuedRenderContext* recording ) {
		// the engine flips the context index only in queued EndFrames but the stack index in every BeginFrame, so after
		// single-threaded frames context k need not record into stack k: take each context's stack from the index the
		// frame was recorded with.
		const int recorded_stack = *m_render_data_index == 1 ? 1 : 0;

		for( std::size_t index = 0; index < 2; ++index )
			m_context_stack[ index ] = m_contexts[ index ] == recording ? recorded_stack : 1 - recorded_stack;

		m_context_stack[ 2 ] = 2;
		m_jobs               = { };
		m_job_order          = { };

		// the engine's job replays the context that is not the recording one.
		sdk::CJob* engine_job = materials->m_pActiveAsyncJob( );

		for( std::size_t index = 0; index < 2; ++index ) {
			if( m_contexts[ index ] != recording && engine_job ) {
				engine_job->AddRef( );
				m_jobs[ index ]      = engine_job;
				m_job_order[ index ] = ++m_order;
			}
		}

		m_active = true;
	}

	// back to the engine's two-context state: every job finished, and the frame recorded into the private context
	// replayed here as mode 1 does.
	void QueuedFrames::drain( sdk::CMaterialSystem* materials ) {
		if( !m_active )
			return;

		m_drained.fetch_add( 1, std::memory_order_relaxed );

		// finish the jobs, oldest first.
		for( std::size_t round = 0; round < m_jobs.size( ); ++round ) {
			const std::size_t oldest = oldest_job( );
			if( oldest == m_contexts.size( ) )
				break;

			finish_job( oldest );
		}

		// only the frame still recording owns render data now, and if that is the third stack the engine's next flip
		// must land on one of its own two.
		m_render_data_target = -1;

		if( *m_render_data_index > 1 )
			*m_render_data_index = 0;

		// which context does this thread record into?
		sdk::CMatQueuedRenderContext* recording = recording_context( );

		// recording into the third context: go on in one of the engine's, and replay what is recorded.
		if( recording == m_private && m_private ) {
			const int                     index  = materials->current_context_index( ) & 1;
			sdk::CMatQueuedRenderContext* engine = m_contexts[ static_cast< std::size_t >( index ) ];

			sdk::CMatQueuedRenderContext::BeginQueue( engine, m_private );
			set_recording_context( materials->hardware_context( ) );
			sdk::CMatQueuedRenderContext::EndQueue( m_private, true );
			set_recording_context( engine );
			materials->current_context_index( ) = index;
		}

		// recording into one of the engine's: that one is current.
		else if( recording == m_contexts[ 0 ] || recording == m_contexts[ 1 ] )
			materials->current_context_index( ) = recording == m_contexts[ 1 ] ? 1 : 0;

		m_active = false;
	}

	std::size_t QueuedFrames::oldest_context( std::size_t recording_index ) const noexcept {
		std::size_t next = recording_index;
		int         best = after_all;

		// look at every context but the one being recorded.
		for( std::size_t index = 0; index < m_contexts.size( ); ++index ) {
			if( index == recording_index || !m_contexts[ index ] )
				continue;

			// one without a job is free now.
			const int order = m_jobs[ index ] ? m_job_order[ index ] : before_all;
			if( order < best ) {
				best = order;
				next = index;
			}
		}

		return next;
	}

	std::size_t QueuedFrames::oldest_job( ) const noexcept {
		std::size_t oldest = m_contexts.size( );
		int         best   = after_all;

		for( std::size_t index = 0; index < m_contexts.size( ); ++index ) {
			if( m_jobs[ index ] && m_job_order[ index ] < best ) {
				best   = m_job_order[ index ];
				oldest = index;
			}
		}

		return oldest;
	}

	sdk::CJob* QueuedFrames::newest_job( ) const noexcept {
		sdk::CJob* newest = nullptr;
		int        best   = before_all;

		for( std::size_t index = 0; index < m_contexts.size( ); ++index ) {
			if( m_jobs[ index ] && m_job_order[ index ] > best ) {
				best   = m_job_order[ index ];
				newest = m_jobs[ index ];
			}
		}

		return newest;
	}

	// -- the contexts --

	void* QueuedFrames::thread_context( ) const noexcept {
		if( os::linux_build )
			return *sdk::tls_get_addr( m_context_index.as< void* >( ) );

		return sdk::TlsGetValue( *m_context_index.as< const std::uint32_t* >( ) );
	}

	sdk::CMatQueuedRenderContext* QueuedFrames::recording_context( ) const noexcept {
		const void* current = thread_context( );

		for( sdk::CMatQueuedRenderContext* context : m_contexts )
			if( context && context == current )
				return context;

		return nullptr;
	}

	void QueuedFrames::set_recording_context( void* context ) noexcept {
		if( os::linux_build )
			*sdk::tls_get_addr( m_context_index.as< void* >( ) ) = context;
		else
			sdk::TlsSetValue( *m_context_index.as< const std::uint32_t* >( ), context );
	}

	bool QueuedFrames::make_context( sdk::CMaterialSystem* materials ) {
		if( !ensure_third_stack( ) )
			return false;

		// a build that inlines the constructor has IMaterialSystem's own CreateRenderContext instead. that also begins
		// its queue from the hardware context; the ring begins it again before recording into it.
		sdk::CMatQueuedRenderContext* context = os::linux_build
		                                            ? materials->CreateRenderContext( sdk::MATERIAL_QUEUED_CONTEXT )
		                                            : construct_context( materials );
		if( !context )
			return false;

		m_private       = context;
		m_contexts[ 2 ] = context;

		return true;
	}

	// a context made exactly as the engine's two embedded ones are: through its constructor and Init.
	sdk::CMatQueuedRenderContext* QueuedFrames::construct_context( sdk::CMaterialSystem* materials ) {
		constexpr auto size   = sdk::CMatQueuedRenderContext::size;
		void*          memory = ::operator new( size, context_alignment, std::nothrow );
		if( !memory )
			return nullptr;

		std::memset( memory, 0, size );
		sdk::CMatQueuedRenderContext::construct( memory );
		sdk::CMatQueuedRenderContext::Init( memory, materials, materials->hardware_context( ) );

		return static_cast< sdk::CMatQueuedRenderContext* >( memory );
	}

	void QueuedFrames::release_context( ) {
		if( !m_private || m_active )
			return;

		sdk::CMatQueuedRenderContext::Shutdown( m_private );

		// what its destructor would let go and Shutdown doesn't: the call queue's 8 MB reservation. a savestate
		// releases the context each time, and the leak ran a 32-bit game out of memory.
		sdk::CMemoryStack::Term( m_private->call_stack( ) );

		// CreateRenderContext took it from the engine's allocator, construct_context( ) from ours.
		if( os::linux_build )
			( *m_allocator )->Free( m_private );
		else
			::operator delete( m_private, context_alignment );

		m_private       = nullptr;
		m_contexts[ 2 ] = nullptr;
	}

	// the engine's two stacks are an array, and it finds a stack by its index in there: the third has to lie right
	// after them.
	sdk::CMemoryStack* QueuedFrames::render_data_stack( std::size_t index ) const noexcept {
		return reinterpret_cast< sdk::CMemoryStack* >( m_render_data_stacks + index * sdk::CMemoryStack::size );
	}

	// sets the third render-data stack up like the engine's two.
	bool QueuedFrames::ensure_third_stack( ) {
		if( m_third_stack )
			return true;

		// it starts zeroed, with the sizes the engine gave its own.
		const sdk::CMemoryStack* engine_stack = render_data_stack( 0 );
		sdk::CMemoryStack*       stack        = render_data_stack( 2 );
		std::memset( stack, 0, sdk::CMemoryStack::size );

		// the engine's own set-up reserves its memory.
		if( !sdk::CMemoryStack::Init( stack, nullptr, engine_stack->m_maxSize, engine_stack->commit_size( ), 0,
		                              engine_stack->m_alignment ) )
			return false;

		m_third_stack = true;
		return true;
	}

	// -- the jobs --

	void QueuedFrames::execute_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous_job ) {
		// the frame before this one has to be done first.
		if( previous_job ) {
			if( previous_job->waiting( ) )
				wait_job_event( previous_job );

			previous_job->Release( );
		}

		sdk::CMaterialSystem::ThreadExecute( m_materials, context );
	}

	// a job around our functor, exactly as EndFrame builds its own.
	sdk::CJob* QueuedFrames::create_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous ) {
		// keep the job before it alive until this one has waited for it.
		if( previous )
			previous->AddRef( );

		auto*      functor = new( std::nothrow ) FrameFunctor( this, context, previous );
		sdk::CJob* job     = functor ? build_job( functor ) : nullptr;

		// no job: nothing will run the functor.
		if( !job ) {
			if( previous )
				previous->Release( );

			delete functor;
		}

		return job;
	}

	sdk::CJob* QueuedFrames::build_job( void* functor ) noexcept {
		void* memory = ( *m_allocator )->Alloc( sdk::CJob::size );
		if( !memory )
			return nullptr;

		// MSVC's EndFrame calls CFunctorJob's constructor and may mark the job for the queue.
		if( !os::linux_build ) {
			sdk::CJob* job = sdk::CFunctorJob::construct( memory, functor, nullptr );
			if( m_queue_priority && m_queue_priority->m_nValue != 0 )
				job->set_queue_flag( );

			return job;
		}

		// GCC's builds it in place: its fields, its completion event, its vtables and the functor.
		std::memset( memory, 0, sdk::CJob::size );

		auto* job = static_cast< sdk::CJob* >( memory );
		job->set_first_fields( );
		sdk::CThreadEvent::construct( job->m_CompleteEvent( ), true );
		job->set_functor( m_job_vmt, functor );

		return job;
	}

	// a job goes to the thread pool EndFrame uses: g_pThreadPool on MSVC, the material system's own one-thread pool on
	// GCC.
	void QueuedFrames::add_job( sdk::CMaterialSystem* materials, sdk::CJob* job ) {
		sdk::IThreadPool* pool = os::linux_build ? sdk::CMaterialSystem::job_pool( materials ) : *m_thread_pool;
		pool->AddJob( job );
	}

	void QueuedFrames::finish_job( std::size_t index ) {
		wait_job( m_jobs[ index ] );
		m_jobs[ index ]->Release( );
		m_jobs[ index ] = nullptr;
	}

	// the main thread's wait, as EndFrame's.
	void QueuedFrames::wait_job( sdk::CJob* job ) const {
		if( !job->waiting( ) )
			return;

		sdk::IThreadPool* pool = *m_thread_pool;
		if( !pool ) {
			wait_job_event( job );
			return;
		}

		pool->YieldWait( &job, 1, true, sdk::TT_INFINITE );

		while( job->waiting( ) )
			std::this_thread::yield( );
	}

	// a plain wait on the job's completion event: the pool's YieldWait would run other queued jobs on this worker
	// meanwhile.
	void QueuedFrames::wait_job_event( sdk::CJob* job ) const {
		void* event = job->m_CompleteEvent( );

		if( os::linux_build )
			sdk::CThreadSyncObject::Wait( event, sdk::TT_INFINITE );
		else if( void* handle = *static_cast< void** >( event ) )
			sdk::WaitForSingleObject( handle, sdk::TT_INFINITE );

		while( job->waiting( ) )
			std::this_thread::yield( );
	}

}
