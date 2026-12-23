#include "scene_depth.h"

#include "address.h"
#include "engine_signatures.h"
#include "interfaces/view.h"

#include <chrono>
#include <thread>
#include <vector>

namespace p2sr {

	namespace {
		// the view's rect on the screen, before Render scale shrinks it (docs/re/world_overlay.md).
		screen_view_t view_area( const sdk::CViewSetup* view ) noexcept {
			screen_view_t area{ };
			if( !view )
				return area;

			area.m_x      = static_cast< float >( view->m_nUnscaledX );
			area.m_y      = static_cast< float >( view->m_nUnscaledY );
			area.m_width  = static_cast< float >( view->m_nUnscaledWidth );
			area.m_height = static_cast< float >( view->m_nUnscaledHeight );

			return area;
		}

		// the queued draw runs in the material system's order; the getter of its queue must be one of the two known
		// shapes.
		bool call_queue_known( sdk::IMaterialSystem* materials, const Module& material_system ) {
			const sdk::RenderContextRef context{ materials };
			return context && context->CallQueueKnown( material_system );
		}
	}

	SceneDepth* SceneDepth::m_instance{ };

	SceneDepth::~SceneDepth( ) {
		remove( );
	}

	bool SceneDepth::install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
	                          const sources_t& sources, const char*& problem ) {
		problem = nullptr;

		if( m_instance || m_call.installed( ) )
			return false;

		if( !signatures.view_models_call ) {
			problem = "world overlay: the end of the 3D view isn't known on this OS; what a wall hides is drawn like "
			          "the rest";

			return false;
		}

		const bool can_draw = m_draw && sources.m_lines && sources.m_project;
		if( !can_draw || !sources.m_materials || !modules.m_client ) {
			problem = "world overlay: no UI or material system; what a wall hides is drawn like the rest";
			return false;
		}

		if( !call_queue_known( sources.m_materials, modules.m_material_system ) ) {
			problem = "world overlay: the material system's call queue wasn't recognised; what a wall hides is drawn "
			          "like the rest";

			return false;
		}

		// the call to DrawViewModels in RenderView.
		const Address site = modules.m_client.find( signatures.view_models_call );
		const Address call = site.add( signatures.xref_view_models_call );

		const Address target = call.call_target( );
		if( !site || !modules.m_client.contains( target ) ) {
			problem = "world overlay: the end of the 3D view (DrawViewModels) wasn't found; what a wall hides is drawn "
			          "like the rest";

			return false;
		}

		m_original        = target.as< draw_view_models_fn_t >( );
		m_materials       = sources.m_materials;
		m_lines           = sources.m_lines;
		m_project         = sources.m_project;
		m_project_context = sources.m_project_context;
		m_instance        = this;

		// the patch goes in only over the five bytes just read.
		const std::uint8_t*               bytes = call.as< const std::uint8_t* >( );
		const std::vector< std::uint8_t > expected( bytes, bytes + 5 );

		if( !m_call.install( call.as< void* >( ), expected, reinterpret_cast< void* >( &DrawViewModels ) ) ) {
			problem =
			    "world overlay: the end of the 3D view couldn't be patched; what a wall hides is drawn like the rest";
			remove( );

			return false;
		}

		return true;
	}

	void SceneDepth::remove( ) {
		m_call.remove( );

		// queued calls run on the render thread; let each one finish before its code and the frames go away.
		for( int waited = 0; m_pending.load( std::memory_order_acquire ) > 0 && waited < 1000; ++waited )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );

		m_original        = nullptr;
		m_materials       = nullptr;
		m_project         = nullptr;
		m_project_context = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK SceneDepth::DrawViewModels( void* self P2SR_EDX, const void* view, bool draw ) {
		SceneDepth* instance = m_instance;
		if( !instance || !instance->m_original )
			return;

		// the world and its entities are in the depth; the view model is next.
		instance->view( view );
		instance->m_original( self, view, draw );
	}

	void SceneDepth::view( const void* setup ) {
		m_views.fetch_add( 1, std::memory_order_relaxed );

		screen_frame_t* frame = m_project( m_project_context,
		                                   view_area( static_cast< const sdk::CViewSetup* >( setup ) ) );
		if( !frame )
			return;

		const std::uint32_t         index = m_lines->index_of( frame );
		const sdk::RenderContextRef context{ m_materials };
		if( index >= m_calls.size( ) || !context ) {
			m_lines->release( frame );
			return;
		}

		// the frame's own call goes into the queue. with mat_queue_mode 0 there is no queue and rendering is immediate,
		// so the draw runs here, at the same point.
		FrameCall& call = m_calls[ index ];
		call.arm( this, frame );

		if( sdk::ICallQueue* queue = context->GetCallQueue( ) ) {
			queue->QueueFunctor( &call );
		}
		else {
			call.Run( );
			call.Release( );
		}
	}

	void SceneDepth::FrameCall::arm( SceneDepth* owner, screen_frame_t* frame ) noexcept {
		owner->m_pending.fetch_add( 1, std::memory_order_acq_rel );
		m_owner = owner;
		m_frame.store( frame, std::memory_order_release );
		rearm( );
	}

	void SceneDepth::FrameCall::Run( ) {
		screen_frame_t* frame = m_frame.exchange( nullptr, std::memory_order_acq_rel );
		SceneDepth*     owner = m_owner;
		if( !frame || !owner )
			return;

		const bool drawn = owner->m_draw && owner->m_draw( owner->m_draw_context, *frame );
		( drawn ? owner->m_drawn : owner->m_whole ).fetch_add( 1, std::memory_order_relaxed );
		owner->m_lines->show( frame, drawn );
	}

	void SceneDepth::FrameCall::Released( ) {
		SceneDepth* owner = m_owner;
		if( !owner )
			return;

		// a frame it never drew goes back.
		if( screen_frame_t* frame = m_frame.exchange( nullptr, std::memory_order_acq_rel ) )
			owner->m_lines->release( frame );

		owner->m_pending.fetch_sub( 1, std::memory_order_acq_rel );
	}

}
