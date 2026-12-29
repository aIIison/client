#pragma once

#include "component.h"
#include "custom_actions.h"
#include "settings/row_menu.h"
#include "settings/settings_search.h"
#include "step_rows.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Custom actions on Settings' Keys & mouse: the player's actions with Edit, and the open action's editor under its
// row: its name, mode, place, keys and steps, Duplicate and Delete. steps come from a search over every row one can set
// (step_rows.h). game thread, as the player acts; never per frame.
namespace p2sr::custom_actions {
	// one action as RML binds it.
	struct action_row_t {
		std::int32_t m_index;    // for the row's events
		bool         m_editing;  // its editor is open under it
		char         m_name[ CustomActions::max_name + 1 ];
		char         m_summary[ 160 ];  // "Field of view 60, Duck. While held, only in Coop."
		char         m_keys[ 64 ];      // "F, Mouse 4", or "Not bound"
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
		Ui*            m_ui;
		CustomActions* m_actions;

		// every row a step can set, read as the page opens (step_rows over the game options).
		std::vector< step_row_t > ( *m_rows )( void* context );

		// the keys bound to a command, as the engine names them ("F, Mouse
		// 4"); empty for none. null: none shown.
		std::string ( *m_keys )( void* context, const char* command );

		// goes to the action's row on the key map, waiting for a key.
		bool ( *m_capture )( void* context, const char* command );

		// where an action works, with its keys going along (the key map).
		bool ( *m_set_condition )( void* context, std::uint32_t action, settings::condition_t condition );

		// takes a deleted action's bind off every key. may be null.
		bool ( *m_unbind )( void* context, const char* command );

		void* m_context;
	};

	class CustomActionsPage : public SelfAdding< CustomActionsPage, Component > {
	public:
		static constexpr const char* model_name{ "custom_actions" };

		// the most matches the step search lists; typing narrows them.
		static constexpr std::size_t max_picks{ 48 };

		CustomActionsPage( );
		~CustomActionsPage( ) override;

		void install( ) override;

		// makes the data model, which the page's document binds
		// (screens/game_options/custom_actions.rml): before that loads.
		// false when the UI refused it.
		bool install( const page_sources_t& sources );
		void remove( ) override;

		// reads the rows and the keys again and shows the list, as the page opens.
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
		bool step_step( std::size_t index, control_steps_t steps );
		bool set_step( std::size_t index, const char* text );
		bool remove_step( std::size_t index );

		// the step search under the steps: opens it, lists the rows matching the query, and adds the one
		// picked; false with the note saying why for one the action can't take.
		void open_picker( );
		void close_picker( );
		void search( const char* query );
		bool pick( std::size_t index );

		// the key a "Key does..." step was waiting for (Esc cancels); the
		// search then lists the game actions it can do.
		bool remap_captured( std::int32_t code );

		// an action's editor opens: a match of Settings' search, or Your keys' Go to. 0 for New action's row.
		// false for an unknown action.
		bool show_action( std::int32_t id );

		// an action's steps in words, for the key map: "Field of view 60, Duck". empty for an unknown one.
		std::string steps_text( std::uint32_t id ) const;

		// New action and each action by its name, for Settings' search, on the page's section.
		void search_entries( std::int32_t section, settings::search_add_fn_t add, void* sink ) const;

		// Escape ends the step search, then a confirm, then the editor. false when none was open.
		bool escape( );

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
		// every row a step can set, and an action's keys, as Keys & mouse has them (custom_actions_client.cpp).
		std::vector< step_row_t > client_rows( );
		std::string               key_labels( const char* command );

		// custom_actions_editor.cpp: changing the open action, its steps and its key.

		bool bind_model( );
		void bind_events( model_binder_t& bind );
		void captured( const char* const* arguments, std::size_t count );

		// where the action acts: the rows' own "Only in" picker.
		void                  set_menu_source( );
		std::uint32_t         offers_of( setting_id_t action ) const;
		settings::condition_t condition_of( setting_id_t action ) const;
		bool                  set_condition( setting_id_t action, settings::condition_t condition );

		// the list and the editor from the actions, and the UI told.
		void        publish( );
		void        show_row( const action_t& action, action_row_t& row ) const;
		std::string steps_of( const action_t& action ) const;
		std::string summary_of( const action_t& action ) const;
		void        publish_editor( );
		void        show_step( const step_t& step, step_view_t& view ) const;
		void        show_remap( const step_t& step, step_view_t& view ) const;

		// the step search.
		void publish_picks( );
		bool matches( const step_row_t& row ) const;
		void ask_remap_key( );
		void end_remap( );

		const action_t*   edited( ) const noexcept;
		const step_row_t* row_of( const step_t& step ) const noexcept;

		page_sources_t            m_sources{ };
		ui_model_t                m_model{ invalid_model };
		settings::RowMenu         m_menu;
		std::vector< step_row_t > m_step_rows;
		std::uint32_t             m_editing{ };
		std::uint32_t             m_serial{ };  // the actions' serial the list shows

		// fixed tables, made at install and never resized, so the UI's pointers to them stay valid.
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
	};
}
