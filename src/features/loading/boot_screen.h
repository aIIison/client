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

		BootScreen( );

		// over the real game's start, while the loading screen's row is on: that is its row too.
		void install( ) override;
		void remove( ) override;

		// it shows from the UI's first frame on. caption: what a restart says above the mark, null for none. false when the
		// UI refuses it.
		bool open( const char* caption );

		// an engine start-up stage on the main thread.
		void stage( const char* stage );

		// a load started while the screen is up: its loading screen covers
		// it from its first frame, so this one goes under it.
		void hand_over( );

		bool showing( ) const noexcept {
			return m_open;
		}

	private:
		// -- the start --

		void follow_start( );
		void show_startup_picture( );
		void start_reached( const char* stage );
		bool menu_ready( ) const;

		// -- the screen --

		void on_frame( const frame_event_t& event );
		void engine_runs( std::int64_t now_us );

		// the bar.
		void set_progress( std::int32_t percent, std::int64_t now_us );
		void reach_progress( std::int64_t now_us );
		void advance( std::int64_t now_us, std::uint32_t presents );

		// a restart's cover window: percent is where its bar is.
		void take_cover( );
		void carry_on_from( float percent );
		void close_cover( );

		void close( );
		void log_boot( ) const;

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

		void install( ) override;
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
		bool add_to_ui( );
		void on_frame( const frame_event_t& event );

		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		float      m_seconds{ };
		float      m_bar{ static_cast< float >( switching_percent ) };
		char       m_caption[ 64 ]{ };
	};
}
