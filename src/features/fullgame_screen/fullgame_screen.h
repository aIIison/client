#pragma once

#include "chamber_backdrop.h"
#include "cm/cm_model.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "store.h"
#include "ui.h"
#include "screen_shared.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

// the Fullgame screen the main menu opens: the category with its PB and sum
// of best, New game, Continue (the game's newest save) and Chapter select,
// which starts a chapter in practice mode, never as a timed run. A coop
// category needs a partner, so its New game and Chapter select go to the
// coop lobby for a campaign run instead of starting the map. What it
// does to the game goes through fullgame_actions_t, which the client
// provides. Built when it opens; while it is closed no frame reaches it.
// Everything on the game thread.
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

	// one category as the list shows it.
	struct category_row_t {
		std::int32_t m_index;  // into categories
		char         m_name[ 64 ];
		char         m_pb[ 24 ];  // "PB 1:23:45.67", "No PB yet"
	};

	struct menu_view_t {
		std::array< category_row_t, category_count > m_categories;
		std::size_t                                  m_category_count;
		std::int32_t                                 m_category;  // into categories
		char                                         m_name[ 64 ];
		bool                                         m_has_pb;
		char                                         m_pb[ 16 ];  // "—" without one
		bool                                         m_has_sum_of_best;
		char                                         m_sum_of_best[ 16 ];  // "—" without a gold for every split
		std::int32_t                                 m_attempts;
		bool                                         m_has_continue;
		char                                         m_continue[ 96 ];  // "autosave · 5 min ago", or why it's off
	};

	// the view from the store: the categories offered (experimental ones only
	// with experimental), the current one's PB, sum of best and attempts, and
	// the save Continue loads.
	void build_menu_view( const Store& store, const category_t& current, bool experimental, const save_t& save, menu_view_t& view );

	// the first map of a chapter (into cm::chapter_count's order), as the
	// game plays it; null for an unknown chapter.
	const char* chapter_first_map( std::size_t chapter ) noexcept;

	// what the screen asks of the client. any may be null.
	struct fullgame_actions_t {
		// start an official map, after switching to practice mode when practice is set.
		bool ( *m_start )( void* context, const char* map, bool practice );
		// load a save by name.
		bool ( *m_load )( void* context, const char* save );
		// a coop category's map, played as a campaign run: at once when this
		// game hosts its partner already, else through the coop lobby
		// (#390). category is its name for the lobby; practice as for m_start.
		bool ( *m_coop_lobby )( void* context, const char* map, const char* category, bool practice );
		void* m_context;
	};

	class FullgameScreen {
	public:
		static constexpr const char* screen_id  = "fullgame";
		static constexpr const char* model_name = "fullgame_menu";
		static constexpr const char* document   = "screens/fullgame_menu/fullgame_menu.rml";

		struct sources_t {
			Ui*                m_ui;
			Store*             m_store;   // may be null: no PB or sum of best
			Config*            m_config;  // the category (the fullgame timer's setting); may be null: the default one
			Events*            m_events;  // may be null: it never closes by itself
			const char*        m_saves;   // the game's save folder; null or empty: no Continue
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

		// keyboard: Up/Down the category, Left/Right the chapter, Enter New
		// game, C Continue, P the chapter in practice, Escape back to the menu.
		void key( std::int32_t key );

		void select_category( std::int32_t index );
		void select_chapter( std::int32_t chapter );
		bool new_game( );
		bool resume( );
		bool play_chapter( std::int32_t chapter );

		const menu_view_t& view( ) const noexcept {
			return m_view;
		}

		std::int32_t chapter( ) const noexcept {
			return m_chapter;
		}

	private:
		const category_t& current( ) const noexcept;
		bool              experimental( ) const noexcept;
		void              refresh( );
		void              publish( );
		void              notice( const char* text );
		void              show_chapter( );
		bool              start( const char* map, bool practice, const char* failed );

		static void on_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t   m_sources{ };
		std::string m_saves;
		ui_model_t  m_model{ invalid_model };
		bool        m_open{ };
		bool        m_installed{ };
		save_t      m_save{ };

		// bound values.
		menu_view_t                                        m_view{ };
		std::array< cm::chapter_tab_t, cm::chapter_count > m_tabs{ };  // the category's mode: single player chapters or coop courses
		std::size_t                                        m_tab_count{ };
		std::int32_t                                       m_chapter{ };  // into cm_chapters
		screen_badge_t                                     m_badge;
		ChamberBackdrop                                    m_backdrop;  // the selected chapter's picture
	};
}
