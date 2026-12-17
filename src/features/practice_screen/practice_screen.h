#pragma once

#include "chamber_backdrop.h"
#include "cm/cm_model.h"
#include "config.h"
#include "events.h"
#include "game_maps.h"
#include "recorded_partner/recorded_partner.h"
#include "robot.h"
#include "ui.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the Practice screen the main menu opens: every official single player
// map and coop course map by chapter (data/game_maps.h), started in
// practice mode, in challenge mode or not as its switch says (#833). It
// remembers the map last selected, the switch and the start choice. What it does to the
// game goes through practice_actions_t, which the client provides. Built
// when it opens or the chapter changes; while it is closed no frame reaches
// it. Everything on the game thread.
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

	// the run a recorded partner would play on a map (#857), as the card
	// shows it.
	struct partner_run_t {
		robot_t                        m_player;          // You play; the partner plays the other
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
		// the same for a coop map with a recorded partner (#797), always in
		// challenge mode (#833); null, or m_partner_offered false: not offered.
		bool ( *m_start_partner )( void* context, const char* map ){ };
		bool ( *m_partner_offered )( void* context ){ };
		// the partner's run on a map and the player's robot (#857); null
		// shows neither. asking may start its demo's download.
		void ( *m_partner_run )( void* context, const char* map, partner_run_t& run ){ };
		// You play on the card: the partner plays the other robot.
		void ( *m_set_player_robot )( void* context, robot_t robot ){ };
		// moves when the partner's run or demo may have changed; null never.
		std::uint32_t ( *m_partner_revision )( void* context ){ };
		// downloads the partner's demo again after a failed download (#881);
		// null: no Retry download.
		void ( *m_retry_partner )( void* context ){ };
		// start the map as m_start does, then open its trigger editor (#877); null: no button.
		bool ( *m_edit_triggers )( void* context, const char* map, bool challenge ){ };
		// the same, then open the viewsnap route editor; null: no button.
		bool ( *m_edit_viewsnaps )( void* context, const char* map, bool challenge ){ };
	};

	class PracticeScreen {
	public:
		static constexpr const char* screen_id  = "practice";
		static constexpr const char* model_name = "practice";
		static constexpr const char* document   = "screens/practice/practice.rml";

		// the config setting that remembers the last map started here. it is
		// state, not a choice: the '.' keeps it off the Settings screen (#424).
		static constexpr const char* last_map_setting = "practice.last_map";
		// the Challenge mode switch, kept the same way (#833).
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

		// opens at the last map started here, when there is one.
		bool open( );
		// opens at the map, an official one, else as open( ) does: where a
		// session started here comes back to its chamber list (#988).
		bool open_at( const char* map );
		// open_at once the game is at its menu, a frame after the main menu
		// opened there so it sits above it (#277), for a client that is
		// leaving the map; a map starting first drops it. false without events.
		bool open_after_leaving( const char* map );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const run_mode::badge_t& badge );

		// keyboard: Up/Down the chamber, Left/Right the chapter, Tab the
		// start (alone or with a recorded partner) while both are offered,
		// Enter starts it, Escape goes back to the menu.
		void key( std::int32_t key );

		void select_chapter( std::size_t chapter );
		void select_map( std::int32_t index );
		// the selected map the way the start choice says: with a recorded
		// partner when it is chosen and offered, else alone.
		bool start( );
		// the selected map alone, in practice.
		bool start_alone( );
		// the selected coop map with a recorded partner (#797).
		bool start_partner( );

		// the start choice (#881): with a recorded partner or alone. the
		// partner can't be chosen while its demo is missing or failed;
		// false then.
		bool set_start_partner( bool partner );
		bool start_with_partner( ) const noexcept {
			return m_with_partner != 0;
		}
		// Retry download, after the partner's demo failed.
		void retry_partner( );

		// You play: the player's robot with a recorded partner.
		void set_player_robot( robot_t robot );
		// Wait for me (#966) and Skip ahead to me (#967): the partner's
		// toggle setting of that name, while the partner has it.
		void set_partner_toggle( const char* setting, bool on );

		const partner_run_t& partner_run( ) const noexcept {
			return m_partner_run;
		}

		// the Challenge mode switch: maps start in challenge mode while on.
		void set_challenge( bool challenge );
		bool challenge( ) const noexcept {
			return m_challenge;
		}

		// selects an official map and starts it, open or not (the game
		// tests' console commands), with a recorded partner when partner is
		// set (#797); false for any other map.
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
		void build( );
		void build_partner( );
		void publish( );
		void remember_map( );

		static void on_frame( void* context, const frame_event_t& event );
		static void on_returning( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t    m_sources{ };
		ui_model_t   m_model{ invalid_model };
		setting_id_t m_last_map{ invalid_setting };
		setting_id_t m_challenge_setting{ invalid_setting };
		setting_id_t m_with_partner_setting{ invalid_setting };
		bool         m_prefer_partner{ };  // the start choice the player made, kept while the partner can't be chosen
		bool         m_open{ };
		bool         m_installed{ };

		// open_after_leaving: waiting for the menu, then a frame more.
		bool m_returning{ };
		bool m_return_at_menu{ };  // the last frame was at the menu
		bool m_return_left{ };     // the map was left since
		char m_return_map[ 48 ]{ };

		// bound values.
		std::array< map_row_t, max_rows >                  m_rows{ };
		std::size_t                                        m_row_count{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };
		std::size_t                                        m_single_player_count{ };
		std::size_t                                        m_coop_count{ };
		std::size_t                                        m_chapter{ };
		std::int32_t                                       m_chapter_value{ };
		std::int32_t                                       m_selected{ -1 };  // into game_maps( )
		std::int32_t                                       m_partner{ };      // 1: the selected map offers a recorded partner
		partner_run_t                                      m_partner_run{ };
		std::uint32_t                                      m_partner_revision{ };
		bool                                               m_player_orange{ };  // You play
		bool                                               m_partner_timed{ };
		bool                                               m_partner_known{ };   // the run's runners are known
		std::int32_t                                       m_partner_state{ };   // m_partner_run.m_demo, bound
		std::int32_t                                       m_with_partner{ };    // the start choice: 1 with a recorded partner
		bool                                               m_partner_usable{ };  // its demo isn't missing or failed
		bool                                               m_wait_offered{ };    // the partner's Wait for me setting is there
		bool                                               m_partner_wait{ };    // and on
		bool                                               m_skip_offered{ };    // its Skip ahead to me setting is there
		bool                                               m_partner_skip{ };    // and on
		char                                               m_partner_time[ 16 ]{ };
		char                                               m_partner_demo[ 64 ]{ };
		bool                                               m_challenge{ };  // the Challenge mode switch
		char                                               m_subtitle[ 96 ]{ };
		char                                               m_name[ 48 ]{ };
		char                                               m_file[ 48 ]{ };
		char                                               m_where[ 64 ]{ };  // "Chamber 03 · Chapter 1"
		screen_badge_t                                     m_badge;
		ChamberBackdrop                                    m_backdrop;  // the selected map's picture
	};
}
