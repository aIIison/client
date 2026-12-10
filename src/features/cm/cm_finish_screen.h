#pragma once

#include "cm_finish.h"
#include "events.h"
#include "ui.h"

#include <cstdint>

// the run-finished panel (#326): in place of the game's own scoreboard, it
// opens over the chamber with the screen fade once a challenge mode attempt
// is finished, and shows what cm_finish builds. Restart, Next (named for
// the next chamber), Chamber list and Watch demo each have a button and a
// key (R, N, B, W); Esc closes it and leaves the player in the chamber.
// Chamber list goes back to the screen the session started from (#988).
// While it is open the game is paused, as behind the stock scoreboard,
// until an action runs or it closes. Next, Chamber list and Watch demo
// leave the map first and act at the menu. It closes by itself when the
// map ends or loads, or when the pause ends elsewhere. What it does to the
// game goes through finish_actions_t, which the client provides. While it
// is closed no frame reaches it. Everything on the game thread.
namespace p2sr::cm {
	// what the panel does.
	enum class finish_action_t : std::int32_t {
		restart,
		next,
		back,
		watch,
		count
	};

	// the chamber list a session goes back to (#988): the screen its first
	// chamber was started from.
	enum class chamber_list_t : std::uint8_t {
		browser,   // the challenge mode browser
		practice,  // the Practice screen
	};

	// what the panel asks of the client. any may be null; false (or null)
	// shows a notice instead.
	struct finish_actions_t {
		bool ( *m_restart )( void* context );                // a new attempt, like the restart key
		bool ( *m_next )( void* context, const char* map );  // start this chamber from the menu, like the browser's Play
		bool ( *m_leave )( void* context );                  // leave the map; at the menu the panel starts the next chamber or opens the list
		// open the session's chamber list at this chamber (its file; null
		// for a map the browser doesn't list).
		bool ( *m_chamber_list )( void* context, chamber_list_t list, const char* map );
		// play this attempt's demo, with the title the playback controls
		// show; asked at the menu, after the panel left the map (#426).
		bool ( *m_watch )( void* context, const char* title );

		// the game pauses behind the panel the way it does behind the stock
		// scoreboard (#350): m_pause starts that pause as the panel opens
		// (false: it can't, and the game runs on); m_resume ends it before
		// Restart runs and when the panel is closed (Next, Back and Watch
		// demo leave the map, which ends it, unless leaving fails); m_paused says the
		// pause still holds, so one ended elsewhere closes the panel too.
		bool ( *m_pause )( void* context );
		void ( *m_resume )( void* context );
		bool ( *m_paused )( void* context );

		void* m_context;
	};

	class CmFinishScreen {
	public:
		static constexpr const char* screen_id  = "cm_finish";
		static constexpr const char* model_name = "cm_finish";
		static constexpr const char* document   = "screens/cm_finish/cm_finish.rml";

		struct sources_t {
			Ui*              m_ui;
			Events*          m_events;  // may be null: it never closes by itself, and Back doesn't reach the list
			finish_actions_t m_actions;
		};

		CmFinishScreen( ) = default;
		~CmFinishScreen( );
		CmFinishScreen( const CmFinishScreen& )            = delete;
		CmFinishScreen& operator=( const CmFinishScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// shows the panel for this finish; can_watch: this attempt's demo is
		// recorded. false when not installed or the UI can't show it.
		bool open( const finish_view_t& view, bool can_watch );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		// the panel is open and has the game paused behind it: nothing else
		// (the pause menu, the stock in-game menu) opens over it.
		bool holding( ) const noexcept {
			return m_holding;
		}

		// keyboard: R restarts, N the next chamber, B back to the chamber
		// list, W watches the demo, Enter the focused button, the arrows
		// move the focus, Esc closes.
		void key( std::int32_t key );
		void activate( finish_action_t action );

		// board submission's line changed while the panel shows (#937): the
		// answer comes from the network after the panel opened.
		void set_submit( const char* text, bool problem );

		const finish_view_t& view( ) const noexcept {
			return m_view;
		}

		finish_action_t focus( ) const noexcept {
			return static_cast< finish_action_t >( m_focus );
		}

		// the button can act.
		bool can( finish_action_t action ) const noexcept;

		// where Chamber list goes: the screen the session started from, set
		// at each start from a chamber list and kept through Next and
		// Restart (#988).
		void set_chamber_list( chamber_list_t list ) noexcept {
			m_chamber_list = list;
		}

		chamber_list_t chamber_list( ) const noexcept {
			return m_chamber_list;
		}

		// the list to show once the demo Watch demo played has ended, asked
		// once: the session's when this panel played it, else the browser.
		chamber_list_t take_watch_list( ) noexcept {
			const chamber_list_t list = m_watch_list;
			m_watch_list              = chamber_list_t::browser;
			return list;
		}

	private:
		void publish( );
		void notice( const char* text );
		void resume( );
		void set_focus( std::int32_t focus );
		void move_focus( std::int32_t step );
		// what leave( ) does at the menu instead of starting a chamber.
		static constexpr std::int32_t list_after_leave  = -1;
		static constexpr std::int32_t watch_after_leave = -2;

		void leave( std::int32_t next );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_leaving( void* context, const frame_event_t& event );

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_open{ };
		bool       m_installed{ };
		bool       m_holding{ };     // m_pause started the pause, and it isn't over
		bool       m_pause_seen{ };  // m_paused said yes since

		// Next chamber, Back or Watch demo: waiting for the menu, then a
		// frame more so the list opens above it (as boards::DemoWatch does).
		bool           m_leaving{ };
		bool           m_at_menu{ };                       // the last frame was at the menu
		bool           m_left{ };                          // the map was left since
		std::int32_t   m_after_leave{ list_after_leave };  // the chamber to start at the menu, or one of the two above
		chamber_list_t m_chamber_list{ chamber_list_t::browser };
		chamber_list_t m_watch_list{ chamber_list_t::browser };  // after the demo this panel played

		// bound values.
		finish_view_t m_view{ };
		std::int32_t  m_focus{ };
		bool          m_can_next{ };
		bool          m_can_watch{ };
		bool          m_has_eyebrow{ };
		bool          m_has_fix{ };
		bool          m_has_submit{ };
	};
}
