#pragma once

#include "menus/chamber_backdrop.h"
#include "challenge_mode/cm_model.h"
#include "config.h"
#include "events.h"
#include "game_maps.h"
#include "recorded_partner/recorded_partner.h"
#include "robot.h"
#include "menus/screen.h"
#include "takeover_card.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the Practice screen the main menu opens, and the pause menu of a session in practice: every official map
// by chapter (data/game_maps.h) or by a search, started in practice mode, in challenge mode or not as its switch says.
// It remembers what was last started. While it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::practice {
	// a search can match every map.
	inline constexpr std::size_t max_rows{ game_map_count };

	// one map row, as RML binds it.
	struct map_row_t {
		std::int32_t m_index;        // into game_maps( )
		char         m_number[ 4 ];  // "01", its place in the chapter
		char         m_name[ 48 ];
		char         m_file[ 48 ];
	};

	// the maps of the chapters from first up to end whose name holds the search ("" for all), in play order; returns the
	// row count.
	std::size_t build_rows( std::size_t first, std::size_t end, const char* search, map_row_t* rows,
	                        std::size_t capacity ) noexcept;

	// the map's chapter (into cm_chapters) and its index in game_maps( );
	// false for a map the screen doesn't list.
	bool find_map( const char* map, std::size_t& chapter, std::int32_t& index ) noexcept;

	// the run a recorded partner would play on a map, as the card
	// shows it: the WR in challenge mode, else the level of the full run (partner_session/).
	struct partner_run_t {
		robot_t                        m_player;          // You play, as chosen on the card; the partner plays the other
		recorded_partner::demo_state_t m_demo;            // how far its demo got; no_demo where the full run can't start
		std::int32_t                   m_ticks;           // the run's time; no_time while unknown
		char                           m_runners[ 160 ];  // "a & b (WR)"; empty while unknown

		// the full run's alone. its demos come all at once, and only when the player asks.
		char        m_demos[ 96 ];    // how they are doing; empty: as m_demo says
		char        m_goes_on[ 96 ];  // where the partner's run ends
		const char* m_problem;        // why it can't start now; null: nothing is in the way
		bool        m_to_download;    // some are still to be asked for
	};

	// how the card says a partner's demo is doing.
	const char* demo_text( recorded_partner::demo_state_t state, robot_t partner ) noexcept;

	class PracticeScreen : public Screen< PracticeScreen > {
	public:
		static constexpr const char* screen_id = "practice";

		// the config setting that remembers the last map started here. it is
		// state, not a choice: the '.' keeps it off the Settings screen.
		static constexpr const char* last_map_setting = "practice.last_map";

		// the Challenge mode switch, kept the same way.
		static constexpr const char* challenge_setting = "practice.challenge_mode";

		// the start choice: with a recorded partner while on.
		static constexpr const char* with_partner_setting = "practice.with_partner";

		PracticeScreen( );

		void install( ) override;
		void first_frame( ) override;

		// opens at the last map started here, when there is one.
		bool open( );

		// opens at the map, an official one, else as open( ) does: where a
		// session started here comes back to its chamber list.
		bool open_at( const char* map );

		// over the pause menu, at the map that is played: in challenge mode or not, and with its recorded partner when it
		// has one. what is chosen there counts once a chamber starts, and closing it changes nothing.
		bool open_over_map( const char* map, bool challenge, bool partner );

		void set_badge( const run_mode::badge_t& badge ) override;

		// keyboard: the arrows pick the chamber and chapter, C is the Challenge mode switch, Enter starts, Escape goes
		// back. for a recorded partner Tab picks the start, P the robot you play, E its timing, and D downloads its
		// demos. the takeover has its own (TakeoverCard::key). in the search only Up, Down, Enter and Escape act.
		void key( std::int32_t key );

		// lists the offered chapters' maps with the text in their name; "" lists the chapter again.
		void search( const char* text );

		// a chapter shows its own maps, so a search ends.
		void select_chapter( std::size_t chapter );
		void select_map( std::int32_t index );

		// the selected map the way the card says: with a recorded partner when it is chosen and offered, else alone. a
		// chosen takeover goes on as the level starts; while its run can't be played nothing starts.
		bool start( );

		// the selected map alone, in practice.
		bool start_alone( );

		// the selected coop map with a recorded partner.
		bool start_partner( );

		// the start choice: with a recorded partner or alone. the
		// partner can't be chosen while its demo is missing or failed, or while the
		// full run can't start there; false then.
		bool set_start_partner( bool partner );

		// Download, or Retry download after the partner's demo failed.
		void download_partner( );

		// You play: the player's robot with a recorded partner.
		void set_player_robot( robot_t robot );

		// Partner timing: Exact, or Adaptive, while the
		// partner has the setting. a full run's is always adaptive.
		void set_partner_exact( bool exact );

		// the Challenge mode switch: maps start in challenge mode while on.
		// off, a coop map's recorded partner is the full run's.
		void set_challenge( bool challenge );

		// selects an official map and starts it, open or not (the game
		// tests' console commands), with a recorded partner when partner is
		// set; false for any other map.
		bool start_map( const char* map, bool partner = false );

		// the selected map, into game_maps( ); -1 for none.
		std::int32_t selected( ) const noexcept {
			return m_selected;
		}

	private:
		void add_settings( );
		void bind_values( model_binder_t& bind ) override;
		void bind_events( model_binder_t& bind );

		// opens at the map, else at the last one started here.
		bool show( const char* map );

		// the card's choices, from the client and back to it.
		void read_choices( );
		void keep_choices( );
		void choices_changed( );

		// builds the rows and the card from the selection, and shows them.
		void build( );
		void build_list( );
		void build_choices( );
		void build_partner( );
		void remember_map( );

		// the selected map; null while there is none.
		const cm_map_t* selected_map( ) const noexcept;

		// its row; m_row_count when it isn't in the chapter shown.
		std::size_t selected_row( ) const noexcept;

		void toast( const char* text );

		void move_selection( std::int32_t step );
		void search_key( std::int32_t key );

		// the document's buttons that need more than a public function.
		void focus_search( bool focused );  // while it has the focus, letters are its own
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

		void frame( const frame_event_t& event ) override;
		void closing( ) override;

		// practice mode, then the map.
		bool start_practice( const char* map );

		// -- the recorded partner (practice_screen_partner.cpp) --

		// why one can't start on the map; null once the map is on its way.
		const char* practise_with_partner( const char* map );

		bool          partner_offered( ) const;
		std::uint32_t partner_revision( ) const;

		// its run on the selected map: the WR, whose download asking may start, or the full run's level.
		void read_record_run( partner_run_t& run );
		void read_full_run( partner_run_t& run );

		// the chapters of one kind, or of both.
		void offer_chapters( bool single_player, bool coop );

		bool m_over_map{ };   // it is over the pause menu, not at the main menu
		bool m_searching{ };  // the search field has the focus

		// what it remembers.
		setting_id_t m_last_map{ invalid_setting };
		setting_id_t m_challenge_setting{ invalid_setting };
		setting_id_t m_with_partner_setting{ invalid_setting };
		setting_id_t m_timing_setting{ invalid_setting };  // the partner's

		// the start choice the player made, kept while the partner can't be chosen.
		bool m_prefer_partner{ };

		// bound values: the chapter tabs, and the maps of the chapter or the search.
		std::array< map_row_t, max_rows >                  m_rows{ };
		std::size_t                                        m_row_count{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };
		std::size_t                                        m_single_player_count{ };
		std::size_t                                        m_coop_count{ };
		std::size_t                                        m_first_chapter{ };  // of those offered
		std::size_t                                        m_end_chapter{ };    // one past the last
		std::size_t                                        m_chapter{ };
		std::int32_t                                       m_chapter_value{ };
		std::int32_t                                       m_selected{ -1 };  // into game_maps( )
		char                                               m_search[ 48 ]{ };
		char                                               m_subtitle[ 96 ]{ };

		// the selected map's card.
		char            m_name[ 48 ]{ };
		bool            m_challenge{ };  // the Challenge mode switch
		ChamberBackdrop m_backdrop;      // its picture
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
		bool          m_partner_known{ };    // the run's runners are known
		std::int32_t  m_partner_state{ };    // m_partner_run.m_demo, bound
		std::int32_t  m_with_partner{ };     // the start choice: 1 with a recorded partner
		const char*   m_partner_problem{ };  // why it can't be chosen; null when it can
		bool          m_partner_usable{ };   // bound: there is none
		bool          m_partner_shown{ };    // out of challenge mode: the full run can start here
		bool          m_timing_offered{ };   // the partner's Partner timing setting is there
		bool          m_partner_exact{ };    // and Exact
		bool          m_download_offered{ };
		char          m_download_label[ 24 ]{ };
		char          m_partner_time[ 16 ]{ };
		char          m_partner_demo[ 96 ]{ };
		char          m_partner_goes_on[ 96 ]{ };
	};
}
