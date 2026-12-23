#pragma once

#include "game_options_model.h"
#include "key_board.h"
#include "key_editor.h"
#include "key_map.h"
#include "key_map_views.h"
#include "settings/map_search.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the key map on Keys & mouse (screens/game_options/key_map.rml, the 'key_map' data model): a picture of the keyboard
// and the mouse for each place, what the chosen key does, and everything a key can do. key_map.h says what shows and
// key_editor.h changes it. game thread; everything here runs on an event.
namespace p2sr::game_options {
	class KeyMapScreen {
	public:
		static constexpr const char* model_name{ "key_map" };

		// the page around it.
		struct page_t {
			// keys changed, or the map waits for a key or no longer does: the page shows its rows and bars again.
			void ( *m_changed )( void* context );

			void ( *m_show_list )( void* context );
			void ( *m_edit_action )( void* context, std::uint32_t action );

			// a custom action's steps in words: "Field of view 60, Duck".
			std::string ( *m_steps )( void* context, std::uint32_t action );

			void* m_context;
		};

		explicit KeyMapScreen( GameOptionsModel& model ) noexcept
		    : m_model( model ), m_map( model ), m_editor( model ) {
		}

		// makes the data model, before the page's document loads; false when the UI refused it.
		bool install( Ui& ui, const page_t& page );
		void remove( );

		// the page opened: the map starts at Everywhere, on the key chosen last.
		void opened( );

		// shows what the binds and actions say now.
		void publish( );

		// a key while the map shows; false for one it leaves to the page. escape ends what is open in it, and is false
		// when nothing was.
		bool key( std::int32_t key, bool shift, bool control );
		bool escape( );

		// goes to a key, or to what does a command: its first key, or its line when it has none.
		void select_key( std::int32_t code );
		void select_command( const char* command );

		// the map waits for a key: for an action, or for the key another one swaps with. the text says so.
		bool waiting( ) const noexcept {
			return m_wait != wait_t::none;
		}

		const char* wait_text( ) const noexcept {
			return m_wait_text.c_str( );
		}

		void captured( std::int32_t code );
		void stop_waiting( );

		// -- the document's events --

		void set_place( std::int32_t place );
		void show_pad( bool pad );
		void click_key( std::size_t index );

		// a control of the panel, clicked or entered (map_control).
		void act( std::int32_t control );
		void search_maps( const char* query );
		void map_field_key( std::int32_t key );

		void set_filter( std::int32_t filter );
		void click_action( std::size_t index );

		// an action or a key dragged onto a key.
		void drag_action( std::size_t index );
		void drag_key( std::size_t index );
		void drop( std::size_t index );
		void end_drag( );

		// -- what shows --

		map_place_t place( ) const noexcept {
			return static_cast< map_place_t >( m_place );
		}

		// the chosen key's place in keys( ).
		std::size_t chosen( ) const noexcept {
			return static_cast< std::size_t >( m_chosen );
		}

		std::int32_t chosen_code( ) const noexcept {
			return m_board.empty( ) ? 0 : m_board[ chosen( ) ].m_code;
		}

		std::int32_t control( ) const noexcept {
			return m_control;
		}

		const std::vector< key_view_t >& keys( ) const noexcept {
			return m_keys;
		}

		std::size_t job_count( ) const noexcept {
			return m_job_count;
		}

		const std::vector< job_view_t >& jobs( ) const noexcept {
			return m_jobs;
		}

	private:
		// where the keyboard is.
		enum class zone_t {
			board,
			panel,
			filters,
			actions,
		};

		enum class wait_t {
			none,
			action,
			swap,
		};

		// what the next action picked from the list is for.
		enum class pick_t {
			none,
			give,
			beside,
			change,
		};

		// binding: key_map_screen.cpp.
		void make_board( std::int32_t chosen_code );
		void make_rows( );
		void bind_board( model_binder_t& bind );
		void bind_panel( model_binder_t& bind );
		void bind_actions( model_binder_t& bind );

		void press_button( std::int32_t button );
		void turn_wheel( float delta );
		void show_list( );

		// the picture.
		void        choose( std::size_t index );
		std::size_t board_index( std::int32_t code ) const noexcept;
		void        publish_board( );

		// an edit was made, or refused.
		void edited( bool done );
		void wait_for( wait_t wait, const std::string& text );

		// the chosen key's jobs: key_map_panel.cpp.
		const bound_key_t* chosen_key( ) const noexcept;

		// the custom action behind a job when it is more than one made here for a command; null for any other.
		const custom_actions::action_t* own_action( const key_job_t& job ) const noexcept;

		void         publish_panel( );
		void         publish_jobs( );
		bool         shown_here( const key_job_t& job ) const noexcept;
		void         show_job( const key_job_t& job, std::size_t index, bool open );
		void         show_mode( const key_job_t& job, job_view_t& view );
		void         show_place( const key_job_t& job, job_view_t& view );
		std::string  detail_of( const key_job_t& job ) const;
		std::string  usual_job( ) const;
		std::int32_t mode_of( const key_job_t& job ) const noexcept;
		void         publish_buttons( );
		void         publish_maps( );

		// its controls.
		void act_on_key( std::int32_t control );
		void act_on_job( std::size_t job, std::int32_t control );
		void change_job( std::size_t job, std::int32_t control );
		void change_place( std::size_t job, const settings::place_t& place );
		void toggle_map( std::size_t index );
		void go_to( const key_job_t& job );
		void open_job( std::int32_t job );
		void open_place_job( );
		void reopen( const key_job_t& old );

		// everything a key can do: key_map_actions.cpp.
		void publish_actions( );
		void start_pick( pick_t pick, std::size_t job = 0 );
		void pick_action( const std::string& command );
		void new_action( );
		void give_dragged( std::int32_t code );
		bool find_action( std::size_t& column, std::size_t& row ) const noexcept;

		// the keyboard: key_map_keys.cpp.
		void press( );
		void clear( );
		void move( std::int32_t across, std::int32_t down );
		void move_on_board( std::int32_t across, std::int32_t down );
		void move_in_panel( std::int32_t across, std::int32_t down );
		void move_in_filters( std::int32_t across, std::int32_t down );
		void move_in_actions( std::int32_t across, std::int32_t down );
		void enter_panel( );
		void enter_actions( );
		void enter_filters( );
		void enter_board( );
		bool focus_action( std::size_t column, std::size_t row, std::int32_t down );
		bool type_map( std::int32_t key );
		void jump_to_key( std::int32_t key );
		void turn_place( std::int32_t direction );

		GameOptionsModel& m_model;
		KeyMap            m_map;
		KeyEditor         m_editor;
		Ui*               m_ui{ };
		page_t            m_page{ };
		ui_model_t        m_handle{ invalid_model };

		// the picture's keys. every list the UI reads keeps its size, so its pointers stay valid.
		std::vector< board_key_t >                 m_board;
		std::vector< key_view_t >                  m_keys;
		std::size_t                                m_key_count{ };
		std::array< place_tab_t, map_place_count > m_places{ };
		std::array< kind_view_t, job_kind_count >  m_kinds{ };
		std::size_t                                m_place_count{ map_place_count };
		std::size_t                                m_kind_count{ job_kind_count };
		std::int32_t                               m_place{ };
		std::int32_t                               m_chosen{ };
		bool                                       m_pad{ };
		char                                       m_sensitivity[ 16 ]{ };

		// the chosen key before Ctrl, Shift or Alt was pressed, which may start a shortcut; -1 for none.
		std::int32_t m_before_modifier{ -1 };

		// the chosen key's panel: its jobs, the one that is open (its place in the key's entry, -1 for none), its place
		// chips and the map search.
		std::vector< job_view_t > m_jobs;
		std::size_t               m_job_count{ };
		std::int32_t              m_open{ -1 };
		std::array< chip_t, 7 >   m_chips{ };
		std::size_t               m_chip_count{ };
		settings::MapSearch       m_map_search;
		bool                      m_choosing_maps{ };
		char                      m_map_query[ 48 ]{ };

		// its texts and buttons.
		char m_key_name[ 24 ]{ };
		char m_title[ 48 ]{ };
		char m_note[ 128 ]{ };
		bool m_warns{ };  // one press would run several of the game's actions
		char m_give_text[ 40 ]{ };
		bool m_can_give{ };
		bool m_adds{ };  // giving it something adds to what it does in the place
		bool m_can_move{ };
		bool m_can_clear{ };
		bool m_refused{ };  // the last edit couldn't be made

		// everything a key can do.
		std::vector< map_action_t >                                m_actions;
		std::array< std::vector< action_view_t >, action_columns > m_columns;
		std::array< std::size_t, action_columns >                  m_column_counts{ };
		std::int32_t                                               m_filter{ };
		bool                                                       m_filter_focus{ };
		std::int32_t                                               m_action_focus{ -1 };
		char                                                       m_list_title[ 64 ]{ };

		// the keyboard: its zone, and in the panel the controls line by line and the one that has it.
		zone_t                                     m_zone{ zone_t::board };
		std::vector< std::vector< std::int32_t > > m_lines;
		std::int32_t                               m_control{ map_control::none };
		std::int32_t                               m_field_key{ -1 };  // a key the map search's field had

		// what goes on: a pick from the list, a wait for a key, a drag.
		pick_t       m_pick{ pick_t::none };
		std::size_t  m_pick_job{ };
		wait_t       m_wait{ wait_t::none };
		std::string  m_wait_command;
		std::string  m_wait_text;
		std::int32_t m_dragged_action{ -1 };
		std::int32_t m_dragged_key{ -1 };
	};
}
