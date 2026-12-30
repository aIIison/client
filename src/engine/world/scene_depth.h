#pragma once

#include "client/view.h"
#include "tier1/functor.h"
#include "screen_lines.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class IMaterialSystem;
	}

	// draws the world overlay against the scene's depth (docs/re/world_overlay.md), at the DrawViewModels call, which
	// clears that depth: the game thread projects the shapes there, a queued call draws them on the render thread, and
	// the UI shows the result (ScreenLines::show). without the patch it is drawn whole, and p2sr_status says why.
	class SceneDepth {
	public:
		// the game thread, inside a 3D view: a frame of the world drawing (ScreenLines::begin) filled for this view, or
		// null for none. area is the view's rect on the screen, from its view setup.
		using project_fn_t = screen_frame_t* (*)( void* context, const screen_view_t& area );

		// the render thread: draws frame against the scene's depth. refused, and the UI draws it whole.
		using draw_fn_t = scene_draw_t ( * )( void* context, const screen_frame_t& frame );

		// what draws where the view ends.
		struct sources_t {
			sdk::IMaterialSystem* m_materials{ };
			ScreenLines*          m_lines{ };
			project_fn_t          m_project{ };
			void*                 m_project_context{ };
		};

		~SceneDepth( );
		SceneDepth( )                              = default;
		SceneDepth( const SceneDepth& )            = delete;
		SceneDepth& operator=( const SceneDepth& ) = delete;

		// set before install( ), from the UI.
		void set_draw( draw_fn_t draw, void* context ) noexcept {
			m_draw         = draw;
			m_draw_context = context;
		}

		// hooks the call in the client's RenderView, on the game thread. false, with problem set, without that call,
		// the material system or a drawer: the overlay is drawn whole then.
		bool install( const sources_t& sources, const char*& problem );
		void remove( );

		bool installed( ) const noexcept {
			return m_DrawViewModels.installed( );
		}

		// the views the patched call saw. while they stop coming (a load, the menu) the bridge projects at the frame
		// instead.
		std::uint32_t views( ) const noexcept {
			return m_views.load( std::memory_order_relaxed );
		}

		// frames the render thread drew against the depth, and frames it left to be drawn whole (the view didn't cover
		// the screen, the device refused).
		std::uint32_t drawn( ) const noexcept {
			return m_drawn.load( std::memory_order_relaxed );
		}

		std::uint32_t whole( ) const noexcept {
			return m_whole.load( std::memory_order_relaxed );
		}

		// how the last frame came out, for the demos: "depth_tested", "full_strength" or, in split screen, "mixed".
		const char* state_word( bool split ) const noexcept;

	private:
		// one per frame of ScreenLines, queued again for every view that uses that frame; never deleted.
		class FrameCall final : public sdk::Functor< FrameCall > {
		public:
			void arm( SceneDepth* owner, screen_frame_t* frame ) noexcept;
			void Run( ) override;

			// the queue is done with it: a frame it never drew goes back.
			void Released( );

		private:
			SceneDepth*                    m_owner{ };
			std::atomic< screen_frame_t* > m_frame{ };
		};

		static void DrawViewModels( sdk::CViewRender* view_render, const sdk::CViewSetup* view, bool draw );

		static inline Hook< void( sdk::CViewRender*, const sdk::CViewSetup* view, bool draw ) > m_DrawViewModels;

		// the game thread, in a view: project, then queue the draw.
		void view( const sdk::CViewSetup* setup );

		static SceneDepth* m_instance;

		sdk::IMaterialSystem*                             m_materials{ };
		ScreenLines*                                      m_lines{ };
		project_fn_t                                      m_project{ };
		void*                                             m_project_context{ };
		draw_fn_t                                         m_draw{ };
		void*                                             m_draw_context{ };
		std::array< FrameCall, ScreenLines::frame_count > m_calls;
		std::atomic_int                                   m_pending{ };  // calls queued and not yet released
		std::atomic< std::uint32_t >                      m_views{ };
		std::atomic< std::uint32_t >                      m_drawn{ };
		std::atomic< std::uint32_t >                      m_whole{ };

		// how each view of the last frame was drawn, by screen_frame_t::m_view.
		std::array< std::atomic< scene_draw_t >, 3 > m_views_drawn{ };
	};

}
