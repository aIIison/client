#include "queued_frames.h"

#include "address.h"
#include "functor.h"
#include "fixes_signatures.h"
#include "interfaces.h"
#include "interfaces/material_system.h"
#include "vmt.h"

#include <cstring>
#include <new>
#include <thread>

namespace p2sr {

	QueuedFrames*                          QueuedFrames::m_instance{ };
	std::atomic< QueuedFrames::void_fn_t > QueuedFrames::m_force_single_original{ };

	namespace {
		using namespace material_system;

		// the private context is 16-byte aligned, as _aligned_malloc gave p2boost.
		constexpr std::align_val_t context_alignment{ 16 };

		// WaitForSingleObject's INFINITE and the thread pool's TT_INFINITE.
		constexpr std::uint32_t wait_forever{ 0xffffffffu };

		// the functor a frame job runs: replay one recorded context after the
		// job before it.
		class frame_functor_t final : public sdk::Functor< frame_functor_t > {
		public:
			frame_functor_t( QueuedFrames* owner, sdk::CMatQueuedRenderContext* context, sdk::CJob* previous ) noexcept
			    : m_owner{ owner }, m_context{ context }, m_previous{ previous } {
			}

			void Run( ) override {
				if( m_owner )
					m_owner->execute_job( m_context, m_previous );
				m_previous = nullptr;
			}

		private:
			QueuedFrames*                 m_owner;
			sdk::CMatQueuedRenderContext* m_context;
			sdk::CJob*                    m_previous;
		};

		bool present( const operand_t& operand ) noexcept {
			return operand.m_offset != 0;
		}

		bool operand_matches( Address function, const operand_t& operand ) noexcept {
			return function.operand< std::uint8_t >( operand.m_offset - 1 ) == operand.m_opcode;
		}

		Address rel32_target( Address function, const operand_t& operand ) noexcept {
			return function.add( operand.m_offset ).rel32( );
		}

		template < typename value_t >
		value_t immediate( Address function, const operand_t& operand ) noexcept {
			return function.operand< value_t >( operand.m_offset );
		}

		// the address of a tier0 or vstdlib global EndFrame reads: MSVC's
		// operand is the import slot holding it, GCC's the relocated address.
		Address imported( const layout_t& layout, Address function, const operand_t& operand ) noexcept {
			const Address value = immediate< Address >( function, operand );
			return layout.build == build_t::gcc ? value : value.operand( 0 );
		}
	}

	QueuedFrames::~QueuedFrames( ) {
		remove( );
	}

	bool QueuedFrames::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		auto* materials                      = static_cast< sdk::CMaterialSystem* >( interfaces.material_system( ) );
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_end_frame.installed( ) || !modules.m_material_system || !modules.m_tier0 || !materials ||
		    !game || !game->materials_end_frame || !game::portal2_engine_signatures( ).materials_layout ||
		    !complete( sdk::materials_layout( ) ) )
			return false;

		const layout_t& layout = sdk::materials_layout( );
		m_layout               = &layout;

		if( !find_os_functions( modules, *game ) )
			return false;

		code_t code;
		if( !find_code( modules.m_material_system, *game, code ) )
			return false;

		// the live object's table may be a copy another plugin installed, so
		// find EndFrame in the table the engine actually calls through.
		void** live       = vmt_of( materials );
		void** slot       = nullptr;
		void** begin_slot = nullptr;
		for( std::size_t index = 0; live && index < 200 && ( !slot || !begin_slot ); ++index ) {
			if( live[ index ] == code.m_end_frame.as< void* >( ) )
				slot = live + index;
			if( live[ index ] == code.m_begin_frame.as< void* >( ) )
				begin_slot = live + index;
		}
		if( !slot || !begin_slot )
			return false;

		for( const operand_t& operand : operands( layout ) ) {
			if( present( operand ) && !operand_matches( code.m_end_frame, operand ) )
				return false;
		}

		if( !read_end_frame( modules, code ) || !read_job_functions( modules, code.m_end_frame ) )
			return false;

		m_materials = materials;

		// the TLS slot must hold a render context (or nothing) on this thread.
		m_contexts          = { materials->queued_context( 0 ), materials->queued_context( 1 ), nullptr };
		const void* current = tls_context( );
		if( current && current != materials->hardware_context( ) && !recording_context( ) )
			return false;

		m_jobs     = { };
		m_active   = false;
		m_instance = this;
		return hook( slot, begin_slot, code.m_force_single, *game );
	}

	// the OS functions the engine reaches its render-context slot and its
	// job events through; without them the ring can't switch contexts.
	bool QueuedFrames::find_os_functions( const portal2_modules_t& modules, const game::fixes_signatures_t& game ) {
		const Module thread_module{ game.thread_module };
		if( m_layout->build == build_t::gcc ) {
			m_tls_address = thread_module.export_function< tls_address_fn_t >( game.tls_address_export );
			m_event_wait  = modules.m_tier0.export_function< event_wait_fn_t >( game.event_wait_export );
			m_mem_alloc   = modules.m_tier0.export_function< sdk::IMemAlloc** >( game.mem_alloc_export );
			return m_tls_address && m_event_wait && m_mem_alloc;
		}

		m_tls_get_value   = thread_module.export_function< tls_get_value_fn_t >( game.tls_get_value_export );
		m_tls_set_value   = thread_module.export_function< tls_set_value_fn_t >( game.tls_set_value_export );
		m_wait_for_object = thread_module.export_function< wait_for_object_fn_t >( game.wait_for_object_export );
		return m_tls_get_value && m_tls_set_value && m_wait_for_object;
	}

	bool QueuedFrames::find_code( const Module& module, const game::fixes_signatures_t& game, code_t& code ) const {
		const layout_t& layout  = *m_layout;
		code.m_end_frame        = module.find( game.materials_end_frame );
		code.m_begin_frame      = module.find( game.materials_begin_frame );
		const bool by_vmt       = layout.vmt_materials_create_context != 0;
		code.m_ctor             = by_vmt ? Address{ } : module.find( game.materials_queued_context_ctor );
		const Address lock_data = module.find( game.materials_lock_render_data );
		code.m_stack_init       = module.find( game.materials_memory_stack_init );
		code.m_stack_term       = module.find( game.materials_memory_stack_term );
		code.m_force_single     = module.find( game.materials_force_single_threaded );
		if( !code.m_end_frame || !code.m_begin_frame || ( !code.m_ctor && !by_vmt ) || !lock_data ||
		    !code.m_stack_init || !code.m_stack_term || !code.m_force_single )
			return false;

		code.m_render_data_index  = lock_data.operand( layout.lock_render_data_index );
		code.m_render_data_stacks = lock_data.operand( layout.lock_render_data_stacks );
		return module.contains( code.m_render_data_index, sizeof( int ) ) &&
		       module.contains(
		           code.m_render_data_stacks,
		           static_cast< std::size_t >( layout.third_render_data_stack + layout.render_data_buffer_size ) );
	}

	// what EndFrame's own body names: the engine's globals and the functions it
	// flips a frame with.
	bool QueuedFrames::read_end_frame( const portal2_modules_t& modules, const code_t& code ) {
		const layout_t& layout         = *m_layout;
		const Address   end_frame      = code.m_end_frame;
		const Address   in_main_thread = layout.build == build_t::gcc
		                                     ? rel32_target( end_frame, layout.op_in_main_thread )
		                                     : imported( layout, end_frame, layout.op_in_main_thread );
		const Address   thread_pool    = imported( layout, end_frame, layout.op_thread_pool );
		const Address   vprof          = imported( layout, end_frame, layout.op_vprof );
		if( !modules.m_tier0.contains( in_main_thread ) || !thread_pool )
			return false;

		if( !find_tls_slot( modules.m_material_system, end_frame ) )
			return false;

		m_in_main_thread     = in_main_thread.as< in_main_thread_fn_t >( );
		m_vprof_enabled      = vprof ? vprof.add( layout.vprof_enabled ).as< const int* >( ) : nullptr;
		m_queue_mode_cvar    = immediate< Address >( end_frame, layout.op_queue_mode ).as< con_var_t** >( );
		m_shader_api         = immediate< Address >( end_frame, layout.op_shader_api ).as< sdk::CShaderAPI** >( );
		m_thread_pool        = thread_pool.as< sdk::IThreadPool** >( );
		m_begin_queue        = rel32_target( end_frame, layout.op_begin_queue ).as< begin_queue_fn_t >( );
		m_end_queue          = rel32_target( end_frame, layout.op_end_queue ).as< end_queue_fn_t >( );
		m_context_shutdown   = rel32_target( end_frame, layout.op_context_shutdown ).as< context_shut_fn_t >( );
		m_allocate           = rel32_target( end_frame, layout.op_allocate ).as< allocate_fn_t >( );
		m_thread_execute     = immediate< Address >( end_frame, layout.op_thread_execute ).as< thread_execute_fn_t >( );
		m_context_construct  = code.m_ctor.as< context_ctor_fn_t >( );
		m_render_data_index  = code.m_render_data_index.as< int* >( );
		m_render_data_stacks = code.m_render_data_stacks.as< std::uint8_t* >( );
		m_stack_init         = code.m_stack_init.as< stack_init_fn_t >( );
		m_stack_term         = code.m_stack_term.as< stack_term_fn_t >( );
		return true;
	}

	// the TLS slot: MSVC keeps its kernel32 index in a variable. GCC adds
	// a constant to a relocated address (the next instruction's, which
	// shows the relocation happened) for its GOT, and the TLS index (a
	// module id and an offset) sits at a displacement from that.
	bool QueuedFrames::find_tls_slot( const Module& module, Address end_frame ) {
		const layout_t& layout = *m_layout;
		if( layout.build == build_t::gcc ) {
			const Address next_instruction = end_frame.add( layout.op_tls_got.m_offset - 2 );
			const Address got              = immediate< Address >( end_frame, layout.op_tls );
			if( got != next_instruction )
				return false;
			const Address entry = got.add( immediate< std::int32_t >( end_frame, layout.op_tls_got ) )
			                          .add( immediate< std::int32_t >( end_frame, layout.op_tls_index ) );
			if( !module.contains( entry, 2 * sizeof( std::uint32_t ) ) )
				return false;
			m_tls_index_entry = entry.as< void* >( );
		} else {
			const Address tls_object = immediate< Address >( end_frame, layout.op_tls );
			if( !module.contains( tls_object, sizeof( std::uint32_t ) ) )
				return false;
			m_tls_index = *tls_object.as< const std::uint32_t* >( );
		}

		return true;
	}

	// the functions EndFrame makes and waits for its jobs with. every code
	// target and vtable must be material-system code or data.
	bool QueuedFrames::read_job_functions( const portal2_modules_t& modules, Address end_frame ) {
		const layout_t&               layout = *m_layout;
		std::array< const void*, 12 > targets{
		    reinterpret_cast< const void* >( m_begin_queue ), reinterpret_cast< const void* >( m_end_queue ),
		    reinterpret_cast< const void* >( m_context_shutdown ), reinterpret_cast< const void* >( m_allocate ),
		    reinterpret_cast< const void* >( m_thread_execute ) };
		std::size_t count = 5;
		if( layout.build == build_t::gcc ) {
			m_event_construct      = rel32_target( end_frame, layout.op_event_construct ).as< event_construct_fn_t >( );
			m_job_pool             = rel32_target( end_frame, layout.op_job_pool ).as< job_pool_fn_t >( );
			m_job_vtable           = immediate< void* >( end_frame, layout.op_job_vtable );
			m_job_vtable_secondary = immediate< void* >( end_frame, layout.op_job_vtable_secondary );
			if( !modules.m_tier0.contains( Address{ reinterpret_cast< void* >( m_event_construct ) } ) )
				return false;
			targets[ count++ ] = reinterpret_cast< const void* >( m_job_pool );
			targets[ count++ ] = m_job_vtable;
			targets[ count++ ] = m_job_vtable_secondary;
		} else {
			m_job_finished     = rel32_target( end_frame, layout.op_job_finished ).as< job_finished_fn_t >( );
			m_job_wait         = rel32_target( end_frame, layout.op_job_wait ).as< job_wait_fn_t >( );
			m_end_marker       = immediate< Address >( end_frame, layout.op_end_marker ).as< void* >( );
			m_begin_marker     = immediate< Address >( end_frame, layout.op_begin_marker ).as< void* >( );
			m_queue_functor    = rel32_target( end_frame, layout.op_queue_functor ).as< queue_functor_fn_t >( );
			m_job_construct    = rel32_target( end_frame, layout.op_job_construct ).as< job_construct_fn_t >( );
			m_priority_cvar    = immediate< Address >( end_frame, layout.op_priority ).as< con_var_t** >( );
			m_context_init     = rel32_target( end_frame, layout.op_context_init ).as< context_init_fn_t >( );
			targets[ count++ ] = reinterpret_cast< const void* >( m_job_finished );
			targets[ count++ ] = reinterpret_cast< const void* >( m_job_wait );
			targets[ count++ ] = m_end_marker;
			targets[ count++ ] = m_begin_marker;
			targets[ count++ ] = reinterpret_cast< const void* >( m_queue_functor );
			targets[ count++ ] = reinterpret_cast< const void* >( m_job_construct );
			targets[ count++ ] = reinterpret_cast< const void* >( m_context_init );
		}

		for( std::size_t index = 0; index < count; ++index ) {
			if( !modules.m_material_system.contains( Address{ const_cast< void* >( targets[ index ] ) } ) )
				return false;
		}

		return true;
	}

	bool QueuedFrames::hook( void** end_slot, void** begin_slot, Address force_single,
	                         const game::fixes_signatures_t& game ) {
		if( !m_end_frame.install( end_slot, reinterpret_cast< void* >( &EndFrame ) ) ) {
			m_instance  = nullptr;
			m_materials = nullptr;
			return false;
		}

		if( !m_begin_frame.install( begin_slot, reinterpret_cast< void* >( &BeginFrame ) ) ) {
			m_end_frame.remove( );
			m_instance  = nullptr;
			m_materials = nullptr;
			return false;
		}

		// without the drain before ForceSingleThreaded a save can leave a
		// frame in the private context, so the ring needs both.
		if( !m_force_single.install( force_single.as< void* >( ), game.materials_force_single_threaded_prologue,
		                             reinterpret_cast< void* >( &ForceSingleThreaded ) ) ) {
			m_begin_frame.remove( );
			m_end_frame.remove( );
			m_instance  = nullptr;
			m_materials = nullptr;
			return false;
		}

		m_force_single_original.store( reinterpret_cast< void_fn_t >( m_force_single.trampoline( ) ),
		                               std::memory_order_release );
		return true;
	}

	void QueuedFrames::remove( ) {
		if( m_instance == this && m_materials && m_active && m_in_main_thread && m_in_main_thread( ) )
			drain( m_materials );
		m_begin_frame.remove( );
		if( m_third_stack && !m_active && *m_render_data_index < 2 ) {
			m_stack_term( render_data_stack( 2 ) );
			std::memset( render_data_stack( 2 ), 0, static_cast< std::size_t >( m_layout->render_data_stack_size ) );
			m_third_stack = false;
		}
		m_end_frame.remove( );
		if( m_force_single.remove( ) )
			m_force_single_original.store( nullptr, std::memory_order_release );
		m_active = false;
		release_context( );
		m_contexts  = { };
		m_jobs      = { };
		m_materials = nullptr;
		if( m_instance == this )
			m_instance = nullptr;
	}

	void QueuedFrames::release_context( ) {
		if( !m_private || m_active )
			return;

		if( m_context_shutdown )
			m_context_shutdown( m_private );
		// what its destructor would let go and Shutdown doesn't: the call
		// queue's 8 MB reservation. a savestate releases the context each
		// time, and the leak ran a 32-bit game out of memory.
		if( m_layout->queued_context_call_stack )
			m_stack_term( reinterpret_cast< std::uint8_t* >( m_private ) + m_layout->queued_context_call_stack );
		// CreateRenderContext took it from the engine's allocator.
		if( m_layout->vmt_materials_create_context )
			( *m_mem_alloc )->Free( m_private );
		else
			::operator delete( m_private, context_alignment );
		m_private       = nullptr;
		m_contexts[ 2 ] = nullptr;
	}

	void QueuedFrames::prepare_savestate( ) {
		if( m_job_pool && m_materials )
			m_job_pool( m_materials );

		release_context( );
	}

	// the render context this thread records into, as the engine keeps it.
	void* QueuedFrames::tls_context( ) const noexcept {
		if( m_tls_address )
			return *m_tls_address( m_tls_index_entry );
		return m_tls_get_value( m_tls_index );
	}

	// the context this thread records into: one of the ring, or none.
	sdk::CMatQueuedRenderContext* QueuedFrames::recording_context( ) const noexcept {
		const void* current = tls_context( );
		for( sdk::CMatQueuedRenderContext* context : m_contexts )
			if( context && context == current )
				return context;
		return nullptr;
	}

	void QueuedFrames::set_recording_context( void* context ) noexcept {
		if( m_tls_address )
			*m_tls_address( m_tls_index_entry ) = context;
		else
			m_tls_set_value( m_tls_index, context );
	}

	// the fast path reproduces EndFrame's own decision: queued threaded mode
	// now and after this frame, no profiler scope to balance, and a frame the
	// engine would process at all.
	bool QueuedFrames::fast_path_allowed( sdk::CMaterialSystem* materials ) const noexcept {
		if( depth( ) < 2 || !m_in_main_thread( ) || materials->thread_mode( ) != 2 )
			return false;
		if( !materials->can_end_frame( ) )
			return false;
		if( m_vprof_enabled && *m_vprof_enabled != 0 )
			return false;

		int desired = ( *m_queue_mode_cvar )->m_integer;
		if( desired < 0 )
			desired = materials->default_thread_mode( );
		sdk::CShaderAPI* shader_api = *m_shader_api;
		if( !shader_api || !shader_api->threading_allowed( ) || !materials->threading_allowed( ) )
			return false;
		if( materials->force_single_threaded( ) || materials->pending_deletions( ) != 0 )
			return false;
		return desired == 2;
	}

	// the third context is constructed and initialised exactly as the
	// engine's two embedded ones are: through its constructor and Init, or,
	// where the build inlines the constructor, by IMaterialSystem's own
	// CreateRenderContext (which also begins its queue from the hardware
	// context; the ring begins it again before recording into it).
	bool QueuedFrames::ensure_private_context( sdk::CMaterialSystem* materials ) {
		if( m_private )
			return true;
		if( !ensure_third_stack( ) )
			return false;

		const layout_t&               layout = *m_layout;
		sdk::CMatQueuedRenderContext* context{ };
		if( layout.vmt_materials_create_context ) {
			context = materials->CreateRenderContext( );
		} else {
			context = static_cast< sdk::CMatQueuedRenderContext* >( ::operator new(
			    static_cast< std::size_t >( layout.queued_context_size ), context_alignment, std::nothrow ) );
			if( context ) {
				std::memset( static_cast< void* >( context ), 0,
				             static_cast< std::size_t >( layout.queued_context_size ) );
				m_context_construct( context );
				m_context_init( context, materials, materials->hardware_context( ) );
			}
		}
		if( !context )
			return false;
		m_private       = context;
		m_contexts[ 2 ] = context;
		return true;
	}

	// the engine's two stacks are an array; the third overlays the buffer
	// after them.
	void* QueuedFrames::render_data_stack( std::size_t index ) const noexcept {
		const std::ptrdiff_t offset = index < 2
		                                  ? static_cast< std::ptrdiff_t >( index ) * m_layout->render_data_stack_size
		                                  : m_layout->third_render_data_stack;
		return m_render_data_stacks + offset;
	}

	// the third render-data stack, set up like the engine's two.
	bool QueuedFrames::ensure_third_stack( ) {
		if( m_third_stack )
			return true;
		const auto* engine_stack = static_cast< const sdk::CMemoryStack* >( render_data_stack( 0 ) );
		void*       stack        = render_data_stack( 2 );
		std::memset( stack, 0, static_cast< std::size_t >( m_layout->render_data_stack_size ) );
		if( !m_stack_init( stack, nullptr, engine_stack->m_maxSize, engine_stack->commit_size( ), 0,
		                   engine_stack->m_alignment ) )
			return false;
		m_third_stack = true;
		return true;
	}

	void QueuedFrames::release_job( sdk::CJob*& job ) noexcept {
		if( job ) {
			job->Release( );
			job = nullptr;
		}
	}

	// a job around our functor, exactly as EndFrame builds its own.
	sdk::CJob* QueuedFrames::create_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous ) {
		if( previous )
			previous->AddRef( );
		auto* functor = new( std::nothrow ) frame_functor_t( this, context, previous );
		if( !functor ) {
			if( previous )
				previous->Release( );
			return nullptr;
		}
		sdk::CJob* job = build_job( functor );
		if( !job ) {
			if( previous )
				previous->Release( );
			delete functor;
		}
		return job;
	}

	// MSVC's EndFrame calls CFunctorJob's constructor and may mark the job
	// for the queue; GCC's builds it in place: its fields, its completion
	// event, its vtables and the functor.
	sdk::CJob* QueuedFrames::build_job( void* functor ) noexcept {
		const layout_t& layout = *m_layout;
		void*           memory = m_allocate( layout.job_size );
		if( !memory )
			return nullptr;
		if( layout.build == build_t::msvc ) {
			sdk::CJob* job = m_job_construct( memory, functor, nullptr );
			if( *m_priority_cvar && ( *m_priority_cvar )->m_integer != 0 )
				job->m_flags( ) |= layout.job_flag_queue;
			return job;
		}

		std::memset( memory, 0, layout.job_size );
		auto* job = static_cast< sdk::CJob* >( memory );
		job->set_first_fields( );
		m_event_construct( job->m_CompleteEvent( ), true );
		job->set_functor( m_job_vtable, m_job_vtable_secondary, functor );
		return job;
	}

	// a job goes to the thread pool EndFrame uses: g_pThreadPool on MSVC,
	// the material system's own one-thread pool on GCC.
	void QueuedFrames::add_job( sdk::CMaterialSystem* materials, sdk::CJob* job ) {
		sdk::IThreadPool* pool = m_layout->build == build_t::gcc ? m_job_pool( materials ) : *m_thread_pool;
		pool->AddJob( job );
	}

	bool QueuedFrames::job_finished( sdk::CJob* job ) const noexcept {
		return m_layout->build == build_t::msvc ? m_job_finished( job ) : !job->waiting( );
	}

	// the main thread's wait, as EndFrame's: the job's own WaitForFinish on
	// MSVC, g_pThreadPool's YieldWait on GCC.
	void QueuedFrames::wait_job( sdk::CJob* job ) const {
		if( job_finished( job ) )
			return;
		if( m_layout->build == build_t::msvc ) {
			m_job_wait( job, wait_forever );
			return;
		}
		sdk::IThreadPool* pool = *m_thread_pool;
		if( !pool ) {
			wait_job_event( job );
			return;
		}
		pool->YieldWait( &job, 1, true, wait_forever );
		while( !job_finished( job ) )
			std::this_thread::yield( );
	}

	// a plain wait on the job's completion event: the pool's YieldWait
	// would run other queued jobs on this worker meanwhile.
	void QueuedFrames::wait_job_event( sdk::CJob* job ) const {
		void* event = job->m_CompleteEvent( );
		if( m_layout->build == build_t::gcc )
			m_event_wait( event, wait_forever );
		else if( void* handle = *static_cast< void** >( event ) )
			m_wait_for_object( handle, wait_forever );
		while( !job_finished( job ) )
			std::this_thread::yield( );
	}

	// worker thread: finish the frame before this one, then replay this one.
	void QueuedFrames::execute_job( sdk::CMatQueuedRenderContext* context, sdk::CJob* previous_job ) {
		if( previous_job ) {
			if( !job_finished( previous_job ) )
				wait_job_event( previous_job );
			previous_job->Release( );
		}
		m_thread_execute( m_materials, context );
	}

	// one queued-mode frame flip with three contexts: hand the recorded
	// context to a job, record the next frame into the context whose job is
	// the oldest, after waiting for that one only.
	void QueuedFrames::run_ring( sdk::CMaterialSystem* materials ) {
		sdk::CMatQueuedRenderContext* recording = recording_context( );
		if( !recording ) {
			// not one of ours: the engine must be mid-switch; take its view.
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
		materials->frame_hook( );
		// the system hook applies config changes, through ForceSingleThreaded
		// when they need it, which drained the ring: the engine then skips the
		// flip, and its single-threaded tail runs in the next EndFrame.
		if( !m_active ) {
			materials->in_end_frame( ) = 0;
			return;
		}

		// the next recording context: the one whose job is oldest (or none).
		const std::size_t next = oldest_context( recording_index );
		if( m_jobs[ next ] ) {
			wait_job( m_jobs[ next ] );
			release_job( m_jobs[ next ] );
		}

		// the newest job is the one this frame's job must follow.
		sdk::CJob* const newest = newest_job( );

		// MSVC's EndFrame brackets each frame's calls with marker functors;
		// GCC's has none.
		sdk::CShaderAPI* shader_api = *m_shader_api;
		if( m_queue_functor )
			m_queue_functor( recording->own_call_queue( ), shader_api, m_end_marker );
		m_begin_queue( m_contexts[ next ], recording );
		if( m_queue_functor )
			m_queue_functor( m_contexts[ next ]->own_call_queue( ), shader_api, m_begin_marker );
		set_recording_context( m_contexts[ next ] );

		// the next frame's render data lives in its context's stack, so the
		// stacks rotate with the contexts and a stack is reused only after the
		// job that read it was waited for above. The index itself moves in the
		// BeginFrame hook: until then it stays on the stack just recorded, as
		// the engine leaves it, so the engine's single current-alloc-point
		// still belongs to the indexed stack.
		m_render_data_target = m_context_stack[ next ];
		if( next < 2 )
			materials->current_context_index( ) = static_cast< int >( next );

		sdk::CJob* job = create_job( recording, newest );
		if( job ) {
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

	// adopt the engine's in-flight job: it replays the context that is
	// not the recording one. the engine flips the context index only
	// in queued EndFrames but the stack index in every BeginFrame, so
	// after single-threaded frames (Mel's maps force mat_queue_mode 0
	// after spawn) context k need not record into stack k: take each
	// context's stack from the index the frame was recorded with.
	void QueuedFrames::adopt_engine_job( sdk::CMaterialSystem* materials, sdk::CMatQueuedRenderContext* recording ) {
		const int recorded_stack = *m_render_data_index == 1 ? 1 : 0;
		for( std::size_t index = 0; index < 2; ++index )
			m_context_stack[ index ] = m_contexts[ index ] == recording ? recorded_stack : 1 - recorded_stack;
		m_context_stack[ 2 ]  = 2;
		m_jobs                = { };
		m_job_order           = { };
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

	std::size_t QueuedFrames::oldest_context( std::size_t recording_index ) const noexcept {
		std::size_t next = recording_index;
		int         best = 0x7fffffff;
		for( std::size_t index = 0; index < m_contexts.size( ); ++index ) {
			if( index == recording_index || !m_contexts[ index ] )
				continue;
			const int order = m_jobs[ index ] ? m_job_order[ index ] : -1;
			if( order < best ) {
				best = order;
				next = index;
			}
		}

		return next;
	}

	sdk::CJob* QueuedFrames::newest_job( ) const noexcept {
		sdk::CJob* newest       = nullptr;
		int        newest_order = -1;
		for( std::size_t index = 0; index < m_contexts.size( ); ++index )
			if( m_jobs[ index ] && m_job_order[ index ] > newest_order ) {
				newest       = m_jobs[ index ];
				newest_order = m_job_order[ index ];
			}

		return newest;
	}

	// back to the engine's two-context state: every job finished, and the
	// frame recorded into the private context replayed here as mode 1 does.
	void QueuedFrames::drain( sdk::CMaterialSystem* materials ) {
		if( !m_active )
			return;
		m_drained.fetch_add( 1, std::memory_order_relaxed );

		for( int round = 0; round < 3; ++round ) {
			std::size_t oldest = m_contexts.size( );
			int         order  = 0x7fffffff;
			for( std::size_t index = 0; index < m_contexts.size( ); ++index )
				if( m_jobs[ index ] && m_job_order[ index ] < order ) {
					order  = m_job_order[ index ];
					oldest = index;
				}
			if( oldest == m_contexts.size( ) )
				break;
			wait_job( m_jobs[ oldest ] );
			release_job( m_jobs[ oldest ] );
		}

		// every job has finished: only the frame still recording owns render
		// data, and if that is the third stack the engine's next flip must
		// land on one of its own two.
		m_render_data_target = -1;
		if( *m_render_data_index > 1 )
			*m_render_data_index = 0;

		sdk::CMatQueuedRenderContext* recording = recording_context( );
		if( recording == m_private && m_private ) {
			const int                     index  = materials->current_context_index( ) & 1;
			sdk::CMatQueuedRenderContext* engine = m_contexts[ index ];
			m_begin_queue( engine, m_private );
			set_recording_context( materials->hardware_context( ) );
			m_end_queue( m_private, true );
			set_recording_context( engine );
			materials->current_context_index( ) = index;
		} else if( recording == m_contexts[ 0 ] || recording == m_contexts[ 1 ] ) {
			materials->current_context_index( ) = recording == m_contexts[ 1 ] ? 1 : 0;
		}
		m_active = false;
	}

	// the engine's flip (MarkRenderDataUnused) sets index = 1 - index, frees
	// that stack, and BeginFrame records into it. steer it onto the stack of
	// the context recording this frame, whose job was waited for, so the
	// flip never resets a stack a job in flight still reads (Portal Stories:
	// Mel crashed in studiorender within seconds of a load).
	//
	// two engine slots must hold the right stacks for the call: the one the
	// index names before the flip must hold the stack just recorded, as the
	// engine leaves it (CMatRenderContext::OnRenderDataUnreferenced frees the
	// indexed stack whenever the shared lock count drops to zero); the one
	// the flip lands on must hold the target. the third stack has no slot of
	// its own, so it is parked in whichever of the two needs it and swapped
	// back after the call.
	void P2SR_THISCALL_HOOK QueuedFrames::BeginFrame( void* self P2SR_EDX, float frame_time ) {
		QueuedFrames* ring     = m_instance;
		const auto    original = ring ? ring->m_begin_frame.previous< begin_frame_fn_t >( ) : nullptr;
		if( !original )
			return;

		const int target = ring->m_render_data_target;
		int&      index  = *ring->m_render_data_index;
		if( !ring->m_active || target < 0 ) {
			original( self, frame_time );
			return;
		}

		const int recorded = index;
		const int landing  = target < 2 ? target : ( recorded == 1 ? 0 : 1 );
		const int before   = 1 - landing;
		const int park     = target == 2 ? landing : ( recorded == 2 ? before : -1 );

		std::uint8_t* const third = static_cast< std::uint8_t* >( ring->render_data_stack( 2 ) );
		std::uint8_t* const slot  = park >= 0 ? static_cast< std::uint8_t* >( ring->render_data_stack( park ) )
		                                      : nullptr;
		const std::size_t   size  = static_cast< std::size_t >( ring->m_layout->render_data_stack_size );
		std::uint8_t        engine_stack[ max_render_data_stack_size ];
		if( slot ) {
			std::memcpy( engine_stack, slot, size );
			std::memcpy( slot, third, size );
		}
		index = before;
		original( self, frame_time );
		// BeginFrame returns early outside the main thread or mid-frame.
		const bool flipped = index == landing;
		if( slot ) {
			std::memcpy( third, slot, size );
			std::memcpy( slot, engine_stack, size );
		}
		index = flipped ? target : recorded;
	}

	// CMaterialSystem::ForceSingleThreaded (a save, a load, a config change)
	// waits for m_pActiveAsyncJob, replays and shuts down the engine's two
	// queued contexts and renders on the hardware context from then on; the
	// private third is not among them. A frame being recorded into it would
	// stay in its call queue, and its replay after the ring resumes ran
	// functors whose objects were long gone. Draining first waits for
	// every job and replays that frame here, in order, as the engine does
	// with its own two.
	void P2SR_THISCALL_HOOK QueuedFrames::ForceSingleThreaded( sdk::CMaterialSystem* self P2SR_EDX ) {
		QueuedFrames* ring = m_instance;
		if( ring && ring->m_active && self == ring->m_materials && ring->m_in_main_thread( ) )
			ring->drain( self );
		if( const void_fn_t original = m_force_single_original.load( std::memory_order_acquire ) )
			original( self );
	}

	void P2SR_THISCALL_HOOK QueuedFrames::EndFrame( sdk::CMaterialSystem* self P2SR_EDX ) {
		QueuedFrames* ring     = m_instance;
		const auto    original = ring ? ring->m_end_frame.previous< end_frame_fn_t >( ) : nullptr;
		if( !original )
			return;

		if( ring->fast_path_allowed( self ) && ( ring->m_private || ring->ensure_private_context( self ) ) ) {
			ring->run_ring( self );
			return;
		}
		ring->drain( self );
		original( self );
	}

}
