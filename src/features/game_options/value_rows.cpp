#include "game_options_model.h"

#include "option_table.h"
#include "remembered_cvar.h"
#include "settings/settings_model.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>

// the game's values as rows on Settings' pages.
namespace p2sr::game_options {
	namespace {
		// the control Settings shows a value with.
		setting_type_t type_of( const option_t& option ) noexcept {
			switch( option.m_kind ) {
			case option_kind_t::toggle:
				return setting_type_t::toggle;
			case option_kind_t::choice:
				return setting_type_t::choice;
			default:
				return option.m_percent || option.m_decimals == 0 ? setting_type_t::integer : setting_type_t::decimal;
			}
		}
	}

	bool GameOptionsModel::find_row( const char* name, std::size_t& option ) const noexcept {
		option = find( name );
		return valid( option ) && options[ option ].m_kind != option_kind_t::key && m_values[ option ].m_present;
	}

	const char* GameOptionsModel::kept_setting( std::size_t index ) const noexcept {
		if( !valid( index ) )
			return nullptr;

		for( const kept_option_t& kept : kept_options ) {
			if( std::strcmp( kept.m_option->m_cvar, options[ index ].m_variable ) == 0 )
				return kept.m_option->m_setting;
		}

		return nullptr;
	}

	void GameOptionsModel::fill_row( std::size_t index, settings::row_t& row ) const {
		if( !valid( index ) )
			return;

		// its texts.
		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;
		row.m_type             = static_cast< std::int32_t >( type_of( option ) );
		copy_text( row.m_name, option.m_variable );
		copy_text( row.m_label, option.m_label );
		copy_text( row.m_description, option.m_description );

		// its value.
		if( option.m_kind == option_kind_t::toggle )
			row.m_on = switched_on( option, value );
		else if( option.m_kind == option_kind_t::number )
			fill_number( option, value, row );
		else
			fill_choice( index, row );

		// Reset shows for one that has a default and isn't at it.
		float default_number{ };
		row.m_changed = default_value( index, default_number ) && !at_default( index );
	}

	void GameOptionsModel::fill_number( const option_t& option, float value, settings::row_t& row ) const {
		const float scale = option.m_percent ? 100.0f : 1.0f;
		row.m_number      = value * scale;
		row.m_minimum     = option.m_minimum * scale;
		row.m_maximum     = option.m_maximum * scale;
		number_text( row.m_value, sizeof( row.m_value ), option, value );
	}

	void GameOptionsModel::fill_choice( std::size_t index, settings::row_t& row ) const {
		const option_t& option  = options[ index ];
		const bool      unknown = m_display == display_mode_t::unknown;

		// the size stands even while the engine can't say how it is shown.
		if( option.m_special == special_t::resolution ) {
			resolution_label( row.m_value, sizeof( row.m_value ), m_video.m_width, m_video.m_height );
			row.m_locked = unknown;
			if( unknown )
				copy_text( row.m_note, "Pick a display mode first: the game doesn't say which one it runs in." );

			return;
		}

		if( choice_label( index, current_choice( index ), row.m_value, sizeof( row.m_value ) ) )
			return;

		// a value its list doesn't have.
		if( option.m_special == special_t::display ) {
			copy_text( row.m_value, "Unknown" );
			copy_text( row.m_note, "Pick one to apply it." );
			return;
		}

		const std::string number = format_decimal( m_values[ index ].m_value );
		std::snprintf( row.m_value, sizeof( row.m_value ), "Custom (%s)", number.c_str( ) );
	}
}
