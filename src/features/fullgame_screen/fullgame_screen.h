#pragma once

#include "chamber_backdrop.h"
#include "cm/cm_model.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "run_saves.h"
#include "store.h"
#include "ui.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>

// the Fullgame screen the main menu opens: speedrun.com's categories in
// three groups (Full game, Chapters, Courses), the selected one's PB, sum
// of best and attempts, single player's start choice (a new game or one of
// the client's run saves) with what sets those saves up (the player's own
// copied in, or one made in a new game), Play, Practice and Continue (the
// game's newest save). Play starts a timed run of the category in the
// current mode; Practice switches to practice mode first. A coop category needs a
// partner, so it goes to the coop lobby for a campaign run instead of
// starting the map. What it does to the game goes through
// fullgame_actions_t, which the client provides. Built when it opens; while
// it is closed no frame reaches it. Everything on the game thread.
namespace p2sr::fullgame {
	// the game's newest save.
	struct save_t {
		bool         m_found;
		char         m_name[ 64 ];   // the file's name without .sav, what `load` takes
		std::int64_t m_age_seconds;  // since it was written
	};

	// the newest .sav in folder or one folder below it (the game keeps one
	// per account); m_found is false without one. It reads the folder, so
	// it runs when the screen opens, never per frame.
	save_t newest_save( const char* folder );

	// speedrun.com's groups of the categories.
	enum class group_t : std::int32_t {
		full_game,  // a run from a campaign's start to its end
		chapters,   // single player chapters
		courses,    // coop courses, online and Solo Co-op
	};

	inline constexpr std::size_t group_count{ 3 };

	// the group a category belongs to: a full game run starts where its
	// campaign starts (single player's start choice, coop's calibration
	// course) and ends where the campaign ends (single player's moon shot);
	// the rest are single player chapters or coop courses.
	group_t category_group( const category_t& category ) noexcept;

	// what Play and Practice say on a Solo Co-op category until splitscreen
	// runs can start (#401).
	inline constexpr const char* solo_unavailable_text{ "Solo Co-op runs can't start from the client yet." };

	// one category as the list shows it.
	struct category_row_t {
		std::int32_t m_index;  // into categories
		char         m_name[ 64 ];
		char         m_pb[ 24 ];  // "PB 1:23:45.67", "No PB yet"
	};

	// one of single player's start choices as the screen shows it.
	struct start_row_t {
		std::int32_t m_index;  // into start_choices
		char         m_name[ 32 ];
		bool         m_available;  // a new game always; a save once the client has it
	};

	// one run save as the start card's save list shows it.
	struct save_row_t {
		std::int32_t m_index;  // into start_choices
		char         m_name[ 32 ];
		bool         m_ready;         // the client has it: the start choice can be picked
		char         m_status[ 96 ];  // "Made 3 days ago", "Not set up yet", ...
		bool         m_own;           // the game's save folder has one: Use your save copies it
		bool         m_busy;          // a copy or a make is under way: both buttons wait
	};

	// what the screen is doing to the run saves, for their rows.
	struct save_work_t {
		std::int32_t m_copying;  // the start choice being copied in, or -1
		std::int32_t m_making;   // the start choice being made in a new game, or -1
	};

	// what the start choice says when a save it needs isn't set up.
	inline constexpr const char* save_missing_text{ "Set up that save first: use your own or make one." };

	struct menu_view_t {
		std::int32_t                                  m_group;       // the selected category's group_t
		std::array< category_row_t, category_count >  m_categories;  // the group's
		std::size_t                                   m_category_count;
		std::int32_t                                  m_category;  // into categories
		char                                          m_name[ 64 ];
		bool                                          m_has_pb;
		char                                          m_pb[ 16 ];  // "—" without one
		bool                                          m_has_sum_of_best;
		char                                          m_sum_of_best[ 16 ];  // "—" without a gold for every split
		std::int32_t                                  m_attempts;
		bool                                          m_start_choice;  // the category starts as the start choice says, which then shows
		std::array< start_row_t, start_choice_count > m_starts;
		std::size_t                                   m_start_count;
		std::int32_t                                  m_start;  // the chosen start, into start_choices
		std::array< save_row_t, start_choice_count >  m_saves;  // the starts that load a save
		std::size_t                                   m_save_count;
		bool                                          m_playable;           // Play and Practice can start it
		char                                          m_unavailable[ 96 ];  // why not, when not
		bool                                          m_has_continue;
		char                                          m_continue[ 96 ];  // "autosave · 5 min ago", or why it's off
	};

	// the view from the store: the current category's group and that
	// group's categories (experimental ones only with experimental), the
	// current one's PB, sum of best and attempts, the start choice with the
	// saves the client has (found) and the player's own in the game's save
	// folder (own), what is being done to them (work), and the save
	// Continue loads.
	void build_menu_view( const Store& store, const category_t& current, bool experimental, const start_choice_t& start, const run_saves_t& found, const own_saves_t& own,
	                      const save_work_t& work, const save_t& save, menu_view_t& view );

	// what the screen asks of the client. any may be null.
	struct fullgame_actions_t {
		// start an official map, after switching to practice mode when practice is set.
		bool ( *m_start )( void* context, const char* map, bool practice );
		// load a save by name, after switching to practice mode when practice is set.
		bool ( *m_load )( void* context, const char* save, bool practice );
		// a coop category's map, played as a campaign run: at once when this
		// game hosts its partner already, else through the coop lobby
		// (#390). category is its name for the lobby; practice as for m_start.
		bool ( *m_coop_lobby )( void* context, const char* map, const char* category, bool practice );
		// save the running game under this name with the game's own save,
		// which the save redirect (#393) writes into the client's folder.
		bool ( *m_save )( void* context, const char* save );
		void* m_context;
	};

	class FullgameScreen {
	public:
		static constexpr const char* screen_id  = "fullgame";
		static constexpr const char* model_name = "fullgame_menu";
		static constexpr const char* document   = "screens/fullgame_menu/fullgame_menu.rml";

		struct sources_t {
			Ui*                m_ui;
			Store*             m_store;      // may be null: no PB or sum of best
			Config*            m_config;     // the category and start (the fullgame timer's settings); may be null: the defaults
			Events*            m_events;     // may be null: it never closes by itself
			const char*        m_saves;      // the game's save folder; null or empty: no Continue
			const char*        m_run_saves;  // the client's run save folder (#393); null or empty: no save starts or setup
			fullgame_actions_t m_actions;
		};

		FullgameScreen( ) = default;
		~FullgameScreen( );
		FullgameScreen( const FullgameScreen& )            = delete;
		FullgameScreen& operator=( const FullgameScreen& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_open;
		}

		void set_badge( const char* text, bool legal );

		// keyboard: Left/Right the group, Up/Down the category, Enter Play,
		// P Practice, C Continue, Escape back to the menu.
		void key( std::int32_t key );

		// a group picks its first offered category.
		void select_group( std::int32_t group );
		void select_category( std::int32_t index );
		// a start choice the client can start from; else it says why not.
		bool select_start( std::int32_t index );

		// Use your save: copies the player's own save of that start from the
		// game's save folder into the client's, on a worker; the screen says
		// how it went once it's done.
		bool use_save( std::int32_t index );
		// Make one: starts a new game in the current mode and, where the
		// save belongs (save_points), saves it with the game's own save.
		bool make_save( std::int32_t index );
		// whether a copy is still under way.
		bool copying( ) const noexcept {
			return m_copying >= 0;
		}

		// the selected category from its start (a map, a run save or the
		// coop lobby): Play as a timed run in the current mode, Practice in
		// practice mode.
		bool play( );
		bool practice( );
		bool resume( );

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

	private:
		const category_t&     current( ) const noexcept;
		const start_choice_t& start( ) const noexcept;
		bool                  experimental( ) const noexcept;
		void                  refresh( );
		void                  publish( );
		void                  notice( const char* text );
		bool                  launch( bool practice );
		void                  finish_copy( );
		void                  stop_making( const char* text, toast_t kind );

		static void on_frame( void* context, const frame_event_t& event );
		// while a save is being made.
		static void on_input( void* context, const entity_input_event_t& event );
		static void on_map( void* context, const map_loaded_event_t& event );
		static void on_save_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t   m_sources{ };
		std::string m_saves;
		std::string m_run_saves;
		ui_model_t  m_model{ invalid_model };
		bool        m_open{ };
		bool        m_installed{ };
		save_t      m_save{ };
		run_saves_t m_found{ };
		own_saves_t m_own{ };

		// Use your save's worker: it only reads the player's file and writes
		// the client's; the result waits in m_copy_result for the game thread.
		std::thread                 m_copy;
		std::int32_t                m_copying{ -1 };
		std::atomic< std::int32_t > m_copy_result{ -1 };  // an import_result_t once done

		// Make one: the start being made, and whether its save point passed.
		std::int32_t m_making{ -1 };
		bool         m_save_due{ };

		// bound values.
		menu_view_t     m_view{ };
		screen_badge_t  m_badge;
		ChamberBackdrop m_backdrop;  // the picture of the selected category's chapter
	};
}
