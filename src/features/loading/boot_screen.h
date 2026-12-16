#pragma once

#include "events.h"
#include "ui.h"

#include <cstdint>

// the client's boot screen (#1226): from the first frame the UI can draw
// until the main menu (or the screen or map a restart goes back to) is
// ready, the client's mark and one progress bar, driven by the engine's
// own start-up stages (frontend/startup_stages.h). before the engine runs
// frames it presents itself from those stages on the game's main thread,
// the way the loading screen presents from the engine's progress calls;
// what the engine draws before the UI is up is the client's startup
// picture, the same mark in the same place (docs/re/boot.md). it looks like
// the loading screen and fades into the menu; a load that starts while it
// is up takes over from it. once closed it has no listener and costs
// nothing. everything on the game thread.
namespace p2sr::loading {
	// the bar's percentage for an engine start-up stage, named by the
	// format string it passes to COM_TimestampedLog (docs/re/boot.md). an
	// unlisted stage, or a lower percentage, keeps previous: the bar never
	// runs backwards.
	std::int32_t boot_stage_percent( const char* stage, std::int32_t previous ) noexcept;

	// the bar at the engine's first frame, and once the menu is ready.
	inline constexpr std::int32_t first_frame_percent{ 96 };
	inline constexpr std::int32_t ready_percent{ 100 };

	// frames the menu shows under the boot screen before it fades: its
	// documents and pictures are laid out by then.
	inline constexpr std::uint32_t ready_frames{ 10 };

	// the boot screen closes after this many seconds of frames even if the
	// menu never says it is ready.
	inline constexpr float give_up_seconds{ 20.0f };

	class BootScreen {
	public:
		static constexpr const char* screen_id  = "boot";
		static constexpr const char* model_name = "boot";
		static constexpr const char* document   = "screens/boot/boot.rml";

		struct sources_t {
			Ui*     m_ui;
			Events* m_events;

			// draw and present the UI now, if a frame is due (the render
			// hook's present_ui); called from start-up stages on the main
			// thread. may be null: the screen then shows from the first frame.
			bool ( *m_present )( void* context );

			// the render hook's own presents on or off (set_load_presents);
			// may be null.
			void ( *m_presents )( void* context, bool enabled );

			// whether what the start leads to is on screen: the main menu, or
			// the screen a restart went back to. a map's load takes over
			// instead (hand_over). may be null: ready at the first frame.
			bool ( *m_ready )( void* context );

			// the boot screen closed, with how long it showed. may be null.
			void ( *m_closed )( void* context, std::int64_t shown_us );

			void* m_context;
		};

		BootScreen( ) = default;
		~BootScreen( );
		BootScreen( const BootScreen& )            = delete;
		BootScreen& operator=( const BootScreen& ) = delete;

		// opens the screen at once: the UI shows it at its first frame.
		bool install( const sources_t& sources );
		void remove( );

		// an engine start-up stage on the main thread.
		void stage( const char* stage );

		// a load started while the screen is up: its loading screen covers
		// it from its first frame, so this one goes under it.
		void hand_over( );

		bool showing( ) const noexcept {
			return m_open;
		}

		std::int32_t percent( ) const noexcept {
			return m_progress;
		}

		// main thread stages that presented the screen.
		std::uint32_t presents( ) const noexcept {
			return m_presents;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );

		void set_progress( std::int32_t percent );
		void advance( std::int64_t now_us );
		void close( );

		sources_t     m_sources{ };
		ui_model_t    m_model{ invalid_model };
		bool          m_installed{ };
		bool          m_open{ };
		bool          m_framed{ };  // the engine's first frame ran
		std::uint32_t m_ready_frames{ };
		float         m_frame_seconds{ };
		std::int64_t  m_start_us{ };
		std::int64_t  m_eased_us{ };
		std::uint32_t m_presents{ };

		std::int32_t m_progress{ };  // the stages' percentage
		float        m_bar{ };       // bound: eased towards it
	};
}
