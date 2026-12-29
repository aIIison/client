#include "queued_frames.h"

#include "address.h"
#include "console_commands.h"
#include "fixes.h"
#include "fps/material_cache_flush.h"
#include "linux_build.h"
#include "vmt.h"

#include <cstdint>

// finds the engine's side of the frame-queue ring and hooks it (docs/re/fixes.md, "What EndFrame uses").
namespace p2sr {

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

		// everything the ring calls. each system has some of it inside other functions.
		bool functions_found( ) {
			using context_t = sdk::CMatQueuedRenderContext;

			if( !&sdk::ThreadInMainThread || !&sdk::CMemoryStack::Init || !&sdk::CMemoryStack::Term )
				return false;

			if( !&context_t::BeginQueue || !&context_t::EndQueue || !&context_t::Shutdown ||
			    !&sdk::CMaterialSystem::ThreadExecute )
				return false;

			if( os::linux_build )
				return &sdk::tls_get_addr && &sdk::CThreadSyncObject::Wait && &sdk::CThreadEvent::construct &&
				       &sdk::CMaterialSystem::job_pool;

			return &sdk::TlsGetValue && &sdk::TlsSetValue && &sdk::WaitForSingleObject && &context_t::construct &&
			       &context_t::Init && &sdk::CFunctorJob::construct && &sdk::CMatCallQueue::QueueCall;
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
		if( !materials || !functions_found( ) )
			return false;

		if( !find_variables( modules.m_material_system ) || !find_render_data( modules.m_material_system ) )
			return false;

		m_materials = materials;
		m_contexts  = { materials->queued_context( 0 ), materials->queued_context( 1 ), nullptr };

		// this thread's slot must hold a render context, or nothing.
		const void* current = thread_context( );
		if( current && current != materials->hardware_context( ) && !recording_context( ) )
			return false;

		m_jobs     = { };
		m_active   = false;
		m_instance = this;

		if( hook( modules.m_material_system ) )
			return true;

		m_instance  = nullptr;
		m_materials = nullptr;
		return false;
	}

	// the engine's variables that EndFrame reads.
	bool QueuedFrames::find_variables( const Module& module ) {
		const ConsoleCommandRegistry& commands = get< Fixes >( ).commands( );

		m_profiler       = &sdk::g_VProfCurrentProfile;
		m_queue_mode     = commands.find_variable( "mat_queue_mode" );
		m_queue_priority = commands.find_variable( "mat_queue_priority" );
		m_shader_api     = &sdk::g_pShaderAPI;
		m_thread_pool    = &sdk::g_pThreadPool;
		m_allocator      = &sdk::g_pMemAlloc;
		m_context_index  = sdk::CMaterialSystem::thread_context_index( );

		if( !m_profiler || !m_queue_mode || !m_shader_api || !m_thread_pool || !m_allocator )
			return false;

		// only Linux builds its jobs field by field.
		if( os::linux_build ) {
			m_job_vmt = vmt_of( sdk::CFunctorJob::vmt.find( ) );

			if( !m_job_vmt )
				return false;
		}

		// an index entry is a module's number and an offset.
		return module.contains( m_context_index, 2 * sizeof( std::uint32_t ) );
	}

	// where the engine's two stacks of render data are, and which one is in use.
	bool QueuedFrames::find_render_data( const Module& module ) {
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

	bool QueuedFrames::hook( const Module& module ) {
		const auto   begin_frame = &sdk::CMaterialSystem::BeginFrame;
		const auto   end_frame   = &sdk::CMaterialSystem::EndFrame;
		void** const methods     = vmt_of( m_materials );
		void** const begin_entry = begin_frame ? find_method( methods, begin_frame.m_address ) : nullptr;
		void** const end_entry   = end_frame ? find_method( methods, end_frame.m_address ) : nullptr;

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
