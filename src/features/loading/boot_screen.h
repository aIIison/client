#pragma once

#include "component.h"
#include "events.h"
#include "progress_bar.h"
#include "startup_picture.h"
#include "startup_stages.h"
#include "ui.h"

#include <cstdint>

// the client's boot screen: its mark and one progress bar, from the first frame the UI can draw until the main menu (or
// what a restart goes back to) is ready. a restart's old game ends on the same picture (SwitchingScreen), so a restart
// reads as one screen. the engine's start-up: docs/re/boot.md.
namespace p2sr::loading {
	// the bar's percentage for an engine start-up stage, named by the format string it passes to COM_TimestampedLog
	// (docs/re/boot.md). an unlisted stage, or a lower percentage, keeps previous: the bar never runs backwards.
	std::int32_t boot_stage_percent( const char* stage, std::int32_t previous ) noexcept;

	// the percentage after percent: the next listed stage's, then
	// first_frame_percent, then ready_percent. where the bar heads.
	std::int32_t next_boot_percent( std::int32_t percent ) noexcept;

	// the bar at the engine's first frame, and once the menu is ready.
	inline constexpr std::int32_t first_frame_percent{ 96 };
	inline constexpr std::int32_t ready_percent{ 100 };

	// the switching screen's bar once it is in: the share of a restart that
	// the old game's part is. the cover eases on from there.
	inline constexpr std::int32_t switching_percent{ 8 };

	// frames the menu shows under the boot screen before it fades: its
	// documents and pictures are laid out by then, and the bar is full.
	inline constexpr std::uint32_t ready_frames{ 10 };

	// the boot screen closes after this many seconds of frames even if the
	// menu never says it is ready.
	inline constexpr float give_up_seconds{ 20.0f };

	class BootScreen : public SelfAdding< BootScreen, Component > {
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

			// a restart's cover window: its bar in percent, which stops moving from then on, or negative when there is
			// none; and closing it, once this screen's first frame is surely on screen (its second present). may be
			// null: never a cover.
			float ( *m_cover_percent )( void* context );
			void ( *m_close_cover )( void* context );

			// how many presents the screen has had: the bar steps again
			// only once its last step was presented (progress_bar.h). may
			// be null: it steps without waiting.
			std::uint32_t ( *m_presents_seen )( void* context );

			void* m_context;
		};

		BootScreen( );
		~BootScreen( ) override;

		// over the real game's start, while the loading screen's row is on: that is its row too.
		void install( ) override;

		// opens the screen at once: the UI shows it at its first frame. a
		// caption (a restart's) shows above the mark; null for none.
		bool install( const sources_t& sources, const char* caption = nullptr );
		void remove( ) override;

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

		// the bar as shown: a restart's cover's and on from there.
		float bar( ) const noexcept {
			return m_bar;
		}

		// the bar and its steps, for the log.
		const ProgressBar& progress_bar( ) const noexcept {
			return m_motion;
		}

		// main thread stages that presented the screen.
		std::uint32_t presents( ) const noexcept {
			return m_presents;
		}

	private:
		// -- in the client (boot_screen_client.cpp) --

		void follow_start( );
		void show_startup_picture( );
		void start_reached( const char* stage );

		// the sources' calls.
		float cover_bar( ) const;
		bool  menu_ready( ) const;
		void  boot_closed( std::int64_t shown_us );

		// -- the screen --

		void on_frame( const frame_event_t& event );
		void engine_runs( std::int64_t now_us );

		// the bar.
		void set_progress( std::int32_t percent, std::int64_t now_us );
		void reach_progress( std::int64_t now_us );
		void advance( std::int64_t now_us, std::uint32_t presents );

		// a restart's cover window.
		void take_cover( );
		void close_cover( );

		void close( );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };

		// how far the start is.
		bool          m_open{ };
		bool          m_framed{ };  // the engine's first frame ran
		std::uint32_t m_ready_frames{ };
		float         m_frame_seconds{ };
		std::int64_t  m_start_us{ };
		std::uint32_t m_presents{ };

		// the bar. m_bar is what the document shows.
		std::int32_t m_progress{ };  // the stages' percentage
		float        m_base{ };      // where the bar started: a restart's cover's
		float        m_bar{ };
		ProgressBar  m_motion;

		// a restart's caption and cover window.
		char m_caption[ 64 ]{ };
		bool m_cover_checked{ };
		bool m_cover_open{ };

		// what the engine does before its first frame, and its own picture meanwhile.
		StartupStages  m_stages;
		StartupPicture m_picture;
	};

	// a restart's last frames in the game it replaces: the boot screen's look with the caption and the bar at
	// switching_percent, faded in over a still of the game. once that is all on screen, ready says so and the client
	// takes the picture the cover window shows and starts the next game. no listener while closed.
	class SwitchingScreen : public SelfAdding< SwitchingScreen, Component > {
	public:
		static constexpr const char* screen_id  = "switching";
		static constexpr const char* model_name = "switching";
		static constexpr const char* document   = "screens/boot/switching.rml";

		// the fade (screen_fade_seconds) and a frame to spare.
		static constexpr float settle_seconds{ 0.15f };

		SwitchingScreen( );
		~SwitchingScreen( ) override;

		void install( ) override;
		bool install( Ui& ui, Events& events );
		void remove( ) override;

		bool open( const char* caption );
		void close( );

		// the screen and its bar are all in: its frame is the restart's picture.
		bool ready( ) const noexcept {
			return m_open && m_seconds >= settle_seconds;
		}

		bool showing( ) const noexcept {
			return m_open;
		}

	private:
		void on_frame( const frame_event_t& event );

		Ui*        m_ui{ };
		Events*    m_events{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		float      m_seconds{ };
		float      m_bar{ static_cast< float >( switching_percent ) };
		char       m_caption[ 64 ]{ };
	};
}
