#include "place_editor.h"

#include "game_maps.h"
#include "number_steps.h"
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
			return ( bit & only_in::players ) ? 0 : ( bit & only_in::colours ) ? 1
			                                                                   : 2;
		}

		// "Chapter 1: The Courtesy Call", "Course 1: Team Building", as the
		// Fullgame screen names them, so the search finds a chapter's maps.
		std::string chapter_of( const cm_map_t& map ) {
			const bool coop = map.m_mode == cm_mode_t::coop;
			for( const cm_chapter_t& chapter : cm_chapters ) {
				if( chapter.m_mode == map.m_mode && chapter.m_number == map.m_chapter )
					return std::string{ coop ? "Course " : "Chapter " } + std::to_string( chapter.m_number ) + ": " + chapter.m_name;
			}

			return coop ? "Coop" : "Single player";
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

	PlaceEditor::PlaceEditor( Config& config )
	    : m_config( config ) {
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

		bool bound = ui.bind_toggle( model, "place_shown", &m_shown ) && ui.bind_integer( model, "place_owner", &m_owner ) &&
		             ui.bind_text( model, "place_label", m_label, sizeof( m_label ) ) &&
		             ui.bind_list( model, "place_players", bit_fields, std::size( bit_fields ), m_bits.data( ), sizeof( place_bit_t ), &m_group_sizes[ 0 ] ) &&
		             ui.bind_list( model, "place_colours", bit_fields, std::size( bit_fields ), m_bits.data( ) + m_group_sizes[ 0 ], sizeof( place_bit_t ), &m_group_sizes[ 1 ] ) &&
		             ui.bind_list( model, "place_modes", bit_fields, std::size( bit_fields ), m_bits.data( ) + m_group_sizes[ 0 ] + m_group_sizes[ 1 ], sizeof( place_bit_t ), &m_group_sizes[ 2 ] ) &&
		             ui.bind_text( model, "place_map_text", m_map_text, sizeof( m_map_text ) ) && ui.bind_toggle( model, "place_any_map", &m_any_map ) &&
		             ui.bind_toggle( model, "place_choosing", &m_choosing ) && ui.bind_text( model, "place_map_query", m_map_query, sizeof( m_map_query ) ) &&
		             ui.bind_list( model, "place_maps", map_fields, std::size( map_fields ), m_maps.data( ), sizeof( place_map_t ), &m_map_count ) &&
		             ui.bind_integer( model, "place_type", &m_type ) && ui.bind_toggle( model, "place_on", &m_on ) && ui.bind_text( model, "place_value", m_value, sizeof( m_value ) ) &&
		             ui.bind_text( model, "place_range", m_range, sizeof( m_range ) ) && ui.bind_toggle( model, "place_at_minimum", &m_at_minimum ) &&
		             ui.bind_toggle( model, "place_at_maximum", &m_at_maximum ) && ui.bind_toggle( model, "place_first", &m_first ) &&
		             ui.bind_toggle( model, "place_listed", &m_listed ) && ui.bind_text( model, "place_note", m_note, sizeof( m_note ) );

		const auto event = [ this, &ui, model, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		event( "place_bit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( index_argument( arguments, count, index ) )
				editor_of( context ).flip( index );
		} );
		event( "place_maps_open", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).open_maps( );
		} );
		event( "place_maps_close", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).close_maps( );
		} );
		event( "place_maps_search", []( void* context, const char* const* arguments, std::size_t count ) {
			editor_of( context ).search_maps( text_argument( arguments, count ) );
		} );
		event( "place_map_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( index_argument( arguments, count, index ) )
				editor_of( context ).toggle_map( index );
		} );
		event( "place_any", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).any_map( );
		} );
		event( "place_toggle", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).toggle_value( );
		} );
		event( "place_step", []( void* context, const char* const* arguments, std::size_t count ) {
			editor_of( context ).step_value( argument_steps( arguments, count, 0 ) );
		} );
		event( "place_set", []( void* context, const char* const* arguments, std::size_t count ) {
			editor_of( context ).set_value( text_argument( arguments, count ) );
		} );
		event( "place_up", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).move_up( );
		} );
		event( "place_remove", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).remove( );
		} );
		event( "place_close", []( void* context, const char* const*, std::size_t ) {
			editor_of( context ).close( );
		} );

		return bound;
	}

	bool PlaceEditor::open( setting_id_t setting, std::int32_t index ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || ( info->m_type != setting_type_t::toggle && info->m_type != setting_type_t::integer && info->m_type != setting_type_t::decimal ) || !m_source.m_places )
			return false;

		const std::vector< exception_t > exceptions = m_source.m_places( m_source.m_context, setting );
		if( index >= static_cast< std::int32_t >( exceptions.size( ) ) )
			return false;

		// a new place starts where the row's value would change: a switch
		// the other way, a number at its own value to step from.
		m_owner = static_cast< std::int32_t >( setting );
		m_index = index;
		if( index >= 0 ) {
			m_edited = exceptions[ static_cast< std::size_t >( index ) ];
		} else {
			const double now = m_config.saved( setting );
			m_edited         = { };
			m_edited.m_value = info->m_type == setting_type_t::toggle ? ( now != 0.0 ? 0.0 : 1.0 ) : now;
		}
		m_shown          = true;
		m_choosing       = false;
		m_map_query[ 0 ] = '\0';
		copy_text( m_label, info->m_label );
		publish( );
		return true;
	}

	void PlaceEditor::close( ) {
		if( !m_shown )
			return;

		m_shown    = false;
		m_choosing = false;
		m_owner    = -1;
		publish( );
	}

	void PlaceEditor::commit( ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		if( !m_shown || !m_source.m_places || !m_source.m_set_places )
			return;

		std::vector< exception_t > exceptions = m_source.m_places( m_source.m_context, setting );
		const bool                 listed     = m_index >= 0 && static_cast< std::size_t >( m_index ) < exceptions.size( );
		if( listed && m_edited.m_place.empty( ) ) {
			exceptions.erase( exceptions.begin( ) + m_index );
			m_index = -1;
		} else if( listed ) {
			exceptions[ static_cast< std::size_t >( m_index ) ] = m_edited;
		} else if( !m_edited.m_place.empty( ) && exceptions.size( ) < max_exceptions ) {
			exceptions.push_back( m_edited );
			m_index = static_cast< std::int32_t >( exceptions.size( ) - 1 );
		} else {
			return;
		}

		m_source.m_set_places( m_source.m_context, setting, exceptions );
		// the row keeps the value as it stored it (in range, whole).
		const std::vector< exception_t > stored = m_source.m_places( m_source.m_context, setting );
		if( m_index >= 0 && static_cast< std::size_t >( m_index ) < stored.size( ) )
			m_edited = stored[ static_cast< std::size_t >( m_index ) ];
	}

	void PlaceEditor::flip( std::size_t bit ) {
		if( !m_shown || bit >= std::size( condition_names ) )
			return;

		m_edited.m_place.m_where ^= condition_names[ bit ].m_bit;
		commit( );
		publish( );
	}

	void PlaceEditor::open_maps( ) {
		if( !m_shown )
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
		if( !m_shown || index >= m_map_list.size( ) )
			return;

		std::vector< std::string >& maps = m_edited.m_place.m_maps;
		const std::string&          file = m_map_list[ index ].m_file;
		const auto                  at   = std::find_if( maps.begin( ), maps.end( ), [ & ]( const std::string& map ) {
            return equal_without_case( map, file.c_str( ) );
        } );
		if( at != maps.end( ) )
			maps.erase( at );
		else
			maps.push_back( file );
		commit( );
		publish( );
	}

	void PlaceEditor::any_map( ) {
		if( !m_shown || m_edited.m_place.m_maps.empty( ) )
			return;

		m_edited.m_place.m_maps.clear( );
		commit( );
		publish( );
	}

	void PlaceEditor::toggle_value( ) {
		if( !m_shown || m_type != 0 )
			return;

		m_edited.m_value = m_edited.m_value != 0.0 ? 0.0 : 1.0;
		commit( );
		publish( );
	}

	void PlaceEditor::step_value( double steps ) {
		const setting_info_t* info = m_shown ? m_config.info( static_cast< setting_id_t >( m_owner ) ) : nullptr;
		if( !info || m_type == 0 || steps == 0.0 )
			return;

		m_edited.m_value = SettingsModel::stepped( *info, m_edited.m_value, steps );
		commit( );
		publish( );
	}

	void PlaceEditor::set_value( const char* text ) {
		const setting_info_t* info = m_shown ? m_config.info( static_cast< setting_id_t >( m_owner ) ) : nullptr;
		double                value{ };
		// text that is no number changes nothing: the field shows the value again.
		if( info && m_type != 0 && SettingsModel::typed( *info, text, value ) ) {
			m_edited.m_value = value;
			commit( );
		}
		publish( );
	}

	void PlaceEditor::move_up( ) {
		if( !m_shown || m_index <= 0 || !m_source.m_places || !m_source.m_set_places )
			return;

		const auto                 setting    = static_cast< setting_id_t >( m_owner );
		std::vector< exception_t > exceptions = m_source.m_places( m_source.m_context, setting );
		if( static_cast< std::size_t >( m_index ) >= exceptions.size( ) )
			return;

		std::swap( exceptions[ static_cast< std::size_t >( m_index ) ], exceptions[ static_cast< std::size_t >( m_index - 1 ) ] );
		if( m_source.m_set_places( m_source.m_context, setting, exceptions ) )
			--m_index;
		publish( );
	}

	void PlaceEditor::remove( ) {
		if( !m_shown )
			return;

		m_edited.m_place = { };
		commit( );
		close( );
	}

	void PlaceEditor::publish_maps( ) {
		m_map_count = 0;
		if( !m_choosing )
			return;

		// the official maps, then the ones the place names that aren't.
		m_map_list.clear( );
		const cm_map_t* maps = game_maps( );
		for( std::size_t index = 0; index < game_map_count; ++index )
			m_map_list.push_back( { maps[ index ].m_file, maps[ index ].m_name, chapter_of( maps[ index ] ) } );
		for( const std::string& file : m_edited.m_place.m_maps ) {
			if( !official( file ) )
				m_map_list.push_back( { file, file, "Not an official map" } );
		}

		for( std::size_t index = 0; index < m_map_list.size( ) && m_map_count < m_maps.size( ); ++index ) {
			const map_t& map = m_map_list[ index ];
			if( !contains_without_case( map.m_name.c_str( ), m_map_query ) && !contains_without_case( map.m_file.c_str( ), m_map_query ) && !contains_without_case( map.m_where.c_str( ), m_map_query ) )
				continue;

			place_map_t& row = m_maps[ m_map_count++ ];
			row              = { };
			row.m_index      = static_cast< std::int32_t >( index );
			row.m_checked    = std::any_of( m_edited.m_place.m_maps.begin( ), m_edited.m_place.m_maps.end( ), [ & ]( const std::string& file ) {
                return equal_without_case( file, map.m_file.c_str( ) );
            } );
			copy_text( row.m_name, map.m_name );
			copy_text( row.m_where, map.m_where );
		}
	}

	void PlaceEditor::publish( ) {
		const setting_info_t* info = m_shown ? m_config.info( static_cast< setting_id_t >( m_owner ) ) : nullptr;
		if( info ) {
			const place_t& place = m_edited.m_place;
			for( std::size_t index = 0; index < bit_count; ++index )
				m_bits[ index ].m_on = ( place.m_where & condition_names[ index ].m_bit ) != 0;

			m_any_map = place.m_maps.empty( );
			std::string maps;
			for( std::size_t index = 0; index < place.m_maps.size( ) && index < named_maps; ++index )
				maps += ( index ? ", " : "" ) + map_label( place.m_maps[ index ] );
			if( place.m_maps.size( ) > named_maps )
				maps += " and " + std::to_string( place.m_maps.size( ) - named_maps ) + " more";
			copy_text( m_map_text, m_any_map ? std::string{ "Any map" } : maps );

			m_type       = info->m_type == setting_type_t::toggle ? 0 : info->m_type == setting_type_t::integer ? 1
			                                                                                                    : 2;
			m_on         = m_edited.m_value != 0.0;
			m_at_minimum = m_edited.m_value <= info->m_minimum;
			m_at_maximum = m_edited.m_value >= info->m_maximum;
			copy_text( m_value, SettingsModel::value_text( *info, m_edited.m_value ) );
			copy_text( m_range, m_type == 0 ? std::string{ } : SettingsModel::value_text( *info, info->m_minimum ) + " to " + SettingsModel::value_text( *info, info->m_maximum ) );
			m_listed = m_index >= 0;
			m_first  = m_index <= 0;
			copy_text( m_note, place.empty( ) ? "Pick where, or which maps, for this value." : "" );
		}
		publish_maps( );

		if( !m_ui || m_model == invalid_model )
			return;

		for( const char* name : { "place_shown", "place_owner", "place_label", "place_players", "place_colours", "place_modes", "place_map_text", "place_any_map", "place_choosing", "place_map_query", "place_maps", "place_type", "place_on",
		                          "place_value", "place_range", "place_at_minimum", "place_at_maximum", "place_first", "place_listed", "place_note" } )
			m_ui->dirty( m_model, name );
	}
}
