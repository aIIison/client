#pragma once

#include "component.h"
#include "display_adjustments.h"
#include "events.h"
#include "latency/display_handover.h"
#include "render_hook.h"
#include "screen_lines.h"

#include <memory>
#include <string>

// the game's picture and window. it goes in first and out last: every screen and every shape in the world is drawn
// through it.
namespace p2sr {
	class GameDisplay : public SelfAdding< GameDisplay, Component > {
	public:
		GameDisplay( );

		void        install( ) override;
		void        remove( ) override;
		void        first_frame( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// the hook on each picture shown, which draws the UI over it.
		RenderHook& render( ) noexcept {
			return m_render;
		}

		// mat_monitorgamma, mat_viewportscale and p2sr_intensity under Vulkan.
		const DisplayAdjustments& adjustments( ) const noexcept {
			return m_adjustments;
		}

		// the same, for the fixes that work with them; null when they never attached.
		DisplayHooks* handed_over( ) const noexcept {
			return m_handover.display( );
		}

		// whether what a feature puts into the world is drawn.
		bool draws_world( ) const noexcept {
			return m_lines != nullptr;
		}

		// why a screen with this document can't show; "" when it can.
		std::string ui_problem( const char* document ) const;

		// the fixes are in: those that work with the display adjustments follow once these are on the device.
		void fixes_are_in( );

		// the game quits: nothing of the client's stays on the graphics device.
		void leave_device( );

	private:
		void on_frame( const frame_event_t& event );
		void follow_window( );

		// the display adjustments: their console part on the first frame, their device hooks once the render hook draws.
		void attach_adjustments( );
		void adjustments_failed( const char* why );
		void adjustments_known( DisplayHooks* display );

		std::string adjustments_status( ) const;
		std::string present_status( ) const;

		RenderHook         m_render;
		DisplayAdjustments m_adjustments;
		bool               m_adjustments_tried{ };

		// says when the components of stage_t::display go in, and hands the adjustments over to them.
		DisplayHandover m_handover;

		std::unique_ptr< ScreenLines > m_lines;         // world drawing's lines, engine to UI
		const sdk::ConVar*             m_mat_vsync{ };  // once the engine has it

		// follow_window looks at the display's refresh rate this often.
		static constexpr std::uint32_t frames_per_look{ 64 };
		std::uint32_t                  m_frames{ };
	};
}
