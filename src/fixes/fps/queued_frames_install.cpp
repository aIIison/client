#include "queued_frames.h"

#include "address.h"
#include "fixes.h"
#include "fps/material_cache_flush.h"
#include "linux_build.h"
#include "vmt.h"

#include <vector>

// finds the engine's side of the frame-queue ring and hooks it. most of it is named by the code of
// CMaterialSystem::EndFrame, which is checked against what materialsystem/end_frame.h says first (docs/re/fixes.md,
// "The layout").
namespace p2sr {

	namespace end_frame = sdk::end_frame;

	namespace {
		// more than CMaterialSystem's method table has.
		constexpr std::size_t max_methods{ 200 };

		// the entry of an object's method table that holds a function, or null.
		void** find_method( void** methods, Address function ) noexcept {
			for( std::size_t index = 0; methods && index < max_methods; ++index )
				if( methods[ index ] == function.as< void* >( ) )
					return methods + index;

			return nullptr;
		}
	}

	QueuedFrames::QueuedFrames( )
	    : Feature{ "frame_queue_depth", "frames the render thread may run behind the game (1 = the engine's one)" } {
		row( "Frame rate & latency", "Render queue depth",
		     "Frames the renderer may work behind the game. 1 is the game's own, 2 can be smoother." );
		performance( );
		range( 1, 2, 1 );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );

		// its hook changes the bytes that one finds ForceSingleThreaded by.
		after< MaterialCacheFlush >( );
	}

	void QueuedFrames::install( ) {
		const Fixes& fixes = get< Fixes >( );

		if( set_up( fixes.modules( ), fixes.interfaces( ) ) )
			listen< &QueuedFrames::on_frame >( );
		else
			fail( "optional frame-queue ring unavailable" );
	}

	bool QueuedFrames::set_up( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		if( !modules.m_material_system || !modules.m_tier0 )
			return false;

		auto* const materials = static_cast< sdk::CMaterialSystem* >( interfaces.material_system( ) );
		if( !materials || !find_os_functions( ) || !find_render_data( modules.m_material_system ) )
			return false;

		// is everything in EndFrame where it should be?
		const Address code = ( &sdk::CMaterialSystem::EndFrame ).m_address;
		if( !code )
			return false;

		for( const end_frame::operand_t& operand : end_frame::operands ) {
			if( operand.present( ) && !operand.matches( code ) )
				return false;
		}

		if( !read_end_frame( modules, code ) || !read_job_functions( modules, code ) )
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

		if( hook( code, modules.m_material_system ) )
			return true;

		m_instance  = nullptr;
		m_materials = nullptr;
		return false;
	}

	// the functions the engine reaches its render-context slot and its job events through; without them the ring can't
	// switch contexts.
	bool QueuedFrames::find_os_functions( ) {
		m_tls_get_addr = &sdk::tls_get_addr;
		m_event_wait   = &sdk::CThreadSyncObject::Wait;

		// on Windows the context isn't the engine's: make_context allocates it.
		m_mem_alloc = os::linux_build ? &sdk::g_pMemAlloc : nullptr;

		m_tls_get_value   = &sdk::TlsGetValue;
		m_tls_set_value   = &sdk::TlsSetValue;
		m_wait_for_object = &sdk::WaitForSingleObject;

		return os::linux_build ? m_tls_get_addr && m_event_wait && m_mem_alloc
		                       : m_tls_get_value && m_tls_set_value && m_wait_for_object;
	}

	// what makes a third stack of render data and a third context, and where the engine's two stacks are.
	bool QueuedFrames::find_render_data( const Module& module ) {
		if( !&sdk::CMemoryStack::Init || !&sdk::CMemoryStack::Term )
			return false;

		// Linux has a virtual function for the context.
		if( !os::linux_build && !&sdk::CMatQueuedRenderContext::construct )
			return false;

		const found_signature_t render_data = sdk::CMaterialSystem::render_data.find( );
		const Address           index       = render_data.mark( 1 ).lead( );
		const Address           stacks      = render_data.mark( 2 ).lead( );

		// the module has to hold all three stacks, and what the third one overlays.
		constexpr std::size_t two_stacks{ 2 * sdk::CMemoryStack::size };
		static_assert( sdk::CMaterialSystem::bytes_after_stacks >= sdk::CMemoryStack::size );

		if( !module.contains( index, sizeof( int ) ) ||
		    !module.contains( stacks, two_stacks + sdk::CMaterialSystem::bytes_after_stacks ) )
			return false;

		m_render_data_index  = index.as< int* >( );
		m_render_data_stacks = stacks.as< std::uint8_t* >( );
		return true;
	}

	// the engine's globals and the functions it flips a frame with.
	bool QueuedFrames::read_end_frame( const portal2_modules_t& modules, Address code ) {
		// tier0's ThreadInMainThread, the thread pool and the profiler.
		const Address in_main_thread = os::linux_build ? end_frame::in_main_thread.called( code )
		                                               : end_frame::in_main_thread.imported( code );
		const Address thread_pool    = end_frame::thread_pool.imported( code );
		if( !modules.m_tier0.contains( in_main_thread ) || !thread_pool )
			return false;

		if( !find_tls_slot( modules.m_material_system, code ) )
			return false;

		m_in_main_thread = in_main_thread.as< decltype( m_in_main_thread ) >( );
		m_thread_pool    = thread_pool.as< sdk::IThreadPool** >( );
		m_vprof_enabled  = end_frame::vprof_enabled( code );

		// the material system's own globals.
		m_queue_mode_cvar = end_frame::queue_mode.value( code ).as< sdk::ConVar** >( );
		m_shader_api      = end_frame::shader_api.value( code ).as< sdk::CShaderAPI** >( );

		// the functions EndFrame calls.
		m_begin_queue      = end_frame::begin_queue.called( code ).as< decltype( m_begin_queue ) >( );
		m_end_queue        = end_frame::end_queue.called( code ).as< decltype( m_end_queue ) >( );
		m_context_shutdown = end_frame::context_shutdown.called( code ).as< decltype( m_context_shutdown ) >( );
		m_allocate         = end_frame::allocate.called( code ).as< decltype( m_allocate ) >( );
		m_thread_execute   = end_frame::thread_execute.value( code ).as< decltype( m_thread_execute ) >( );

		return true;
	}

	bool QueuedFrames::find_tls_slot( const Module& module, Address code ) {
		// MSVC keeps its kernel32 index in a variable.
		if( !os::linux_build ) {
			const Address tls_object = end_frame::tls.value( code );
			if( !module.contains( tls_object, sizeof( std::uint32_t ) ) )
				return false;

			m_tls_index = *tls_object.as< const std::uint32_t* >( );
			return true;
		}

		// GCC adds a constant to a relocated address for its GOT. that address is the next instruction's, which shows
		// the relocation happened.
		const Address next_instruction = code.add( end_frame::tls_got.m_offset - 2 );
		const Address relocated        = end_frame::tls.value( code );
		if( relocated != next_instruction )
			return false;

		// the TLS index (a module id and an offset) sits at a displacement from the GOT.
		const Address got   = relocated.add( end_frame::tls_got.value< std::int32_t >( code ) );
		const Address entry = got.add( end_frame::tls_index.value< std::int32_t >( code ) );
		if( !module.contains( entry, 2 * sizeof( std::uint32_t ) ) )
			return false;

		m_tls_index_entry = entry.as< void* >( );
		return true;
	}

	// the functions EndFrame makes and waits for its jobs with.
	bool QueuedFrames::read_job_functions( const portal2_modules_t& modules, Address code ) {
		// the ones both builds have.
		std::vector< Address > targets{ m_begin_queue, m_end_queue, m_context_shutdown, m_allocate, m_thread_execute };

		// GCC's EndFrame builds the job in place.
		if( os::linux_build ) {
			m_event_construct      = end_frame::event_construct.called( code ).as< decltype( m_event_construct ) >( );
			m_job_pool             = end_frame::job_pool.called( code ).as< decltype( m_job_pool ) >( );
			m_job_vtable           = end_frame::job_vtable.value< void* >( code );
			m_job_vtable_secondary = end_frame::job_vtable_secondary.value< void* >( code );

			if( !modules.m_tier0.contains( m_event_construct ) )
				return false;

			targets.insert( targets.end( ), { m_job_pool, m_job_vtable, m_job_vtable_secondary } );
		}

		// MSVC's calls helpers for it, and puts markers around a frame's calls.
		else {
			m_job_finished  = end_frame::job_finished.called( code ).as< decltype( m_job_finished ) >( );
			m_job_wait      = end_frame::job_wait.called( code ).as< decltype( m_job_wait ) >( );
			m_end_marker    = end_frame::end_marker.value< void* >( code );
			m_begin_marker  = end_frame::begin_marker.value< void* >( code );
			m_queue_functor = end_frame::queue_functor.called( code ).as< decltype( m_queue_functor ) >( );
			m_job_construct = end_frame::job_construct.called( code ).as< decltype( m_job_construct ) >( );
			m_priority_cvar = end_frame::priority.value( code ).as< sdk::ConVar** >( );
			m_context_init  = end_frame::context_init.called( code ).as< decltype( m_context_init ) >( );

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

	bool QueuedFrames::hook( Address code, const Module& module ) {
		void** const methods     = vmt_of( m_materials );
		const auto   begin_frame = &sdk::CMaterialSystem::BeginFrame;
		void** const end_entry   = find_method( methods, code );
		void** const begin_entry = begin_frame ? find_method( methods, begin_frame.m_address ) : nullptr;

		// without the drain before ForceSingleThreaded a save can leave a frame in the private context, so the ring
		// needs all three.
		if( m_EndFrame.install< &EndFrame >( { end_entry }, module ) &&
		    m_BeginFrame.install< &BeginFrame >( { begin_entry }, module ) &&
		    m_ForceSingleThreaded.install< &ForceSingleThreaded >( &sdk::CMaterialSystem::ForceSingleThreaded ) )
			return true;

		m_BeginFrame.remove( );
		m_EndFrame.remove( );
		return false;
	}

}
