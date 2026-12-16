#pragma once

#include "custom_actions/step_rows.h"
#include "dropdown.h"
#include "load_rules.h"
#include "settings/row_menu.h"
#include "settings/settings_screen.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Load rules page in Settings (#1245): the player's rules in the order
// they apply, each with Edit, Move up, Move down and Delete (a second press
// confirms), and New rule, which opens a search over every setting and game
// option a rule can set. Edit opens the rule under its row: its setting
// (Change opens the same search) and its value with the control its row's
// kind has, its maps (a search over the official maps, each with a tick;
// Any map clears them), where it acts (the rows' "Only in" picker, RowMenu)
// and its fullgame category (a dropdown, Any category first). In Run mode a practice_only row isn't offered,
// and a rule on one says it acts only in Practice mode. The "load_rules"
// data model and screen (screens/load_rules/load_rules.rml). All calls on
// the game thread, when the page opens or the player does something there;
// never per frame.
namespace p2sr::load_rules {
	// one rule as RML binds it.
	struct rule_row_t {
		std::int32_t m_index;    // for the row's events
		bool         m_editing;  // its editor is open under it
		bool         m_first;
		bool         m_last;
		char         m_title[ 112 ];    // "Frame rate limit: 30"
		char         m_summary[ 200 ];  // "Tube Ride, Long Fall · Only in Coop"
	};

	// one row the setting search found.
	struct pick_row_t {
		std::int32_t m_index;    // into the step rows
		bool         m_refused;  // practice_only, in Run mode
		char         m_label[ 64 ];
		char         m_where[ 72 ];
	};

	// one map of the map search.
	struct map_row_t {
		std::int32_t m_index;  // into the map list
		bool         m_checked;
		char         m_name[ 48 ];
		char         m_where[ 64 ];  // "Chapter 1: The Courtesy Call", or "Not an official map"
	};

	// the editor's two lists, as the theme's dropdown binds them: a choice
	// row's value, and the fullgame category.
	struct choice_row_t {
		std::int32_t m_id;
		char         m_value[ 64 ];
	};

	struct page_sources_t {
		Ui*                       m_ui;
		settings::SettingsScreen* m_settings;  // the page joins its navigation and search
		LoadRules*                m_rules;

		// every row a rule can set, read as the page opens
		// (custom_actions::step_rows; a rule takes its settings and options).
		std::vector< custom_actions::step_row_t > ( *m_rows )( void* context );

		// how the run rules treat a row (practice_only: Practice mode
		// only); null: every row is free.
		row_rule_fn_t m_row_rule;

		// the player is in Run mode; null: never.
		bool ( *m_run_mode )( void* context );

		void* m_context;
	};

	class LoadRulesPage {
	public:
		static constexpr const char* page_id    = "load_rules";
		static constexpr const char* screen_id  = "load_rules";
		static constexpr const char* model_name = "load_rules";
		static constexpr const char* document   = "screens/load_rules/load_rules.rml";
		static constexpr const char* title      = "Load rules";
		// the most matches the setting search lists; typing narrows them.
		static constexpr std::size_t max_picks{ 48 };
		// the sub-sections: the rules (0), then how they work (1).
		static constexpr std::int32_t section_count{ 2 };

		// the dropdowns' ids (choice_row_t::m_id).
		static constexpr std::int32_t value_list{ 0 };
		static constexpr std::int32_t category_list{ 1 };

		static constexpr const char* practice_note{ "That setting is for Practice mode only: switch to Practice mode to make a rule for it." };

		LoadRulesPage( ) = default;
		~LoadRulesPage( );
		LoadRulesPage( const LoadRulesPage& )            = delete;
		LoadRulesPage& operator=( const LoadRulesPage& ) = delete;

		// registers the screen and its model, and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// reads the rows again and shows the list.
		void refresh( );

		// the list's buttons. New rule opens the setting search; the
		// setting picked makes the rule, at the row's value now.
		void add( );
		bool edit( std::size_t index );  // again: closes it
		bool move( std::size_t index, std::int32_t places );
		bool ask_delete( std::size_t index );  // a second press deletes
		void cancel_delete( );

		// the editor's controls, on the rule being edited.
		bool open_conditions( );
		// the category's dropdown: 0 Any category, then fullgame::categories.
		bool set_category( std::size_t place );
		// a choice row's dropdown: the row's choice at index.
		bool set_choice( std::size_t index );
		bool toggle_value( );
		bool step_value( double steps );
		bool set_value( const char* text );

		// the map search: opens under the maps, lists the maps matching the
		// query; a map's tick adds or takes it out, Any map clears them.
		void open_maps( );
		void close_maps( );
		void search_maps( const char* query );
		bool toggle_map( std::size_t index );
		bool any_map( );

		// the setting search, for New rule or the rule's Change.
		void open_picker( );
		void close_picker( );
		void search( const char* query );
		bool pick( std::size_t index );

		bool open( );
		void close( );

		// a key on the page (ui_key): Escape closes a search, then a
		// confirm, then the editor, then the page; Page Up and Page Down go
		// to the other sub-section, then the pages around.
		void key( std::int32_t key );

		// the rule being edited; 0 for none.
		std::uint32_t editing( ) const noexcept {
			return m_editing;
		}

		const char* note( ) const noexcept {
			return m_note;
		}

		const rule_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const pick_row_t* picks( ) const noexcept {
			return m_picks.data( );
		}

		std::size_t pick_count( ) const noexcept {
			return m_pick_count;
		}

		const map_row_t* maps( ) const noexcept {
			return m_maps.data( );
		}

		std::size_t map_count( ) const noexcept {
			return m_map_count;
		}

		settings::RowMenu& menu( ) noexcept {
			return m_menu;
		}

		Dropdown& dropdown( ) noexcept {
			return m_dropdown;
		}

	private:
		// a map the list offers: an official one, or one a rule names.
		struct map_t {
			std::string m_file;
			std::string m_name;
			std::string m_where;
		};

		void                              publish( );
		void                              publish_editor( );
		void                              publish_picks( );
		void                              publish_maps( );
		const rule_t*                     edited( ) const noexcept;
		const custom_actions::step_row_t* row_of( const step_t& step ) const noexcept;
		std::string                       summary_of( const rule_t& rule ) const;
		std::string                       title_of( const rule_t& rule ) const;
		bool                              practice_row( const step_t& step ) const;
		std::int32_t                      page_index( ) const noexcept;
		void                              turn( std::int32_t direction );

		page_sources_t                            m_sources{ };
		ui_model_t                                m_model{ invalid_model };
		settings::RowMenu                         m_menu;
		Dropdown                                  m_dropdown;
		choice_row_t                              m_value_row{ value_list, {} };
		choice_row_t                              m_category_row{ category_list, {} };
		std::size_t                               m_list_count{ 1 };  // each list binds its one row
		std::vector< custom_actions::step_row_t > m_step_rows;
		std::vector< map_t >                      m_map_list;
		std::uint32_t                             m_editing{ };

		// fixed tables, made at install and never resized, so the UI's
		// pointers to them stay valid.
		std::vector< rule_row_t > m_rows;
		std::size_t               m_count{ };
		std::vector< pick_row_t > m_picks;
		std::size_t               m_pick_count{ };
		std::vector< map_row_t >  m_maps;
		std::size_t               m_map_count{ };

		// bound scalars.
		std::int32_t m_edit_index{ -1 };  // the row being edited
		std::int32_t m_confirm{ -1 };     // the row asking to delete
		bool         m_picking{ };        // the setting search is open
		bool         m_picking_new{ };    // ... for New rule, above the list
		bool         m_choosing_maps{ };  // the map search is open
		bool         m_more{ };           // the setting search found more than it lists
		bool         m_full{ };           // the list can't take another rule
		bool         m_any_map{ };        // the edited rule has no maps
		std::int32_t m_value_kind{ };     // custom_actions::value_kind_t of the edited rule's row
		bool         m_value_on{ };
		bool         m_missing{ };  // its row is gone (a mod's, unloaded): the rule does nothing
		bool         m_at_minimum{ };
		bool         m_at_maximum{ };
		char         m_setting[ 64 ]{ };  // the edited rule's row, as its page names it
		char         m_setting_where[ 96 ]{ };
		char         m_value[ 64 ]{ };
		char         m_range[ 48 ]{ };
		char         m_map_text[ 160 ]{ };  // "Any map", or the maps
		char         m_where[ 96 ]{ };      // the rule's place, "Anywhere"
		char         m_note[ 160 ]{ };      // why a setting wasn't picked
		char         m_query[ 64 ]{ };      // the setting search's text
		char         m_map_query[ 64 ]{ };  // the map search's text
		char         m_status[ 48 ]{ };     // "3 rules"
	};
}
