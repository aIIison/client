#pragma once

#include "custom_actions.h"
#include "settings/row_menu.h"
#include "settings/settings_screen.h"
#include "step_rows.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Custom actions page in Settings: the player's actions, each
// with Edit, Duplicate and Delete (a second press confirms), and New action.
// Edit opens the action under its row: its name, how its key acts (Each
// press, Toggle, While held), where it acts (the rows' "Only in" picker,
// RowMenu), its keys (Set key opens Controls at its row) and its steps, each
// with the value control its row's kind has. Add a step opens a search over
// every row a step can set (step_rows.h); a second game action is greyed,
// and picking it says why. "Key does..." asks for a key (a capture
// bar: press a key, a mouse button or the wheel), then lists the game's
// actions for what it does. The "custom_actions" data model and screen
// (screens/settings/custom_actions.rml). All calls on the game thread, when
// the page opens or the player does something there; never per frame.
namespace p2sr::custom_actions {
	// one action as RML binds it.
	struct action_row_t {
		std::int32_t m_index;    // for the row's events
		bool         m_editing;  // its editor is open under it
		char         m_name[ CustomActions::max_name + 1 ];
		char         m_summary[ 160 ];  // "While held · 3 steps · Only in Coop"
		char         m_keys[ 64 ];      // "F, Mouse 4", or "No key"
	};

	// one step of the action being edited.
	struct step_view_t {
		std::int32_t m_index;
		std::int32_t m_kind;     // value_kind_t
		bool         m_on;       // a toggle's value
		bool         m_missing;  // its row is gone (a mod's, unloaded): it does nothing
		bool         m_at_minimum;
		bool         m_at_maximum;
		char         m_label[ 64 ];
		char         m_where[ 72 ];
		char         m_value[ 64 ];  // a number as typed, a choice's label
		char         m_range[ 48 ];
	};

	// one row the step search found.
	struct pick_row_t {
		std::int32_t m_index;    // into the step rows
		bool         m_refused;  // a second game action, or a row the action has
		char         m_label[ 64 ];
		char         m_where[ 72 ];
	};

	struct page_sources_t {
		Ui*                       m_ui;
		settings::SettingsScreen* m_settings;  // the page joins its navigation and search
		CustomActions*            m_actions;

		// every row a step can set, read as the page opens (step_rows over
		// the game options, read again).
		std::vector< step_row_t > ( *m_rows )( void* context );

		// the keys bound to a command, as the engine names them ("F, Mouse
		// 4"); empty for none. null: none shown.
		std::string ( *m_keys )( void* context, const char* command );

		// opens Controls at an action's row, waiting for a key.
		bool ( *m_capture )( void* context, const char* command );

		// takes a deleted action's bind off every key. may be null.
		bool ( *m_unbind )( void* context, const char* command );

		void* m_context;
	};

	class CustomActionsPage {
	public:
		static constexpr const char* page_id    = "custom_actions";
		static constexpr const char* screen_id  = "custom_actions";
		static constexpr const char* model_name = "custom_actions";
		static constexpr const char* document   = "screens/settings/custom_actions.rml";
		static constexpr const char* title      = "Custom actions";
		// the most matches the step search lists; typing narrows them.
		static constexpr std::size_t max_picks{ 48 };
		// the sub-sections: the actions (0), then how they work (1).
		static constexpr std::int32_t section_count{ 2 };

		CustomActionsPage( ) = default;
		~CustomActionsPage( );
		CustomActionsPage( const CustomActionsPage& )            = delete;
		CustomActionsPage& operator=( const CustomActionsPage& ) = delete;

		// registers the screen and its model, and adds the page to Settings;
		// false when the UI or Settings refused any of it.
		bool install( const page_sources_t& sources );
		void remove( );

		// reads the rows and the keys again and shows the list.
		void refresh( );

		// the list's buttons.
		bool add( );
		bool edit( std::size_t index );  // again: closes it
		bool duplicate( std::size_t index );
		bool ask_delete( std::size_t index );  // a second press deletes
		void cancel_delete( );

		// the editor's controls, on the action being edited.
		bool rename( const char* name );
		bool set_mode( std::int32_t mode );
		bool open_conditions( );
		bool set_key( );
		bool toggle_step( std::size_t index );
		bool step_step( std::size_t index, double steps );
		bool set_step( std::size_t index, const char* text );
		bool remove_step( std::size_t index );

		// the step search: opens under the steps, lists the rows matching
		// the query, and adds the one picked; false with the note saying why
		// for one the action can't take.
		void open_picker( );
		void close_picker( );
		void search( const char* query );
		bool pick( std::size_t index );

		// the key a "Key does..." step was waiting for (Esc cancels); the
		// search then lists the game actions it can do.
		bool remap_captured( std::int32_t code );

		bool open( );
		void close( );

		// the page with an action's editor open: Your keys' Go to on
		// Controls. false for an unknown action.
		bool show_action( std::uint32_t id );

		// a key on the page (ui_key): Escape closes the search, then a
		// confirm, then the editor, then the page; Page Up and Page Down go
		// to the other sub-section, then the pages around.
		void key( std::int32_t key );

		// the action being edited; 0 for none.
		std::uint32_t editing( ) const noexcept {
			return m_editing;
		}

		const char* note( ) const noexcept {
			return m_note;
		}

		const action_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const step_view_t* steps( ) const noexcept {
			return m_steps.data( );
		}

		std::size_t step_count( ) const noexcept {
			return m_step_count;
		}

		const pick_row_t* picks( ) const noexcept {
			return m_picks.data( );
		}

		std::size_t pick_count( ) const noexcept {
			return m_pick_count;
		}

		settings::RowMenu& menu( ) noexcept {
			return m_menu;
		}

	private:
		bool                  bind_model( );
		void                  bind_events( model_binder_t& bind );
		void                  set_menu_source( );
		settings::condition_t condition_of( setting_id_t action ) const;
		bool                  set_condition( setting_id_t action, settings::condition_t condition );

		// the page in Settings' navigation and search.
		bool        add_to_settings( settings::SettingsScreen& settings );
		static void search_entries( void* context, settings::search_add_fn_t add, void* sink );
		static bool show_result( void* context, std::int32_t section, std::int32_t item );

		// the list and the editor from the actions, and the UI told.
		void              publish( );
		void              publish_editor( );
		void              show_step( const step_t& step, step_view_t& view ) const;
		void              publish_picks( );
		void              end_remap( );
		const action_t*   edited( ) const noexcept;
		const step_row_t* row_of( const step_t& step ) const noexcept;
		std::int32_t      page_index( ) const noexcept;
		void              turn( std::int32_t direction );

		page_sources_t            m_sources{ };
		ui_model_t                m_model{ invalid_model };
		settings::RowMenu         m_menu;
		std::vector< step_row_t > m_step_rows;
		std::uint32_t             m_editing{ };
		std::uint32_t             m_serial{ };  // the actions' serial the list shows

		// fixed tables, made at install and never resized, so the UI's
		// pointers to them stay valid.
		std::vector< action_row_t > m_rows;
		std::size_t                 m_count{ };
		std::vector< step_view_t >  m_steps;
		std::size_t                 m_step_count{ };
		std::vector< pick_row_t >   m_picks;
		std::size_t                 m_pick_count{ };

		// bound scalars.
		std::int32_t m_edit_index{ -1 };  // the row being edited
		std::int32_t m_confirm{ -1 };     // the row asking to delete
		std::int32_t m_mode{ };           // the edited action's mode_t
		bool         m_picking{ };
		bool         m_remap_capture{ };  // a "Key does..." step waits for its key
		std::int32_t m_remap_key{ };      // the key it got; 0 for none yet
		bool         m_more{ };           // the search found more than it lists
		bool         m_full{ };           // the list can't take another action
		char         m_name[ CustomActions::max_name + 1 ]{ };
		char         m_where[ 96 ]{ };  // the action's condition, "Anywhere"
		char         m_keys[ 64 ]{ };
		char         m_note[ 160 ]{ };   // why a step wasn't added
		char         m_prompt[ 96 ]{ };  // "What should Mouse wheel up do?"
		char         m_query[ 64 ]{ };   // the step search's text
		char         m_status[ 48 ]{ };  // "3 actions"
	};
}
