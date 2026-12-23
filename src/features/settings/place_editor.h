#pragma once

#include "config.h"
#include "row_places.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a Settings row's values by place, opened from the row's menu
// (row_menu.h: a place, or Add a place) under the row itself: it unfolds
// there and pushes the rows below down (ui/elements/place_slot.h). It shows the
// whole list: the row's own value first ("Everywhere else"), then each
// exception on a line, its place and its value with the row's own control
// (a switch, or - and + around a number field, stepped and kept in range as
// the row is), Move up, Move down and Remove, then Add a place. A line's
// place opens under it when picked: where (the "Only in" bits in their
// three groups: who plays, which colour, which kind of game) and which maps
// (Choose maps opens a search over the official maps, each with a tick;
// Any map clears them). Every edit goes into the row's list at once; a new
// place is added once it names something. The template p2sr-place-editor
// (theme/place_editor.rml) shows it; bound into the settings model:
//   place_shown, place_owner, place_own, place_type (0 switch,
//   1 whole number, 2 decimal), place_lines (each: index,
//   selected, draft, on, at_minimum, at_maximum, first, last, place,
//   value), place_full, place_players, place_colours, place_modes (the bits
//   of each group, for the picked line), place_map_text, place_any_map,
//   place_choosing, place_map_query, place_maps, place_note,
//   place_pick( line ), place_add( ), place_bit( index ),
//   place_maps_open( ), place_maps_close( ), place_maps_search( text ),
//   place_map_toggle( index ), place_any( ), place_toggle( line ),
//   place_step( line, direction, shift, alt ), place_set( line, text ),
//   place_move( line, places ), place_remove( line ), place_close( )
// Nothing runs while it is closed. All calls on the game thread.
namespace p2sr::settings {
	// one "Only in" bit as RML binds it, in its group.
	struct place_bit_t {
		std::int32_t m_index;  // into condition_names
		std::int32_t m_group;  // 0 who plays, 1 which colour, 2 which kind of game
		bool         m_on;
		char         m_label[ 32 ];
	};

	// one map of the map search.
	struct place_map_t {
		std::int32_t m_index;  // into the map list
		bool         m_checked;
		char         m_name[ 48 ];
		char         m_where[ 64 ];  // "Chapter 1: The Courtesy Call", or "Not an official map"
	};

	// one line of the list: an exception, or the new place being made.
	struct place_line_t {
		std::int32_t m_index;
		bool         m_selected;  // its place is open under it
		bool         m_draft;     // Add a place's, not in the list until it names something
		bool         m_on;
		bool         m_at_minimum;
		bool         m_at_maximum;
		bool         m_first;
		bool         m_last;
		char         m_place[ 96 ];  // "Challenge mode", "Practice · Ratman's Den"
		char         m_value[ 32 ];
	};

	class PlaceEditor {
	public:
		// the rows behind it (FeatureSettings::places, set_places).
		struct source_t {
			std::vector< exception_t > ( *m_places )( void* context, setting_id_t setting ){ };
			bool ( *m_set_places )( void* context, setting_id_t setting,
			                        const std::vector< exception_t >& exceptions ){ };
			void* m_context{ };
		};

		explicit PlaceEditor( Config& config );
		PlaceEditor( const PlaceEditor& )            = delete;
		PlaceEditor& operator=( const PlaceEditor& ) = delete;

		// binds it into the page's model; false when the UI refused any of it.
		bool bind( Ui& ui, ui_model_t model );

		void set_source( const source_t& source ) noexcept {
			m_source = source;
		}

		// called after it opened, closed or changed a row's list: a game
		// page's option rows show it (game_options_screen.h). null for none.
		using changed_fn_t = void ( * )( void* context );
		void set_changed( changed_fn_t changed, void* context ) noexcept {
			m_changed         = changed;
			m_changed_context = context;
		}

		// opens a row's list with the exception at index picked, or with a
		// new place (-1); false for a row that is no switch or number, or an
		// index past its list.
		bool open( setting_id_t setting, std::int32_t index );
		void close( );

		// the row's own value or its list changed elsewhere: shown again.
		void refresh( );

		// the list's controls, by line.
		void pick( std::size_t line );
		void add( );
		void toggle_value( std::size_t line );
		void step_value( std::size_t line, double steps );
		void set_value( std::size_t line, const char* text );
		void move( std::size_t line, std::int32_t places );
		void remove( std::size_t line );

		// the picked line's place.
		void flip( std::size_t bit );
		void open_maps( );
		void close_maps( );
		void search_maps( const char* query );
		void toggle_map( std::size_t index );
		void any_map( );

		bool showing( ) const noexcept {
			return m_shown;
		}

		// the row being edited; -1 for none.
		std::int32_t owner( ) const noexcept {
			return m_owner;
		}

		// the lines shown: the row's exceptions, then a new place if one is
		// being made; the picked one, -1 for none.
		const place_line_t* lines( ) const noexcept {
			return m_lines.data( );
		}
		std::size_t line_count( ) const noexcept {
			return m_line_count;
		}
		std::int32_t picked( ) const noexcept {
			return m_selected;
		}

		const place_map_t* maps( ) const noexcept {
			return m_maps.data( );
		}
		std::size_t map_count( ) const noexcept {
			return m_map_count;
		}

	private:
		// a map the list offers: an official one, or one the place names.
		struct map_t {
			std::string m_file;
			std::string m_name;
			std::string m_where;
		};

		void                       bind_events( model_binder_t& bind );
		const setting_info_t*      info( ) const;
		std::vector< exception_t > stored( ) const;

		// a line's exception, and the picked line's; null for none.
		exception_t* line_of( std::size_t line ) noexcept;
		exception_t* picked_line( ) noexcept;

		// what an edit does to the row's list.
		void edit( std::size_t line, const exception_t& edited );
		void edit_picked( const place_t& place );
		void store( );

		// what shows.
		void show_lines( const setting_info_t& row );
		void show_picked( const place_t& place );
		void publish_maps( );
		void publish( );

		Config&      m_config;
		source_t     m_source{ };
		changed_fn_t m_changed{ };
		void*        m_changed_context{ };
		Ui*          m_ui{ };
		ui_model_t   m_model{ invalid_model };

		// the row's list as last read, then the draft.
		std::vector< exception_t > m_exceptions;

		static constexpr std::size_t bit_count{ sizeof( condition_names ) / sizeof( condition_names[ 0 ] ) };

		// the bits in condition_names' order, group by group; a group shows none while no line is picked.
		std::array< place_bit_t, bit_count > m_bits{ };
		std::array< std::size_t, 3 >         m_group_sizes{ };
		std::array< std::size_t, 3 >         m_group_shown{ };

		std::array< place_line_t, max_exceptions + 1 > m_lines{ };
		std::size_t                                    m_line_count{ };

		// the maps: all there are, made on the first search, and the ones the search shows (a fixed size, so
		// the UI's pointer stays).
		std::vector< map_t >       m_map_list;
		std::vector< place_map_t > m_maps;
		std::size_t                m_map_count{ };

		// bound scalars.
		bool         m_shown{ };
		std::int32_t m_owner{ -1 };
		std::int32_t m_selected{ -1 };
		std::int32_t m_type{ };
		bool         m_full{ };
		bool         m_any_map{ true };
		bool         m_choosing{ };
		char         m_own[ 32 ]{ };
		char         m_map_text[ 160 ]{ };
		char         m_map_query[ 64 ]{ };
		char         m_note[ 96 ]{ };
	};
}
