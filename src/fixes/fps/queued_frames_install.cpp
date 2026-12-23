#include "queued_frames.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interfaces.h"
#include "interfaces/material_system.h"
#include "vmt.h"

#include <vector>

// finds the engine's side of the frame-queue ring and hooks it. every address is read from the material system's own
// code and checked against the build's layout first (docs/re/fixes.md, materials_layout).
namespace p2sr {

	namespace {
		using material_system::layout_t;
		using material_system::operand_t;

		// more slots than CMaterialSystem's vtable has.
		constexpr std::size_t max_vtable_slots{ 200 };

		// this build has the operand.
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

		// the address of a tier0 or vstdlib global EndFrame reads: MSVC's operand is the import slot holding it, GCC's
		// the relocated address.
		Address imported( const layout_t& layout, Address function, const operand_t& operand ) noexcept {
			const Address value = immediate< Address >( function, operand );
			return layout.build == material_system::build_t::gcc ? value : value.operand( 0 );
		}

		// the slot of a vtable that holds a function, or null.
		void** find_slot( void** table, Address function ) noexcept {
			for( std::size_t index = 0; table && index < max_vtable_slots; ++index )
				if( table[ index ] == function.as< void* >( ) )
					return table + index;

			return nullptr;
		}
	}

	bool QueuedFrames::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		if( m_instance || m_end_frame.installed( ) )
			return false;

		if( !modules.m_material_system || !modules.m_tier0 )
			return false;

		auto* materials                      = static_cast< sdk::CMaterialSystem* >( interfaces.material_system( ) );
		const game::fixes_signatures_t* game = game::fixes( );
		if( !materials || !game || !game->materials_end_frame )
			return false;

		// does this OS have a layout, with all the ring needs?
		if( !game::portal2_engine_signatures( ).materials_layout || !complete( sdk::materials_layout( ) ) )
			return false;

		const layout_t& layout = sdk::materials_layout( );
		m_layout               = &layout;

		if( !find_os_functions( modules, *game ) )
			return false;

		code_t code;
		if( !find_code( modules.m_material_system, *game, code ) )
			return false;

		// the live object's table may be a copy another plugin installed, so find both functions in the table the
		// engine actually calls through.
		void** const live       = vmt_of( materials );
		void** const end_slot   = find_slot( live, code.m_end_frame );
		void** const begin_slot = find_slot( live, code.m_begin_frame );
		if( !end_slot || !begin_slot )
			return false;

		// is every operand of EndFrame where the layout says?
		for( const operand_t& operand : operands( layout ) ) {
			if( present( operand ) && !operand_matches( code.m_end_frame, operand ) )
				return false;
		}

		if( !read_end_frame( modules, code ) || !read_job_functions( modules, code.m_end_frame ) )
			return false;

		m_materials = materials;
		m_contexts  = { materials->queued_context( 0 ), materials->queued_context( 1 ), nullptr };

		// the TLS slot must hold a render context (or nothing) on this thread.
		const void* current = tls_context( );
		if( current && current != materials->hardware_context( ) && !recording_context( ) )
			return false;

		m_jobs     = { };
		m_active   = false;
		m_instance = this;

		return hook( end_slot, begin_slot, code.m_force_single, *game );
	}

	// the OS functions the engine reaches its render-context slot and its job events through; without them the ring
	// can't switch contexts.
	bool QueuedFrames::find_os_functions( const portal2_modules_t& modules, const game::fixes_signatures_t& game ) {
		const Module thread_module{ game.thread_module };

		// Linux: the thread-local address, tier0's event wait, and its allocator.
		if( gcc_build( ) ) {
			m_tls_address = thread_module.export_function< tls_address_fn_t >( game.tls_address_export );
			m_event_wait  = modules.m_tier0.export_function< event_wait_fn_t >( game.event_wait_export );
			m_mem_alloc   = modules.m_tier0.export_function< sdk::IMemAlloc** >( game.mem_alloc_export );

			return m_tls_address && m_event_wait && m_mem_alloc;
		}

		// Windows: kernel32's TLS slots and its wait.
		m_tls_get_value   = thread_module.export_function< tls_get_value_fn_t >( game.tls_get_value_export );
		m_tls_set_value   = thread_module.export_function< tls_set_value_fn_t >( game.tls_set_value_export );
		m_wait_for_object = thread_module.export_function< wait_for_object_fn_t >( game.wait_for_object_export );

		return m_tls_get_value && m_tls_set_value && m_wait_for_object;
	}

	bool QueuedFrames::find_code( const Module& module, const game::fixes_signatures_t& game, code_t& code ) const {
		const layout_t& layout = *m_layout;

		// the two functions the ring hooks in the vtable, and the one it detours.
		code.m_end_frame    = module.find( game.materials_end_frame );
		code.m_begin_frame  = module.find( game.materials_begin_frame );
		code.m_force_single = module.find( game.materials_force_single_threaded );
		if( !code.m_end_frame || !code.m_begin_frame || !code.m_force_single )
			return false;

		// what makes a queued context, unless the vtable has a function for it.
		if( layout.vmt_materials_create_context == 0 ) {
			code.m_ctor = module.find( game.materials_queued_context_ctor );
			if( !code.m_ctor )
				return false;
		}

		// what makes a render-data stack, and where the engine's two are.
		const Address lock_data = module.find( game.materials_lock_render_data );
		code.m_stack_init       = module.find( game.materials_memory_stack_init );
		code.m_stack_term       = module.find( game.materials_memory_stack_term );
		if( !lock_data || !code.m_stack_init || !code.m_stack_term )
			return false;

		code.m_render_data_index  = lock_data.operand( layout.lock_render_data_index );
		code.m_render_data_stacks = lock_data.operand( layout.lock_render_data_stacks );

		// the module has to hold all three stacks, the buffer the third overlays included.
		const std::ptrdiff_t stacks_size = layout.third_render_data_stack + layout.render_data_buffer_size;
		return module.contains( code.m_render_data_index, sizeof( int ) ) &&
		       module.contains( code.m_render_data_stacks, static_cast< std::size_t >( stacks_size ) );
	}

	// what EndFrame's own body names: the engine's globals and the functions it flips a frame with.
	bool QueuedFrames::read_end_frame( const portal2_modules_t& modules, const code_t& code ) {
		const layout_t& layout    = *m_layout;
		const Address   end_frame = code.m_end_frame;

		// tier0's ThreadInMainThread, the thread pool and the profiler.
		const Address in_main_thread = gcc_build( ) ? rel32_target( end_frame, layout.op_in_main_thread )
		                                            : imported( layout, end_frame, layout.op_in_main_thread );
		const Address thread_pool    = imported( layout, end_frame, layout.op_thread_pool );
		const Address vprof          = imported( layout, end_frame, layout.op_vprof );
		if( !modules.m_tier0.contains( in_main_thread ) || !thread_pool )
			return false;

		if( !find_tls_slot( modules.m_material_system, end_frame ) )
			return false;

		m_in_main_thread = in_main_thread.as< in_main_thread_fn_t >( );
		m_thread_pool    = thread_pool.as< sdk::IThreadPool** >( );
		m_vprof_enabled  = vprof.add( layout.vprof_enabled ).as< const int* >( );

		// the material system's own globals.
		m_queue_mode_cvar = immediate< Address >( end_frame, layout.op_queue_mode ).as< ConVar** >( );
		m_shader_api      = immediate< Address >( end_frame, layout.op_shader_api ).as< sdk::CShaderAPI** >( );

		// the functions EndFrame calls.
		m_begin_queue      = rel32_target( end_frame, layout.op_begin_queue ).as< begin_queue_fn_t >( );
		m_end_queue        = rel32_target( end_frame, layout.op_end_queue ).as< end_queue_fn_t >( );
		m_context_shutdown = rel32_target( end_frame, layout.op_context_shutdown ).as< context_shut_fn_t >( );
		m_allocate         = rel32_target( end_frame, layout.op_allocate ).as< allocate_fn_t >( );
		m_thread_execute   = immediate< Address >( end_frame, layout.op_thread_execute ).as< thread_execute_fn_t >( );

		// and what find_code( ) found.
		m_context_construct  = code.m_ctor.as< context_ctor_fn_t >( );
		m_render_data_index  = code.m_render_data_index.as< int* >( );
		m_render_data_stacks = code.m_render_data_stacks.as< std::uint8_t* >( );
		m_stack_init         = code.m_stack_init.as< stack_init_fn_t >( );
		m_stack_term         = code.m_stack_term.as< stack_term_fn_t >( );

		return true;
	}

	bool QueuedFrames::find_tls_slot( const Module& module, Address end_frame ) {
		const layout_t& layout = *m_layout;

		// MSVC keeps its kernel32 index in a variable.
		if( !gcc_build( ) ) {
			const Address tls_object = immediate< Address >( end_frame, layout.op_tls );
			if( !module.contains( tls_object, sizeof( std::uint32_t ) ) )
				return false;

			m_tls_index = *tls_object.as< const std::uint32_t* >( );
			return true;
		}

		// GCC adds a constant to a relocated address for its GOT. that address is the next instruction's, which shows
		// the relocation happened.
		const Address next_instruction = end_frame.add( layout.op_tls_got.m_offset - 2 );
		const Address relocated        = immediate< Address >( end_frame, layout.op_tls );
		if( relocated != next_instruction )
			return false;

		// the TLS index (a module id and an offset) sits at a displacement from the GOT.
		const Address got   = relocated.add( immediate< std::int32_t >( end_frame, layout.op_tls_got ) );
		const Address entry = got.add( immediate< std::int32_t >( end_frame, layout.op_tls_index ) );
		if( !module.contains( entry, 2 * sizeof( std::uint32_t ) ) )
			return false;

		m_tls_index_entry = entry.as< void* >( );
		return true;
	}

	// the functions EndFrame makes and waits for its jobs with.
	bool QueuedFrames::read_job_functions( const portal2_modules_t& modules, Address end_frame ) {
		const layout_t& layout = *m_layout;

		// the ones both builds have.
		std::vector< Address > targets{ m_begin_queue, m_end_queue, m_context_shutdown, m_allocate, m_thread_execute };

		// GCC's EndFrame builds the job in place.
		if( gcc_build( ) ) {
			m_event_construct      = rel32_target( end_frame, layout.op_event_construct ).as< event_construct_fn_t >( );
			m_job_pool             = rel32_target( end_frame, layout.op_job_pool ).as< job_pool_fn_t >( );
			m_job_vtable           = immediate< void* >( end_frame, layout.op_job_vtable );
			m_job_vtable_secondary = immediate< void* >( end_frame, layout.op_job_vtable_secondary );

			if( !modules.m_tier0.contains( m_event_construct ) )
				return false;

			targets.insert( targets.end( ), { m_job_pool, m_job_vtable, m_job_vtable_secondary } );
		}

		// MSVC's calls helpers for it, and puts markers around a frame's calls.
		else {
			m_job_finished  = rel32_target( end_frame, layout.op_job_finished ).as< job_finished_fn_t >( );
			m_job_wait      = rel32_target( end_frame, layout.op_job_wait ).as< job_wait_fn_t >( );
			m_end_marker    = immediate< Address >( end_frame, layout.op_end_marker ).as< void* >( );
			m_begin_marker  = immediate< Address >( end_frame, layout.op_begin_marker ).as< void* >( );
			m_queue_functor = rel32_target( end_frame, layout.op_queue_functor ).as< queue_functor_fn_t >( );
			m_job_construct = rel32_target( end_frame, layout.op_job_construct ).as< job_construct_fn_t >( );
			m_priority_cvar = immediate< Address >( end_frame, layout.op_priority ).as< ConVar** >( );
			m_context_init  = rel32_target( end_frame, layout.op_context_init ).as< context_init_fn_t >( );

			targets.insert( targets.end( ), { m_job_finished, m_job_wait, m_end_marker, m_begin_marker, m_queue_functor,
			                                  m_job_construct, m_context_init } );
		}

		// every code target and vtable must be the material system's code or data.
		for( const Address target : targets ) {
			if( !modules.m_material_system.contains( target ) )
				return false;
		}

		return true;
	}

	bool QueuedFrames::hook( void** end_slot, void** begin_slot, Address force_single,
	                         const game::fixes_signatures_t& game ) {
		// without the drain before ForceSingleThreaded a save can leave a frame in the private context, so the ring
		// needs all three.
		if( !m_end_frame.install( end_slot, reinterpret_cast< void* >( &EndFrame ) ) ||
		    !m_begin_frame.install( begin_slot, reinterpret_cast< void* >( &BeginFrame ) ) ||
		    !m_force_single.install( force_single.as< void* >( ), game.materials_force_single_threaded_prologue,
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

}
