#include "place_editor.h"

#include "game_maps.h"
#include "elements/number_steps.h"
#include "screen_input.h"
#include "settings_model.h"
#include "text.h"

#include <algorithm>
#include <iterator>

// a row's values by place, edited in the list under it.
namespace p2sr::settings {
	namespace {
		// the maps the editor names before it counts the rest.
		constexpr std::size_t named_maps{ 3 };

		const ui_field_t bit_fields[]{
		    { "index", ui_value_t::integer, offsetof( place_bit_t, m_index ), 0 },
		    { "group", ui_value_t::integer, offsetof( place_bit_t, m_group ), 0 },
		    { "on", ui_value_t::toggle, offsetof( place_bit_t, m_on ), 0 },
		    { "label", ui_value_t::text, offsetof( place_bit_t, m_label ), sizeof( place_bit_t::m_label ) },
		};

		const ui_field_t map_fields[]{
		    { "index", ui_value_t::integer, offsetof( place_map_t, m_index ), 0 },
		    { "checked", ui_value_t::toggle, offsetof( place_map_t, m_checked ), 0 },
		    { "name", ui_value_t::text, offsetof( place_map_t, m_name ), sizeof( place_map_t::m_name ) },
		    { "where", ui_value_t::text, offsetof( place_map_t, m_where ), sizeof( place_map_t::m_where ) },
		};

		const ui_field_t line_fields[]{
		    { "index", ui_value_t::integer, offsetof( place_line_t, m_index ), 0 },
		    { "selected", ui_value_t::toggle, offsetof( place_line_t, m_selected ), 0 },
		    { "draft", ui_value_t::toggle, offsetof( place_line_t, m_draft ), 0 },
		    { "on", ui_value_t::toggle, offsetof( place_line_t, m_on ), 0 },
		    { "at_minimum", ui_value_t::toggle, offsetof( place_line_t, m_at_minimum ), 0 },
		    { "at_maximum", ui_value_t::toggle, offsetof( place_line_t, m_at_maximum ), 0 },
		    { "first", ui_value_t::toggle, offsetof( place_line_t, m_first ), 0 },
		    { "last", ui_value_t::toggle, offsetof( place_line_t, m_last ), 0 },
		    { "place", ui_value_t::text, offsetof( place_line_t, m_place ), sizeof( place_line_t::m_place ) },
		    { "value", ui_value_t::text, offsetof( place_line_t, m_value ), sizeof( place_line_t::m_value ) },
		};

		// every value the model binds.
		constexpr const char* bound_names[]{
		    "place_shown",   "place_owner",    "place_own",       "place_type",  "place_lines",
		    "place_full",    "place_players",  "place_colours",   "place_modes", "place_map_text",
		    "place_any_map", "place_choosing", "place_map_query", "place_maps",  "place_note",
		};

		// a value's control: a switch, a whole number's or a decimal's.
		std::int32_t control_of( setting_type_t type ) noexcept {
			if( type == setting_type_t::toggle )
				return 0;

			return type == setting_type_t::integer ? 1 : 2;
		}

		// the group a bit is in: who plays, which colour, which kind of game.
		std::int32_t group_of( condition_t bit ) noexcept {
			if( bit & only_in::players )
				return 0;

			return ( bit & only_in::colours ) ? 1 : 2;
		}

		// "Chapter 1: The Courtesy Call", "Course 1: Team Building", as the Full game screen names them, so
		// the search finds a chapter's maps.
		std::string chapter_of( const cm_map_t& map ) {
			const bool coop = map.m_mode == cm_mode_t::coop;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode != map.m_mode || chapter.m_number != map.m_chapter )
					continue;

				const std::string number = std::to_string( chapter.m_number );
				return ( coop ? "Course " : "Chapter " ) + number + ": " + chapter.m_name;
			}

			return coop ? "Coop" : "Single player";
		}

		bool same( const exception_t& a, const exception_t& b ) {
			const place_t& first  = a.m_place;
			const place_t& second = b.m_place;

			return a.m_value == b.m_value && first.m_where == second.m_where && first.m_maps == second.m_maps;
		}

		// the places that name something: what the row's list keeps.
		std::vector< exception_t > named( const std::vector< exception_t >& exceptions ) {
			std::vector< exception_t > kept;
			for( const exception_t& exception : exceptions ) {
				if( !exception.m_place.empty( ) )
					kept.push_back( exception );
			}

			return kept;
		}

		bool official( const std::string& file ) noexcept {
			const cm_map_t* maps = game_maps( );
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( equal_without_case( file, maps[ index ].m_file ) )
					return true;
			}

			return false;
		}

		bool names_map( const std::vector< std::string >& maps, const std::string& file ) noexcept {
			const auto same_file = [ &file ]( const std::string& map ) {
				return equal_without_case( map, file.c_str( ) );
			};
			return std::any_of( maps.begin( ), maps.end( ), same_file );
		}
	}

	PlaceEditor::PlaceEditor( Config& config ) : m_config( config ) {
		for( std::size_t index = 0; index < bit_count; ++index ) {
			place_bit_t& bit = m_bits[ index ];
			bit.m_index      = static_cast< std::int32_t >( index );
			bit.m_group      = group_of( condition_names[ index ].m_bit );
			copy_text( bit.m_label, condition_names[ index ].m_label );
			++m_group_sizes[ static_cast< std::size_t >( bit.m_group ) ];
		}

		// room for every official map and some a place names.
		m_maps.assign( game_map_count + 16, place_map_t{ } );
	}

	bool PlaceEditor::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		model_binder_t bind{ ui, model, this };

		// the row and its list.
		bind.value( "place_shown", m_shown );
		bind.value( "place_owner", m_owner );
		bind.value( "place_own", m_own );
		bind.value( "place_type", m_type );
		bind.list( "place_lines", line_fields, m_lines.data( ), m_line_count );
		bind.value( "place_full", m_full );

		// the picked line's place.
		place_bit_t* const colours = m_bits.data( ) + m_group_sizes[ 0 ];
		bind.list( "place_players", bit_fields, m_bits.data( ), m_group_shown[ 0 ] );
		bind.list( "place_colours", bit_fields, colours, m_group_shown[ 1 ] );
		bind.list( "place_modes", bit_fields, colours + m_group_sizes[ 1 ], m_group_shown[ 2 ] );
		bind.value( "place_map_text", m_map_text );
		bind.value( "place_any_map", m_any_map );

		// the map search.
		bind.value( "place_choosing", m_choosing );
		bind.value( "place_map_query", m_map_query );
		bind.list( "place_maps", map_fields, m_maps.data( ), m_map_count );
		bind.value( "place_note", m_note );
		bind_events( bind );

		return bind.m_bound;
	}

	void PlaceEditor::bind_events( model_binder_t& bind ) {
		// the picked line's place.
		bind.event< &PlaceEditor::pick >( "place_pick" );
		bind.event< &PlaceEditor::add >( "place_add" );
		bind.event< &PlaceEditor::flip >( "place_bit" );
		bind.event< &PlaceEditor::open_maps >( "place_maps_open" );
		bind.event< &PlaceEditor::close_maps >( "place_maps_close" );
		bind.event< &PlaceEditor::search_maps >( "place_maps_search" );
		bind.event< &PlaceEditor::toggle_map >( "place_map_toggle" );
		bind.event< &PlaceEditor::any_map >( "place_any" );

		// the list's lines.
		bind.event< &PlaceEditor::toggle_value >( "place_toggle" );
		bind.event< &PlaceEditor::step_value >( "place_step" );
		bind.event< &PlaceEditor::set_value >( "place_set" );
		bind.event< &PlaceEditor::move >( "place_move" );
		bind.event< &PlaceEditor::remove >( "place_remove" );
		bind.event< &PlaceEditor::close >( "place_close" );
	}

	const setting_info_t* PlaceEditor::info( ) const {
		return m_owner >= 0 ? m_config.info( static_cast< setting_id_t >( m_owner ) ) : nullptr;
	}

	std::vector< exception_t > PlaceEditor::stored( ) const {
		if( !m_source.m_places || m_owner < 0 )
			return { };

		return m_source.m_places( m_source.m_context, static_cast< setting_id_t >( m_owner ) );
	}

	exception_t* PlaceEditor::line_of( std::size_t line ) noexcept {
		return m_shown && line < m_exceptions.size( ) ? &m_exceptions[ line ] : nullptr;
	}

	exception_t* PlaceEditor::picked_line( ) noexcept {
		return m_selected >= 0 ? line_of( static_cast< std::size_t >( m_selected ) ) : nullptr;
	}

	// -- opening and closing --

	bool PlaceEditor::open( setting_id_t setting, std::int32_t index ) {
		const setting_info_t* row = m_config.info( setting );
		if( !row || !m_source.m_places )
			return false;

		// a switch or a number?
		const bool number = row->m_type == setting_type_t::integer || row->m_type == setting_type_t::decimal;
		if( row->m_type != setting_type_t::toggle && !number )
			return false;

		const std::vector< exception_t > exceptions = m_source.m_places( m_source.m_context, setting );
		if( index >= static_cast< std::int32_t >( exceptions.size( ) ) )
			return false;

		// its list, with that place unfolded or a new one.
		m_owner          = static_cast< std::int32_t >( setting );
		m_exceptions     = exceptions;
		m_shown          = true;
		m_choosing       = false;
		m_map_query[ 0 ] = '\0';
		m_selected       = index;

		if( index < 0 )
			add( );

		publish( );
		return true;
	}

	void PlaceEditor::close( ) {
		if( !m_shown )
			return;

		m_shown    = false;
		m_choosing = false;
		m_owner    = -1;
		m_selected = -1;
		m_exceptions.clear( );
		publish( );
	}

	void PlaceEditor::refresh( ) {
		if( !m_shown )
			return;

		// a list changed elsewhere (a key, the console) comes in as it is now; the places being made here
		// stay while it is the same.
		const std::vector< exception_t > now       = stored( );
		const std::vector< exception_t > kept      = named( m_exceptions );
		const bool                       same_list = now.size( ) == kept.size( ) &&
		                       std::equal( now.begin( ), now.end( ), kept.begin( ), same );

		if( !same_list ) {
			m_exceptions = now;
			m_choosing   = false;
			if( m_selected >= static_cast< std::int32_t >( m_exceptions.size( ) ) )
				m_selected = -1;
		}

		publish( );
	}

	// -- the list --

	// the list the row keeps is every line that names a place, in order; a line that names nothing yet
	// waits here.
	void PlaceEditor::store( ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		m_source.m_set_places( m_source.m_context, setting, named( m_exceptions ) );
	}

	void PlaceEditor::edit( std::size_t line, const exception_t& edited ) {
		if( line >= m_exceptions.size( ) || !m_source.m_set_places )
			return;

		m_exceptions[ line ] = edited;
		store( );

		// the values as the row stored them (in range, whole).
		const std::vector< exception_t > now = stored( );
		std::size_t                      at  = 0;

		for( exception_t& exception : m_exceptions ) {
			if( !exception.m_place.empty( ) && at < now.size( ) )
				exception.m_value = now[ at++ ].m_value;
		}
	}

	void PlaceEditor::pick( std::size_t line ) {
		if( !line_of( line ) )
			return;

		// picked again: its place folds away.
		m_selected = m_selected == static_cast< std::int32_t >( line ) ? -1 : static_cast< std::int32_t >( line );
		m_choosing = false;
		publish( );
	}

	void PlaceEditor::add( ) {
		const setting_info_t* row = m_shown ? info( ) : nullptr;
		if( !row || m_exceptions.size( ) >= max_exceptions )
			return;

		// a new place starts where the row's value would change: a switch the other way, a number at its
		// own value to step from.
		double value = m_config.saved( static_cast< setting_id_t >( m_owner ) );
		if( row->m_type == setting_type_t::toggle )
			value = value != 0.0 ? 0.0 : 1.0;
		exception_t fresh;
		fresh.m_value = value;
		m_exceptions.push_back( fresh );

		// it is the picked one.
		m_selected = static_cast< std::int32_t >( m_exceptions.size( ) - 1 );
		m_choosing = false;
		publish( );
	}

	void PlaceEditor::toggle_value( std::size_t line ) {
		exception_t* exception = line_of( line );
		if( !exception || m_type != 0 )
			return;

		exception_t edited = *exception;
		edited.m_value     = edited.m_value != 0.0 ? 0.0 : 1.0;
		edit( line, edited );
		publish( );
	}

	void PlaceEditor::step_value( std::size_t line, double steps ) {
		exception_t*          exception = line_of( line );
		const setting_info_t* row       = info( );
		if( !exception || !row || m_type == 0 )
			return;
		if( steps == 0.0 )
			return;

		exception_t edited = *exception;
		edited.m_value     = SettingsModel::stepped( *row, edited.m_value, steps );
		edit( line, edited );
		publish( );
	}

	void PlaceEditor::set_value( std::size_t line, const char* text ) {
		exception_t*          exception = line_of( line );
		const setting_info_t* row       = info( );
		double                value{ };

		// text that is no number changes nothing: the field shows the value again.
		const bool number = exception && row && m_type != 0;
		if( number && SettingsModel::typed( *row, text, value ) ) {
			exception_t edited = *exception;
			edited.m_value     = value;
			edit( line, edited );
		}

		publish( );
	}

	void PlaceEditor::move( std::size_t line, std::int32_t places ) {
		if( !line_of( line ) || places == 0 || !m_source.m_set_places )
			return;

		const std::int64_t to = static_cast< std::int64_t >( line ) + places;
		if( to < 0 || to >= static_cast< std::int64_t >( m_exceptions.size( ) ) )
			return;

		// the first that holds wins (after those that name maps).
		const exception_t moved = m_exceptions[ line ];
		m_exceptions.erase( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( line ) );
		m_exceptions.insert( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( to ), moved );

		// the picked line stays picked.
		if( m_selected == static_cast< std::int32_t >( line ) )
			m_selected = static_cast< std::int32_t >( to );
		else if( m_selected == static_cast< std::int32_t >( to ) )
			m_selected = static_cast< std::int32_t >( line );

		store( );
		publish( );
	}

	void PlaceEditor::remove( std::size_t line ) {
		if( !line_of( line ) || !m_source.m_set_places )
			return;

		m_exceptions.erase( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( line ) );

		// the picked line stays picked, unless it was this one.
		if( m_selected == static_cast< std::int32_t >( line ) ) {
			m_selected = -1;
			m_choosing = false;
		}
		else if( m_selected > static_cast< std::int32_t >( line ) ) {
			--m_selected;
		}

		store( );
		publish( );
	}

	// -- the picked line's place --

	void PlaceEditor::edit_picked( const place_t& place ) {
		const auto  line   = static_cast< std::size_t >( m_selected );
		exception_t edited = m_exceptions[ line ];
		edited.m_place     = place;

		edit( line, edited );
		publish( );
	}

	void PlaceEditor::flip( std::size_t bit ) {
		const exception_t* exception = picked_line( );
		if( !exception || bit >= std::size( condition_names ) )
			return;

		place_t place = exception->m_place;
		place.m_where ^= condition_names[ bit ].m_bit;
		edit_picked( place );
	}

	void PlaceEditor::open_maps( ) {
		if( !picked_line( ) )
			return;

		m_choosing = true;
		publish( );
	}

	void PlaceEditor::close_maps( ) {
		if( !m_choosing )
			return;

		m_choosing = false;
		publish( );
	}

	void PlaceEditor::search_maps( const char* query ) {
		copy_text( m_map_query, query ? query : "" );
		publish( );
	}

	void PlaceEditor::toggle_map( std::size_t index ) {
		const exception_t* exception = picked_line( );
		if( !exception || !m_choosing || index >= m_map_list.size( ) )
			return;

		// off when the place names it, else on.
		place_t            place = exception->m_place;
		const std::string& file  = m_map_list[ index ].m_file;
		const auto same = [ &file ]( const std::string& map ) { return equal_without_case( map, file.c_str( ) ); };
		const auto at   = std::find_if( place.m_maps.begin( ), place.m_maps.end( ), same );
		if( at != place.m_maps.end( ) )
			place.m_maps.erase( at );
		else
			place.m_maps.push_back( file );

		edit_picked( place );
	}

	void PlaceEditor::any_map( ) {
		const exception_t* exception = picked_line( );
		if( !exception || exception->m_place.m_maps.empty( ) )
			return;

		place_t place = exception->m_place;
		place.m_maps.clear( );
		edit_picked( place );
	}

	// -- what shows --

	void PlaceEditor::publish_maps( ) {
		m_map_count = 0;

		const exception_t* exception = picked_line( );
		if( !m_choosing || !exception )
			return;

		// the official maps, then the ones the place names that aren't.
		m_map_list.clear( );
		const cm_map_t* maps = game_maps( );

		for( std::size_t index = 0; index < game_map_count; ++index )
			m_map_list.push_back( { maps[ index ].m_file, maps[ index ].m_name, chapter_of( maps[ index ] ) } );

		for( const std::string& file : exception->m_place.m_maps ) {
			if( !official( file ) )
				m_map_list.push_back( { file, file, "Not an official map" } );
		}

		// the ones the search finds, by name, file or chapter.
		for( std::size_t index = 0; index < m_map_list.size( ) && m_map_count < m_maps.size( ); ++index ) {
			const map_t& map   = m_map_list[ index ];
			const bool   found = contains_without_case( map.m_name.c_str( ), m_map_query ) ||
			                   contains_without_case( map.m_file.c_str( ), m_map_query ) ||
			                   contains_without_case( map.m_where.c_str( ), m_map_query );
			if( !found )
				continue;

			place_map_t& row = m_maps[ m_map_count++ ];
			row              = { };
			row.m_index      = static_cast< std::int32_t >( index );
			row.m_checked    = names_map( exception->m_place.m_maps, map.m_file );
			copy_text( row.m_name, map.m_name );
			copy_text( row.m_where, map.m_where );
		}
	}

	void PlaceEditor::show_lines( const setting_info_t& row ) {
		for( std::size_t index = 0; index < m_exceptions.size( ) && index < m_lines.size( ); ++index ) {
			const exception_t& exception = m_exceptions[ index ];
			place_line_t&      line      = m_lines[ m_line_count++ ];
			line                         = { };

			// where it is in the list.
			line.m_index    = static_cast< std::int32_t >( index );
			line.m_selected = m_selected == line.m_index;
			line.m_first    = index == 0;
			line.m_last     = index + 1 == m_exceptions.size( );

			// its place and its value.
			line.m_draft      = exception.m_place.empty( );
			line.m_on         = exception.m_value != 0.0;
			line.m_at_minimum = exception.m_value <= row.m_minimum;
			line.m_at_maximum = exception.m_value >= row.m_maximum;
			copy_text( line.m_place, line.m_draft ? std::string{ "New place" } : place_label( exception.m_place ) );
			copy_text( line.m_value, SettingsModel::value_text( row, exception.m_value ) );
		}
	}

	void PlaceEditor::show_picked( const place_t& place ) {
		// where.
		m_group_shown = m_group_sizes;
		for( std::size_t index = 0; index < bit_count; ++index )
			m_bits[ index ].m_on = ( place.m_where & condition_names[ index ].m_bit ) != 0;

		// which maps: the first few by name.
		std::string maps;
		for( std::size_t index = 0; index < place.m_maps.size( ) && index < named_maps; ++index )
			maps += ( index ? ", " : "" ) + map_label( place.m_maps[ index ] );

		if( place.m_maps.size( ) > named_maps )
			maps += " and " + std::to_string( place.m_maps.size( ) - named_maps ) + " more";

		m_any_map = place.m_maps.empty( );
		copy_text( m_map_text, m_any_map ? std::string{ "Any map" } : maps );
		copy_text( m_note, place.empty( ) ? "Pick where, or which maps, for this value." : "" );
	}

	void PlaceEditor::publish( ) {
		const setting_info_t* row = m_shown ? info( ) : nullptr;
		m_line_count              = 0;
		m_group_shown             = { };

		// its own value, the exceptions, and the picked one's place.
		if( row ) {
			const double own = m_config.saved( static_cast< setting_id_t >( m_owner ) );
			copy_text( m_own, SettingsModel::value_text( *row, own ) );
			m_type = control_of( row->m_type );
			m_full = m_exceptions.size( ) >= max_exceptions;
			show_lines( *row );

			if( const exception_t* picked = picked_line( ) )
				show_picked( picked->m_place );
		}

		publish_maps( );

		// the row's owner and the document.
		if( m_changed )
			m_changed( m_changed_context );

		if( !m_ui || m_model == invalid_model )
			return;

		for( const char* name : bound_names )
			m_ui->dirty( m_model, name );
	}
}
