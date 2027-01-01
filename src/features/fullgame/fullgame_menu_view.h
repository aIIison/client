#pragma once

#include "fullgame/fullgame.h"
#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the Full game screen shows of the store and the save folders, as plain values it binds. UI-free, so the
// tests check it without a screen.
namespace p2sr::fullgame {
	// the game's newest save.
	struct save_t {
		bool         m_found;
		char         m_name[ 64 ];   // the file's name without .sav, what `load` takes
		std::int64_t m_age_seconds;  // since it was written
	};

	// the newest .sav in folder or one folder below it (the game keeps one per account); m_found is false
	// without one. It reads the folder, so it runs when the screen opens, never per frame.
	save_t newest_save( const char* folder );

	// a save's name as players know it: the game's quick and auto saves as "Quicksave" and "Autosave", any
	// other save by its file name.
	const char* save_label( const char* name ) noexcept;

	// speedrun.com's groups of the categories.
	enum class group_t : std::int32_t {
		full_game,  // a run from a campaign's start to its end
		chapters,   // single player chapters
		courses,    // coop courses, online and Solo Co-op
	};

	inline constexpr std::size_t group_count{ 3 };

	// the group a category belongs to: a full game run starts where its campaign starts (single player's start
	// choice, coop's calibration course) and ends where the campaign ends (single player's moon shot); the rest
	// are single player chapters or coop courses.
	group_t category_group( const category_t& category ) noexcept;

	// the group's categories in the order the list shows them, as places in categories: those always offered
	// first, then the experimental ones (Single Player SLA after Solo Co-op, as speedrun.com lists them).
	std::vector< std::size_t > group_categories( group_t group, bool experimental );

	// one category as the list shows it.
	struct category_row_t {
		std::int32_t m_index;  // into categories
		char         m_name[ 64 ];
		char         m_pb[ 16 ];  // "—" without one
	};

	// one of single player's start choices as the screen shows it.
	struct start_row_t {
		std::int32_t m_index;  // into start_choices
		char         m_name[ 32 ];
		bool         m_available;  // a new game always; a save once the client has it
	};

	// which start choices the client can start from, in start_choices' order: a new game always, a save when
	// its file is there.
	using saves_found_t = std::array< bool, start_choice_count >;

	// the run saves in run_saves, the client folder's saves/, where the packages and install.ps1 bundle the
	// approved ones; a folder that is null, empty or missing has none. It reads the folder, so it runs when the
	// screen opens, never per frame.
	saves_found_t find_run_saves( const char* run_saves );

	// one of the player's finished runs as the list shows it.
	struct run_row_t {
		std::int64_t m_id;     // the store's
		std::int32_t m_index;  // its row
		char         m_time[ 16 ];
		char         m_date[ 24 ];   // when it started, as the Demos screen shows dates
		bool         m_pb;           // the time that stands as the personal best above the list
		bool         m_reconnected;  // an online run whose connection was lost: no personal best
		bool         m_gone;         // deleted: the row folds away
	};

	// the finished runs played here of the selected category, fastest first. a deleted one keeps its row, folded, until
	// another category's runs take its place, so every other row stays the same element.
	struct run_rows_t {
		std::string                                    m_category;  // the store's key of the runs
		std::array< run_row_t, 2 * max_store_history > m_rows;
		std::size_t                                    m_count;
		std::int32_t                                   m_left;  // those not deleted
	};

	// everything the screen shows but the Board tab.
	struct menu_view_t {
		// the selected category's group, and the group's categories.
		std::int32_t                                 m_group;  // group_t
		std::array< category_row_t, category_count > m_categories;
		std::size_t                                  m_category_count;

		// the selected category's card.
		std::int32_t m_category;  // into categories
		char         m_name[ 64 ];
		bool         m_has_pb;
		char         m_pb[ 16 ];  // "—" without one
		bool         m_has_sum_of_best;
		char         m_sum_of_best[ 16 ];  // "—" without a gold for every split

		// the start choice, which shows when the category starts as it says.
		bool                                          m_start_choice;
		std::array< start_row_t, start_choice_count > m_starts;
		std::size_t                                   m_start_count;
		std::int32_t                                  m_start;  // the chosen start, into start_choices
		bool                                          m_has_start_note;
		char                                          m_start_note[ 640 ];  // which saves this client is missing

		// what a chapter's run starts with: whether the category offers it, and what is chosen.
		bool m_offers_betsrighter;
		bool m_betsrighter;
		bool m_offers_fly;
		bool m_fly;

		// Continue: "Autosave, 5 min ago", or why it's off.
		bool m_has_continue;
		char m_continue[ 96 ];
	};

	// what the player chose and which saves there are: what the view shows.
	struct menu_choices_t {
		const category_t*     m_category{ };
		bool                  m_experimental{ };  // the experimental categories are listed too
		const start_choice_t* m_start{ };
		saves_found_t         m_found{ };  // the run saves the client has
		save_t                m_save{ };   // the save Continue loads

		// a chapter's PB is the one of the setups it starts with.
		bool m_betsrighter{ true };
		bool m_fly{ true };
	};

	// the view from the store: the chosen category's group, its PB, sum of best and attempts, the start choice
	// and the save Continue loads.
	void build_menu_view( const Store& store, const menu_choices_t& choices, menu_view_t& view );

	// brings the rows up to what the store has now. category is the key its runs are kept under.
	void show_runs( const Store& store, const char* map, const char* category, run_rows_t& rows );
}
