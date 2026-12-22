#include "place_editor.h"

#include "game_maps.h"
#include "elements/number_steps.h"
#include "screen_input.h"
#include "settings_model.h"
#include "text.h"

#include <algorithm>
#include <iterator>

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

		PlaceEditor& editor_of( void* context ) {
			return *static_cast< PlaceEditor* >( context );
		}

		bool index_argument( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		// the group a bit is in: who plays, which colour, which kind of game.
		std::int32_t group_of( condition_t bit ) noexcept {
			return ( bit & only_in::players ) ? 0 : ( bit & only_in::colours ) ? 1 : 2;
		}

		// "Chapter 1: The Courtesy Call", "Course 1: Team Building", as the
		// Full game screen names them, so the search finds a chapter's maps.
		std::string chapter_of( const cm_map_t& map ) {
			const bool coop = map.m_mode == cm_mode_t::coop;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == map.m_mode && chapter.m_number == map.m_chapter )
					return std::string{ coop ? "Course " : "Chapter " } + std::to_string( chapter.m_number ) + ": " +
					       chapter.m_name;
			}

			return coop ? "Coop" : "Single player";
		}

		bool same( const exception_t& a, const exception_t& b ) {
			return a.m_value == b.m_value && a.m_place.m_where == b.m_place.m_where &&
			       a.m_place.m_maps == b.m_place.m_maps;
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
	}

	PlaceEditor::PlaceEditor( Config& config ) : m_config( config ) {
		for( std::size_t index = 0; index < bit_count; ++index ) {
			place_bit_t& bit = m_bits[ index ];
			bit.m_index      = static_cast< std::int32_t >( index );
			bit.m_group      = group_of( condition_names[ index ].m_bit );
			copy_text( bit.m_label, condition_names[ index ].m_label );
			++m_group_sizes[ static_cast< std::size_t >( bit.m_group ) ];
		}
		m_maps.assign( game_map_count + 16, place_map_t{ } );
	}

	bool PlaceEditor::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		bool bound = ui.bind_toggle( model, "place_shown", &m_shown ) &&
		             ui.bind_integer( model, "place_owner", &m_owner ) &&
		             ui.bind_text( model, "place_own", m_own, sizeof( m_own ) ) &&
		             ui.bind_integer( model, "place_type", &m_type ) &&
		             ui.bind_list( model, "place_lines", line_fields, std::size( line_fields ), m_lines.data( ),
		                           sizeof( place_line_t ), &m_line_count ) &&
		             ui.bind_toggle( model, "place_full", &m_full ) &&
		             ui.bind_list( model, "place_players", bit_fields, std::size( bit_fields ), m_bits.data( ),
		                           sizeof( place_bit_t ), &m_group_shown[ 0 ] ) &&
		             ui.bind_list( model, "place_colours", bit_fields, std::size( bit_fields ),
		                           m_bits.data( ) + m_group_sizes[ 0 ], sizeof( place_bit_t ), &m_group_shown[ 1 ] ) &&
		             ui.bind_list( model, "place_modes", bit_fields, std::size( bit_fields ),
		                           m_bits.data( ) + m_group_sizes[ 0 ] + m_group_sizes[ 1 ], sizeof( place_bit_t ),
		                           &m_group_shown[ 2 ] ) &&
		             ui.bind_text( model, "place_map_text", m_map_text, sizeof( m_map_text ) ) &&
		             ui.bind_toggle( model, "place_any_map", &m_any_map ) &&
		             ui.bind_toggle( model, "place_choosing", &m_choosing ) &&
		             ui.bind_text( model, "place_map_query", m_map_query, sizeof( m_map_query ) ) &&
		             ui.bind_list( model, "place_maps", map_fields, std::size( map_fields ), m_maps.data( ),
		                           sizeof( place_map_t ), &m_map_count ) &&
		             ui.bind_text( model, "place_note", m_note, sizeof( m_note ) );

		const auto event = [ this, &ui, model, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		event( "place_pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t line{ };
			if( index_argument( arguments, count, line ) )
				editor_of( context ).pick( line );
		} );
		event( "place_add", []( void* context, const char* const*, std::size_t ) { editor_of( context ).add( ); } );
		event( "place_bit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( index_argument( arguments, count, index ) )
				editor_of( context ).flip( index );
		} );
		event( "place_maps_open",
		       []( void* context, const char* const*, std::size_t ) { editor_of( context ).open_maps( ); } );
		event( "place_maps_close",
		       []( void* context, const char* const*, std::size_t ) { editor_of( context ).close_maps( ); } );
		event( "place_maps_search", []( void* context, const char* const* arguments, std::size_t count ) {
			editor_of( context ).search_maps( text_argument( arguments, count ) );
		} );
		event( "place_map_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( index_argument( arguments, count, index ) )
				editor_of( context ).toggle_map( index );
		} );
		event( "place_any", []( void* context, const char* const*, std::size_t ) { editor_of( context ).any_map( ); } );
		event( "place_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t line{ };
			if( index_argument( arguments, count, line ) )
				editor_of( context ).toggle_value( line );
		} );
		event( "place_step", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t line{ };
			if( index_argument( arguments, count, line ) )
				editor_of( context ).step_value( line, argument_steps( arguments, count, 1 ) );
		} );
		event( "place_set", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t line{ };
			if( index_argument( arguments, count, line ) )
				editor_of( context ).set_value( line, text_argument( arguments, count, 1 ) );
		} );
		event( "place_move", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t  line{ };
			std::int32_t places{ };
			if( index_argument( arguments, count, line ) && argument_number( arguments, count, places, 1 ) )
				editor_of( context ).move( line, places );
		} );
		event( "place_remove", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t line{ };
			if( index_argument( arguments, count, line ) )
				editor_of( context ).remove( line );
		} );
		event( "place_close", []( void* context, const char* const*, std::size_t ) { editor_of( context ).close( ); } );

		return bound;
	}

	const setting_info_t* PlaceEditor::info( ) const {
		return m_owner >= 0 ? m_config.info( static_cast< setting_id_t >( m_owner ) ) : nullptr;
	}

	std::vector< exception_t > PlaceEditor::stored( ) const {
		return m_source.m_places && m_owner >= 0
		           ? m_source.m_places( m_source.m_context, static_cast< setting_id_t >( m_owner ) )
		           : std::vector< exception_t >{ };
	}

	exception_t* PlaceEditor::line_of( std::size_t line ) noexcept {
		return m_shown && line < m_exceptions.size( ) ? &m_exceptions[ line ] : nullptr;
	}

	bool PlaceEditor::open( setting_id_t setting, std::int32_t index ) {
		const setting_info_t* row = m_config.info( setting );
		if( !row ||
		    ( row->m_type != setting_type_t::toggle && row->m_type != setting_type_t::integer &&
		      row->m_type != setting_type_t::decimal ) ||
		    !m_source.m_places )
			return false;

		const std::vector< exception_t > exceptions = m_source.m_places( m_source.m_context, setting );
		if( index >= static_cast< std::int32_t >( exceptions.size( ) ) )
			return false;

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

		// a list changed elsewhere (a key, the console) comes in as it is
		// now; the places being made here stay while it is the same.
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

	void PlaceEditor::edit( std::size_t line, const exception_t& edited ) {
		if( line >= m_exceptions.size( ) || !m_source.m_set_places )
			return;

		// the list the row keeps is every line that names a place, in
		// order; a line that names nothing yet waits here.
		m_exceptions[ line ] = edited;
		const auto setting   = static_cast< setting_id_t >( m_owner );
		m_source.m_set_places( m_source.m_context, setting, named( m_exceptions ) );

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

		// a new place starts where the row's value would change: a switch
		// the other way, a number at its own value to step from.
		const double now = m_config.saved( static_cast< setting_id_t >( m_owner ) );
		exception_t  fresh;
		fresh.m_value = row->m_type == setting_type_t::toggle ? ( now != 0.0 ? 0.0 : 1.0 ) : now;
		m_exceptions.push_back( fresh );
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
		if( !exception || !row || m_type == 0 || steps == 0.0 )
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
		if( exception && row && m_type != 0 && SettingsModel::typed( *row, text, value ) ) {
			exception_t edited = *exception;
			edited.m_value     = value;
			edit( line, edited );
		}
		publish( );
	}

	void PlaceEditor::move( std::size_t line, std::int32_t places ) {
		const std::int64_t to = static_cast< std::int64_t >( line ) + places;
		if( !line_of( line ) || places == 0 || to < 0 || to >= static_cast< std::int64_t >( m_exceptions.size( ) ) ||
		    !m_source.m_set_places )
			return;

		// the first that holds wins (after those that name maps).
		const exception_t moved = m_exceptions[ line ];
		m_exceptions.erase( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( line ) );
		m_exceptions.insert( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( to ), moved );
		if( m_selected == static_cast< std::int32_t >( line ) )
			m_selected = static_cast< std::int32_t >( to );
		else if( m_selected == static_cast< std::int32_t >( to ) )
			m_selected = static_cast< std::int32_t >( line );
		m_source.m_set_places( m_source.m_context, static_cast< setting_id_t >( m_owner ), named( m_exceptions ) );
		publish( );
	}

	void PlaceEditor::remove( std::size_t line ) {
		if( !line_of( line ) || !m_source.m_set_places )
			return;

		m_exceptions.erase( m_exceptions.begin( ) + static_cast< std::ptrdiff_t >( line ) );
		if( m_selected == static_cast< std::int32_t >( line ) ) {
			m_selected = -1;
			m_choosing = false;
		} else if( m_selected > static_cast< std::int32_t >( line ) ) {
			--m_selected;
		}
		m_source.m_set_places( m_source.m_context, static_cast< setting_id_t >( m_owner ), named( m_exceptions ) );
		publish( );
	}

	void PlaceEditor::flip( std::size_t bit ) {
		exception_t* exception = m_selected >= 0 ? line_of( static_cast< std::size_t >( m_selected ) ) : nullptr;
		if( !exception || bit >= std::size( condition_names ) )
			return;

		exception_t edited = *exception;
		edited.m_place.m_where ^= condition_names[ bit ].m_bit;
		edit( static_cast< std::size_t >( m_selected ), edited );
		publish( );
	}

	void PlaceEditor::open_maps( ) {
		if( m_selected < 0 || !line_of( static_cast< std::size_t >( m_selected ) ) )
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
		exception_t* exception = m_selected >= 0 ? line_of( static_cast< std::size_t >( m_selected ) ) : nullptr;
		if( !exception || !m_choosing || index >= m_map_list.size( ) )
			return;

		exception_t                 edited = *exception;
		std::vector< std::string >& maps   = edited.m_place.m_maps;
		const std::string&          file   = m_map_list[ index ].m_file;
		const auto                  at     = std::find_if( maps.begin( ), maps.end( ), [ & ]( const std::string& map ) {
            return equal_without_case( map, file.c_str( ) );
        } );
		if( at != maps.end( ) )
			maps.erase( at );
		else
			maps.push_back( file );
		edit( static_cast< std::size_t >( m_selected ), edited );
		publish( );
	}

	void PlaceEditor::any_map( ) {
		exception_t* exception = m_selected >= 0 ? line_of( static_cast< std::size_t >( m_selected ) ) : nullptr;
		if( !exception || exception->m_place.m_maps.empty( ) )
			return;

		exception_t edited = *exception;
		edited.m_place.m_maps.clear( );
		edit( static_cast< std::size_t >( m_selected ), edited );
		publish( );
	}

	void PlaceEditor::publish_maps( ) {
		m_map_count                  = 0;
		const exception_t* exception = m_selected >= 0 &&
		                                       static_cast< std::size_t >( m_selected ) < m_exceptions.size( )
		                                   ? &m_exceptions[ static_cast< std::size_t >( m_selected ) ]
		                                   : nullptr;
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

		for( std::size_t index = 0; index < m_map_list.size( ) && m_map_count < m_maps.size( ); ++index ) {
			const map_t& map = m_map_list[ index ];
			if( !contains_without_case( map.m_name.c_str( ), m_map_query ) &&
			    !contains_without_case( map.m_file.c_str( ), m_map_query ) &&
			    !contains_without_case( map.m_where.c_str( ), m_map_query ) )
				continue;

			place_map_t& row = m_maps[ m_map_count++ ];
			row              = { };
			row.m_index      = static_cast< std::int32_t >( index );
			row.m_checked    = std::any_of(
                exception->m_place.m_maps.begin( ), exception->m_place.m_maps.end( ),
                [ & ]( const std::string& file ) { return equal_without_case( file, map.m_file.c_str( ) ); } );
			copy_text( row.m_name, map.m_name );
			copy_text( row.m_where, map.m_where );
		}
	}

	void PlaceEditor::publish( ) {
		const setting_info_t* row = m_shown ? info( ) : nullptr;
		m_line_count              = 0;
		m_group_shown             = { };
		if( row ) {
			m_type = row->m_type == setting_type_t::toggle ? 0 : row->m_type == setting_type_t::integer ? 1 : 2;
			copy_text( m_own,
			           SettingsModel::value_text( *row, m_config.saved( static_cast< setting_id_t >( m_owner ) ) ) );
			m_full = m_exceptions.size( ) >= max_exceptions;

			for( std::size_t index = 0; index < m_exceptions.size( ) && index < m_lines.size( ); ++index ) {
				const exception_t& exception = m_exceptions[ index ];
				place_line_t&      line      = m_lines[ m_line_count++ ];
				line                         = { };
				line.m_index                 = static_cast< std::int32_t >( index );
				line.m_selected              = m_selected == line.m_index;
				line.m_draft                 = exception.m_place.empty( );
				line.m_on                    = exception.m_value != 0.0;
				line.m_at_minimum            = exception.m_value <= row->m_minimum;
				line.m_at_maximum            = exception.m_value >= row->m_maximum;
				line.m_first                 = index == 0;
				line.m_last                  = index + 1 == m_exceptions.size( );
				copy_text( line.m_place,
				           line.m_draft ? std::string{ "New place" } : place_label( exception.m_place, false ) );
				copy_text( line.m_value, SettingsModel::value_text( *row, exception.m_value ) );
			}

			// the picked line's place.
			const exception_t* picked = m_selected >= 0 &&
			                                    static_cast< std::size_t >( m_selected ) < m_exceptions.size( )
			                                ? &m_exceptions[ static_cast< std::size_t >( m_selected ) ]
			                                : nullptr;
			if( picked ) {
				const place_t& place = picked->m_place;
				m_group_shown        = m_group_sizes;
				for( std::size_t index = 0; index < bit_count; ++index )
					m_bits[ index ].m_on = ( place.m_where & condition_names[ index ].m_bit ) != 0;

				m_any_map = place.m_maps.empty( );
				std::string maps;
				for( std::size_t index = 0; index < place.m_maps.size( ) && index < named_maps; ++index )
					maps += ( index ? ", " : "" ) + map_label( place.m_maps[ index ] );
				if( place.m_maps.size( ) > named_maps )
					maps += " and " + std::to_string( place.m_maps.size( ) - named_maps ) + " more";
				copy_text( m_map_text, m_any_map ? std::string{ "Any map" } : maps );
				copy_text( m_note, place.empty( ) ? "Pick where, or which maps, for this value." : "" );
			}
		}
		publish_maps( );
		if( m_changed )
			m_changed( m_changed_context );

		if( !m_ui || m_model == invalid_model )
			return;

		for( const char* name : { "place_shown", "place_owner", "place_own", "place_type", "place_lines", "place_full",
		                          "place_players", "place_colours", "place_modes", "place_map_text", "place_any_map",
		                          "place_choosing", "place_map_query", "place_maps", "place_note" } )
			m_ui->dirty( m_model, name );
	}
}
