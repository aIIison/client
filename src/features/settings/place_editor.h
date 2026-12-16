#pragma once

#include "config.h"
#include "row_places.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the editor of one of a Settings row's values by place (#1269), opened from
// the row's menu (row_menu.h: a place, or Add a place). It grows down from
// the page's top bar over the list, as the bar for a number's key does
// (value_bind.h): where (the "Only in" bits in their three groups: who plays,
// which colour, which kind of game), which maps (Choose maps opens a search
// over the official maps, each with a tick; Any map clears them), and the
// value, with the row's own control (a switch, or - and + around a number
// field, stepped and kept in range as the row is) and its own formatting.
// Every edit goes into the row's list at once: a new place is added once it
// names something, and taken out again if it names nothing. Move up puts it
// before the one above (the first that holds wins, after those with maps);
// Remove takes it out. The template p2sr-place-editor
// (theme/place_editor.rml) shows it; bound into the settings model:
//   place_shown, place_owner, place_label, place_players, place_colours,
//   place_modes (the bits of each group), place_map_text,
//   place_any_map, place_choosing, place_map_query, place_maps, place_type
//   (0 switch, 1 whole number, 2 decimal), place_on, place_value,
//   place_range, place_at_minimum, place_at_maximum, place_first,
//   place_listed, place_note,
//   place_bit( index ), place_maps_open( ), place_maps_close( ),
//   place_maps_search( text ), place_map_toggle( index ), place_any( ),
//   place_toggle( ), place_step( direction, shift, alt ), place_set( text ),
//   place_up( ), place_remove( ), place_close( )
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

	class PlaceEditor {
	public:
		// the rows behind it (FeatureSettings::places, set_places).
		struct source_t {
			std::vector< exception_t > ( *m_places )( void* context, setting_id_t setting ){ };
			bool ( *m_set_places )( void* context, setting_id_t setting, const std::vector< exception_t >& exceptions ){ };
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

		// opens a row's exception at index, or a new one (-1); false for a
		// row that is no switch or number, or an index past its list.
		bool open( setting_id_t setting, std::int32_t index );
		void close( );

		// the editor's controls.
		void flip( std::size_t bit );
		void open_maps( );
		void close_maps( );
		void search_maps( const char* query );
		void toggle_map( std::size_t index );
		void any_map( );
		void toggle_value( );
		void step_value( double steps );
		void set_value( const char* text );
		void move_up( );
		void remove( );

		bool showing( ) const noexcept {
			return m_shown;
		}

		// the row being edited; -1 for none.
		std::int32_t owner( ) const noexcept {
			return m_owner;
		}

		// the place and value being edited, and where they are in the row's
		// list (-1 while the place names nothing).
		const exception_t& edited( ) const noexcept {
			return m_edited;
		}
		std::int32_t index( ) const noexcept {
			return m_index;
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

		void commit( );  // the edited place into the row's list
		void publish( );
		void publish_maps( );

		Config&      m_config;
		source_t     m_source{ };
		Ui*          m_ui{ };
		ui_model_t   m_model{ invalid_model };
		exception_t  m_edited;
		std::int32_t m_index{ -1 };

		static constexpr std::size_t         bit_count{ sizeof( condition_names ) / sizeof( condition_names[ 0 ] ) };
		std::array< place_bit_t, bit_count > m_bits{ };         // in condition_names' order, group by group
		std::array< std::size_t, 3 >         m_group_sizes{ };  // each group's bits, for its list
		std::vector< map_t >                 m_map_list;        // made on the first search
		std::vector< place_map_t >           m_maps;            // fixed size, so the UI's pointer stays
		std::size_t                          m_map_count{ };

		// bound scalars.
		bool         m_shown{ };
		std::int32_t m_owner{ -1 };
		bool         m_any_map{ true };
		bool         m_choosing{ };
		std::int32_t m_type{ };
		bool         m_on{ };
		bool         m_at_minimum{ };
		bool         m_at_maximum{ };
		bool         m_first{ true };
		bool         m_listed{ };
		char         m_label[ 64 ]{ };
		char         m_map_text[ 160 ]{ };
		char         m_map_query[ 64 ]{ };
		char         m_value[ 32 ]{ };
		char         m_range[ 48 ]{ };
		char         m_note[ 96 ]{ };
	};
}
