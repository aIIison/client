#pragma once

#include "callback.h"
#include "menus/chamber_backdrop.h"
#include "challenge_mode/cm_model.h"
#include "config.h"
#include "events.h"
#include "game_maps.h"
#include "recorded_partner/recorded_partner.h"
#include "robot.h"
#include "ui.h"
#include "ui_bind.h"
#include "menus/screen_shared.h"
#include "takeover_card.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the Practice screen the main menu opens: every official single player map and coop course map by chapter
// (data/game_maps.h), started in practice mode, in challenge mode or not as its switch says. It remembers the map last
// started, the switch and the start choice. In a session with a recorded partner the pause menu opens it over the map.
// While it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::practice {
	// the longest chapter (single player chapter 8) has 11 maps.
	inline constexpr std::size_t max_rows{ 16 };

	// one map row, as RML binds it.
	struct map_row_t {
		std::int32_t m_index;        // into game_maps( )
		char         m_number[ 4 ];  // "01", its place in the chapter
		char         m_name[ 48 ];
		char         m_file[ 48 ];
	};

	// the chapter's maps in play order; returns the row count.
	std::size_t build_rows( std::size_t chapter, map_row_t* rows, std::size_t capacity ) noexcept;

	// the map's chapter (into cm_chapters) and its index in game_maps( );
	// false for a map that isn't official.
	bool find_map( const char* map, std::size_t& chapter, std::int32_t& index ) noexcept;

	// the run a recorded partner would play on a map, as the card
	// shows it.
	struct partner_run_t {
		robot_t                        m_player;          // You play, as chosen on the card; the partner plays the other
		recorded_partner::demo_state_t m_demo;            // how far its demo got
		std::int32_t                   m_ticks;           // the run's time; no_time while unknown
		char                           m_runners[ 160 ];  // "a & b (WR)"; empty while unknown
	};

	// how the card says a partner's demo is doing.
	const char* demo_text( recorded_partner::demo_state_t state, robot_t partner ) noexcept;

	// what the screen asks of the client.
	struct practice_actions_t {
		// switch to practice mode, then start the official map, in
		// challenge mode when challenge is set.
		bool ( *m_start )( void* context, const char* map, bool challenge );
		void* m_context;

		// the same for a coop map with a recorded partner, always in
		// challenge mode; null, or m_partner_offered false: not offered.
		bool ( *m_start_partner )( void* context, const char* map ){ };
		bool ( *m_partner_offered )( void* context ){ };

		// the partner's run on a map beside a player with run's robot; null
		// shows none. asking may start its demo's download.
		void ( *m_partner_run )( void* context, const char* map, partner_run_t& run ){ };

		// You play, as the client has it: the partner plays the other robot.
		robot_t ( *m_player_robot )( void* context ){ };
		void ( *m_set_player_robot )( void* context, robot_t robot ){ };

		// moves when the partner's run or demo may have changed; null never.
		std::uint32_t ( *m_partner_revision )( void* context ){ };

		// downloads the partner's demo again after a failed download;
		// null: no Retry download.
		void ( *m_retry_partner )( void* context ){ };

		// start the map as m_start does, then open its trigger editor; null: no button.
		bool ( *m_edit_triggers )( void* context, const char* map, bool challenge ){ };

		// a start with a takeover; all null: none is offered.
		takeover_actions_t m_takeover{ };

		// the map the screen opened over is still paused; null: it opens over none.
		bool ( *m_paused )( void* context ){ };
	};

	class PracticeScreen {
	public:
		static constexpr const char* screen_id  = "practice";
		static constexpr const char* model_name = "practice";
		static constexpr const char* document   = "screens/practice/practice.rml";

		// the config setting that remembers the last map started here. it is
		// state, not a choice: the '.' keeps it off the Settings screen.
		static constexpr const char* last_map_setting = "practice.last_map";

		// the Challenge mode switch, kept the same way.
		static constexpr const char* challenge_setting = "practice.challenge_mode";

		// the start choice: with a recorded partner while on.
		static constexpr const char* with_partner_setting = "practice.with_partner";

		struct sources_t {
			Ui*                m_ui;
			Config*            m_config;  // may be null: the last map isn't remembered
			Events*            m_events;  // may be null: it never closes by itself
			practice_actions_t m_actions;
		};

		PracticeScreen( ) = default;
		~PracticeScreen( );
		PracticeScreen( const PracticeScreen& )            = delete;
		PracticeScreen& operator=( const PracticeScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool available( ) const noexcept {
			return m_installed && m_enabled.load( std::memory_order_relaxed );
		}

		// opens at the last map started here, when there is one.
		bool open( );

		// opens at the map, an official one, else as open( ) does: where a
		// session started here comes back to its chamber list.
		bool open_at( const char* map );

		// over the pause menu of a coop map with a recorded partner, at that map and with that partner chosen. what is
		// chosen there counts once a chamber starts, and closing it changes nothing.
		bool open_over_map( const char* map );

		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const run_mode::badge_t& badge );

		// keyboard: the arrows pick the chamber and chapter, C is the Challenge mode switch, Enter starts, Escape goes
		// back. for a recorded partner Tab picks the start, P the robot you play, E its timing, and D downloads a
		// failed demo again. the takeover has its own (TakeoverCard::key).
		void key( std::int32_t key );

		void select_chapter( std::size_t chapter );
		void select_map( std::int32_t index );

		// the selected map the way the card says: with a recorded partner when it is chosen and offered and the
		// Challenge mode switch is on, else alone. a chosen takeover goes on as the level starts; while its run can't
		// be played nothing starts.
		bool start( );

		// the selected map alone, in practice.
		bool start_alone( );

		// the selected coop map with a recorded partner, in challenge
		// mode: the switch goes on with it.
		bool start_partner( );

		// the start choice: with a recorded partner or alone. the
		// partner can't be chosen while its demo is missing or failed or the
		// Challenge mode switch is off; false then.
		bool set_start_partner( bool partner );
		bool start_with_partner( ) const noexcept {
			return m_with_partner != 0;
		}

		// Retry download, after the partner's demo failed.
		void retry_partner( );

		// You play: the player's robot with a recorded partner.
		void set_player_robot( robot_t robot );

		// Partner timing: Exact, or Adaptive, while the
		// partner has the setting.
		void set_partner_exact( bool exact );

		const partner_run_t& partner_run( ) const noexcept {
			return m_partner_run;
		}

		// the Takeover block.
		TakeoverCard& takeover( ) noexcept {
			return m_takeover;
		}

		// the Challenge mode switch: maps start in challenge mode while on.
		// off, coop maps start alone; the start choice comes back with it.
		void set_challenge( bool challenge );
		bool challenge( ) const noexcept {
			return m_challenge;
		}

		// selects an official map and starts it, open or not (the game
		// tests' console commands), with a recorded partner when partner is
		// set; false for any other map.
		bool start_map( const char* map, bool partner = false );

		std::size_t chapter( ) const noexcept {
			return m_chapter;
		}

		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

		const map_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_row_count;
		}

	private:
		void add_settings( Config& config );
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		bool show( const char* map, bool over_map );

		// the card's choices, from the client and back to it.
		void read_choices( );
		void keep_choices( );
		void choices_changed( );

		// builds the rows and the card from the selection, and shows them.
		void build( );
		void build_choices( );
		void build_partner( );
		void publish( );
		void remember_map( );

		// the selected map; null while there is none.
		const cm_map_t* selected_map( ) const noexcept;

		// its row; m_row_count when it isn't in the chapter shown.
		std::size_t selected_row( ) const noexcept;

		// the session of the map it is over goes on, so only the coop courses start there.
		bool starts_here( std::size_t chapter ) const noexcept;

		void toast( const char* text );

		// the document's buttons that need more than a public function.
		void pick_chapter( std::int32_t chapter );
		void pick_start( std::int32_t partner );
		void pick_robot( std::int32_t orange );
		void pick_timing( std::int32_t exact );
		void toggle_challenge( );

		// the card's number fields, by the row's id.
		static constexpr std::int32_t restart_lead_row{ 1 };
		NumberRow&                    number_row( std::int32_t row ) noexcept;
		void                          type_number( std::int32_t row, const char* text );
		void                          press_number( std::int32_t row, control_steps_t steps );
		void                          slide_number( std::int32_t row, float place );

		void edit_triggers( );

		void on_frame( const frame_event_t& event );

		sources_t        m_sources{ };
		ui_model_t       m_model{ invalid_model };
		std::atomic_bool m_enabled{ true };
		bool             m_open{ };
		bool             m_over_map{ };  // bound: it is over the pause menu, not at the main menu
		bool             m_installed{ };

		// what it remembers.
		setting_id_t m_last_map{ invalid_setting };
		setting_id_t m_challenge_setting{ invalid_setting };
		setting_id_t m_with_partner_setting{ invalid_setting };
		setting_id_t m_timing_setting{ invalid_setting };  // the partner's
		bool         m_prefer_partner{ };  // the start choice the player made, kept while the partner can't be chosen

		// bound values: the chapter tabs and the chapter's maps.
		std::array< map_row_t, max_rows >                  m_rows{ };
		std::size_t                                        m_row_count{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };
		std::size_t                                        m_single_player_count{ };
		std::size_t                                        m_coop_count{ };
		std::size_t                                        m_chapter{ };
		std::int32_t                                       m_chapter_value{ };
		std::int32_t                                       m_selected{ -1 };  // into game_maps( )
		char                                               m_subtitle[ 96 ]{ };

		// the selected map's card.
		char            m_name[ 48 ]{ };
		bool            m_challenge{ };  // the Challenge mode switch
		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;  // its picture
		TakeoverCard    m_takeover;

		// how long before the start its restarts put the player.
		NumberRow m_restart_lead;
		bool      m_coop{ };  // the selected map is coop's, whose restarts have no wait to choose

		// its recorded partner.
		std::int32_t  m_partner{ };  // 1: the selected map offers one
		partner_run_t m_partner_run{ };
		std::uint32_t m_partner_revision{ };
		bool          m_player_orange{ };  // You play
		bool          m_partner_timed{ };
		bool          m_partner_known{ };   // the run's runners are known
		std::int32_t  m_partner_state{ };   // m_partner_run.m_demo, bound
		std::int32_t  m_with_partner{ };    // the start choice: 1 with a recorded partner
		bool          m_partner_usable{ };  // its demo isn't missing or failed
		bool          m_timing_offered{ };  // the partner's Partner timing setting is there
		bool          m_partner_exact{ };   // and Exact
		char          m_partner_time[ 16 ]{ };
		char          m_partner_demo[ 64 ]{ };
	};
}
