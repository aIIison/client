#pragma once

#include "abi.h"
#include "functor.h"
#include "hook.h"
#include "portal2_context.h"
#include "screen_lines.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	// the world overlay against the scene's depth
	// (docs/re/world_overlay.md). CViewRender::RenderView draws the world and
	// its entities, then calls DrawViewModels, which clears the depth while
	// the player holds something; post-processing and the HUD follow. That
	// call is patched: on the game thread the world drawing projects its
	// shapes there, with this view's own matrix, and a call queued in the
	// material system's order has the render thread draw them against the
	// depth the scene left, before the view model. The UI then shows that
	// drawing when it presents (ScreenLines::show). In split screen the call
	// comes once per player's view, each projected into its own rect.
	// Without the call the overlay is drawn whole over the picture;
	// p2sr_status says why.
	class SceneDepth {
	public:
		// the game thread, inside a 3D view: a frame of the world drawing
		// (ScreenLines::begin) filled for this view, or null for none. area:
		// the view's rect on the screen, from its view setup (one player's
		// part of the screen in split screen).
		using project_fn_t = screen_frame_t* (*)( void* context, const screen_view_t& area );

		// the render thread: frame drawn against the scene's depth; false
		// when it couldn't be, and the UI draws it whole.
		using draw_fn_t = bool ( * )( void* context, const screen_frame_t& frame );

		~SceneDepth( );
		SceneDepth( )                              = default;
		SceneDepth( const SceneDepth& )            = delete;
		SceneDepth& operator=( const SceneDepth& ) = delete;

		// set before install( ), from the UI.
		void set_draw( draw_fn_t draw, void* context ) noexcept {
			m_draw         = draw;
			m_draw_context = context;
		}

		// the call in client's RenderView, on the game thread. false (the
		// overlay is drawn whole) without it, the material system's call
		// queue or a drawer; problem says which.
		bool install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
		              sdk::IMaterialSystem* materials, ScreenLines* lines, project_fn_t project, void* project_context,
		              const char*& problem );
		void remove( );

		bool installed( ) const noexcept {
			return m_call.installed( );
		}

		// the views the patched call saw; the bridge projects at the frame
		// instead while they stop coming (a load, the menu).
		std::uint32_t views( ) const noexcept {
			return m_views.load( std::memory_order_relaxed );
		}

		// frames the render thread drew against the depth, and frames it
		// drew whole (the view didn't cover the screen, the device refused).
		std::uint32_t drawn( ) const noexcept {
			return m_drawn.load( std::memory_order_relaxed );
		}

		std::uint32_t whole( ) const noexcept {
			return m_whole.load( std::memory_order_relaxed );
		}

	private:
		using draw_view_models_fn_t = void( P2SR_THISCALL* )( void* self, const void* view, bool draw );

		// one per frame of ScreenLines, queued again for every view that
		// uses that frame; never deleted.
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

		static void P2SR_THISCALL_HOOK DrawViewModels( void* self P2SR_EDX, const void* view, bool draw );

		// the game thread, in a view: project, then queue the draw.
		void view( const void* setup );

		static SceneDepth* m_instance;

		CallSitePatch                                     m_call;
		draw_view_models_fn_t                             m_original{ };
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
	};

}
