#include "scene_depth.h"

#include "materialsystem/material_system.h"

#include <chrono>
#include <thread>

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
	}

	SceneDepth* SceneDepth::m_instance{ };

	SceneDepth::~SceneDepth( ) {
		remove( );
	}

	bool SceneDepth::install( const sources_t& sources, const char*& problem ) {
		problem = nullptr;

		if( m_instance || installed( ) )
			return false;

		const bool can_draw = m_draw && sources.m_lines && sources.m_project;
		if( !can_draw || !sources.m_materials ) {
			problem = "world overlay: no UI or material system; what a wall hides is drawn like the rest";
			return false;
		}

		const marked_code_t call = sdk::CViewRender::draw_view_models_call.find( ).mark( 1 );
		if( !sdk::client( ).contains( call.lead( ) ) ) {
			problem = "world overlay: the end of the 3D view (DrawViewModels) wasn't found; what a wall hides is drawn "
			          "like the rest";

			return false;
		}

		m_materials       = sources.m_materials;
		m_lines           = sources.m_lines;
		m_project         = sources.m_project;
		m_project_context = sources.m_project_context;
		m_instance        = this;

		if( !m_DrawViewModels.install_at_call< &DrawViewModels >( call ) ) {
			problem =
			    "world overlay: the end of the 3D view couldn't be hooked; what a wall hides is drawn like the rest";
			remove( );

			return false;
		}

		return true;
	}

	void SceneDepth::remove( ) {
		m_DrawViewModels.remove( );

		// queued calls run on the render thread; let each one finish before its code and the frames go away.
		for( int waited = 0; m_pending.load( std::memory_order_acquire ) > 0 && waited < 1000; ++waited )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );

		m_materials       = nullptr;
		m_project         = nullptr;
		m_project_context = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void SceneDepth::DrawViewModels( sdk::CViewRender* view_render, const sdk::CViewSetup* view, bool draw ) {
		// the world and its entities are in the depth; the view model is next.
		if( m_instance )
			m_instance->view( view );

		m_DrawViewModels.original( view_render, view, draw );
	}

	void SceneDepth::view( const sdk::CViewSetup* setup ) {
		m_views.fetch_add( 1, std::memory_order_relaxed );

		screen_frame_t* frame = m_project( m_project_context, view_area( setup ) );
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

		if( sdk::ICallQueue* queue = context->GetCallQueue( ) )
			queue->QueueFunctor( &call );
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

	namespace {
		// a view with nothing in it says nothing.
		bool over_everything( scene_draw_t how ) noexcept {
			return how != scene_draw_t::tested && how != scene_draw_t::empty;
		}
	}

	const char* SceneDepth::state_word( bool split ) const noexcept {
		const std::size_t  first_view  = split ? 1 : 0;
		const std::size_t  second_view = split ? 2 : 0;
		const scene_draw_t first       = m_views_drawn[ first_view ].load( std::memory_order_relaxed );
		const scene_draw_t second      = m_views_drawn[ second_view ].load( std::memory_order_relaxed );

		const bool whole  = over_everything( first ) || over_everything( second );
		const bool tested = first == scene_draw_t::tested || second == scene_draw_t::tested;

		if( whole && tested )
			return "mixed";

		return whole ? "full_strength" : "depth_tested";
	}

	void SceneDepth::FrameCall::Run( ) {
		screen_frame_t* frame = m_frame.exchange( nullptr, std::memory_order_acq_rel );
		SceneDepth*     owner = m_owner;
		if( !frame || !owner )
			return;

		const scene_draw_t how   = owner->m_draw ? owner->m_draw( owner->m_draw_context, *frame ) : scene_draw_t::refused;
		const bool         drawn = how != scene_draw_t::refused;

		if( frame->m_view < owner->m_views_drawn.size( ) )
			owner->m_views_drawn[ frame->m_view ].store( how, std::memory_order_relaxed );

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
