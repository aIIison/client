// the game's options: reading them, setting them, their defaults and taking an edit back.
#include "game_options_model.h"

#include "elements/number_steps.h"
#include "option_table.h"
#include "settings/row_steps.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace p2sr::game_options {
	namespace {
		// a row of a page's sub-section (-1: any), as the keyboard goes over them.
		bool shown_row( const option_row_t& row, std::int32_t page, std::int32_t section ) noexcept {
			if( row.m_heading || row.m_page != page )
				return false;

			return section < 0 || row.m_section == section;
		}
	}

	std::int32_t next_focus( const option_row_t* rows, std::size_t count, std::int32_t page, std::int32_t section,
	                         std::int32_t focus, std::int32_t move ) noexcept {
		// the shown rows' places: the first, the last, and the focused one's.
		std::size_t first = count;
		std::size_t last  = count;
		std::size_t at    = count;

		for( std::size_t index = 0; rows && index < count; ++index ) {
			const option_row_t& row = rows[ index ];
			if( !shown_row( row, page, section ) )
				continue;

			if( first == count )
				first = index;
			if( row.m_id == focus )
				at = index;

			last = index;
		}

		if( first == count )
			return -1;

		if( move == focus_first )
			return rows[ first ].m_id;
		if( move == focus_last )
			return rows[ last ].m_id;
		if( at == count )
			return rows[ move > 0 ? first : last ].m_id;

		// the next shown row that way; the focused one at an end.
		const std::size_t end  = move > 0 ? last : first;
		std::size_t       next = at;

		while( next != end ) {
			next = move > 0 ? next + 1 : next - 1;
			if( shown_row( rows[ next ], page, section ) )
				return rows[ next ].m_id;
		}

		return focus;
	}

	GameOptionsModel::GameOptionsModel( const sources_t& sources ) : m_sources( sources ) {
	}

	std::size_t GameOptionsModel::option_count( ) noexcept {
		return options_size;
	}

	// -- a value as text and as numbers --

	bool GameOptionsModel::value_row( std::size_t index, settings::value_row_t& row ) const {
		if( !valid( index ) || options[ index ].m_kind != option_kind_t::number || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const double    scale  = option.m_percent ? 100.0 : 1.0;

		row           = { };
		row.m_name    = option.m_variable;
		row.m_label   = option.m_label;
		row.m_minimum = option.m_minimum * scale;
		row.m_maximum = option.m_maximum * scale;
		row.m_value   = m_values[ index ].m_value * scale;
		row.m_whole   = option.m_percent || option.m_decimals == 0;
		row.m_percent = option.m_percent;

		return true;
	}

	bool GameOptionsModel::current_text( std::size_t index, std::string& text ) {
		read( );
		if( !valid( index ) || !m_values[ index ].m_present )
			return false;

		const option_t& option = options[ index ];
		const float     value  = m_values[ index ].m_value;

		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent as its row shows it, without the float's last digits.
			text = format_decimal( option.m_percent ? std::round( value * 10000.0f ) / 100.0f : value );
			return true;

		case option_kind_t::toggle:
			text = switched_on( option, value ) ? "1" : "0";
			return true;

		case option_kind_t::choice:
			if( option.m_special != special_t::none )
				return false;

			text = format_decimal( value );
			return true;

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}

	bool GameOptionsModel::in_video_config( std::size_t index ) noexcept {
		return index < std::size( options ) && options[ index ].m_video_config;
	}

	bool GameOptionsModel::sent_text( std::size_t index, std::string& text ) const {
		if( !valid( index ) || !m_values[ index ].m_present )
			return false;

		text = format_decimal( m_values[ index ].m_value );
		return true;
	}

	bool GameOptionsModel::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair, bool pressed ) {
		// the value now: the page may never have been open.
		read( );

		settings::value_row_t row{ };
		const std::size_t     index = find( pair.m_name.c_str( ) );
		if( !value_row( index, row ) )
			return false;

		// a press that changes nothing is done.
		double value{ };
		if( !settings::press_value( kind, pair, row.m_value, pressed, value ) )
			return true;

		return set_value( index, settings::value_text( value ).c_str( ) );
	}

	// -- reading the options --

	void GameOptionsModel::read( ) {
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			value_t&        value  = m_values[ index ];
			value                  = { };

			if( option.m_kind == option_kind_t::key )
				value.m_present = true;
			else if( option.m_special == special_t::resolution || option.m_special == special_t::display )
				value.m_present = m_video_known;
			else if( m_sources.m_variable )
				value.m_present = m_sources.m_variable( m_sources.m_context, option.m_variable, value.m_value );
		}
	}

	void GameOptionsModel::refresh( ) {
		read_video( );
		read( );
		read_binds( );
		read_client_rows( );
		build( );
	}

	// -- finding an option --

	const char* GameOptionsModel::name_of( std::size_t option ) const noexcept {
		if( const bound_key_t* key = bound_key( option ) )
			return settings::engine_key_name( key->m_code );
		if( option >= client_row_base && option - client_row_base < m_client_row_count )
			return m_client_rows[ option - client_row_base ].m_name;

		return valid( option ) ? options[ option ].m_variable : key_command( option );
	}

	std::size_t GameOptionsModel::find( const char* name ) const noexcept {
		if( !name )
			return options_size;

		for( std::size_t index = 0; index < options_size; ++index ) {
			const char* variable = options[ index ].m_variable;
			if( variable[ 0 ] && std::strcmp( variable, name ) == 0 )
				return index;
		}

		const std::size_t bind = setting_bind_at( name );
		if( bind < m_setting_bind_count )
			return setting_bind_base + bind;

		for( std::size_t index = 0; index < m_custom_action_count; ++index ) {
			if( std::strcmp( m_custom_actions[ index ].m_command, name ) == 0 )
				return custom_action_base + index;
		}

		return options_size;
	}

	// -- setting an option --

	bool GameOptionsModel::run( const char* command ) {
		return m_sources.m_command && m_sources.m_command( m_sources.m_context, command );
	}

	bool GameOptionsModel::apply( std::size_t index, float value ) {
		const option_t&   option = options[ index ];
		const std::string number = format_decimal( value );
		char              command[ 96 ];
		std::snprintf( command, sizeof( command ), "%s %s", option.m_variable, number.c_str( ) );
		if( !run( command ) )
			return false;

		// the stock video dialog writes its options to the game's video config.
		if( option.m_video_config )
			run( "mat_savechanges" );

		// the command runs later in the frame, so the row shows what was sent.
		m_values[ index ].m_value = value;
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context, option.m_variable, value );

		build( );
		return true;
	}

	bool GameOptionsModel::toggle( std::size_t index ) {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::toggle )
			return false;

		const float value = m_values[ index ].m_value;
		if( options[ index ].m_special == special_t::invert )
			return apply( index, -value );

		return apply( index, same( value, 0.0f ) ? 1.0f : 0.0f );
	}

	bool GameOptionsModel::step( std::size_t index, double steps ) {
		if( !valid( index ) || !m_values[ index ].m_present || steps == 0.0 )
			return false;

		const option_t& option = options[ index ];
		if( option.m_kind == option_kind_t::choice )
			return choose_next( index, steps > 0.0 );
		if( option.m_kind != option_kind_t::number )
			return false;

		// stepped as the row shows it: a percent in whole percents.
		const float  value   = m_values[ index ].m_value;
		const double scale   = option.m_percent ? 100.0 : 1.0;
		const double finest  = option.m_percent ? 1.0 : std::pow( 10.0, -option.m_decimals );
		const double stepped = step_number( value * scale, steps, settings::row_steps( option.m_variable ),
		                                    option.m_minimum * scale, option.m_maximum * scale, finest );
		const auto   next    = static_cast< float >( stepped / scale );

		// a step that rounds to the same float stays.
		return !same( next, value ) && apply( index, next );
	}

	// -- a choice's list --

	// the previous or next entry, wrapping; from a value off the list the first or the last.
	bool GameOptionsModel::choose_next( std::size_t index, bool forward ) {
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return false;

		const std::size_t current = current_choice( index );
		if( current >= count )
			return choose( index, forward ? 0 : count - 1 );

		return choose( index, ( current + ( forward ? 1 : count - 1 ) ) % count );
	}

	std::size_t GameOptionsModel::choice_count( std::size_t index ) const noexcept {
		if( !valid( index ) || !m_values[ index ].m_present || options[ index ].m_kind != option_kind_t::choice )
			return 0;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			return m_display == display_mode_t::unknown ? 0 : m_resolution_count;

		case special_t::display:
			return std::size( display_choices );

		default:
			return options[ index ].m_choice_count;
		}
	}

	bool GameOptionsModel::choice_label( std::size_t index, std::size_t choice, char* buffer,
	                                     std::size_t size ) const noexcept {
		if( !buffer || size == 0 || choice >= choice_count( index ) )
			return false;

		const option_t& option = options[ index ];
		if( option.m_special == special_t::resolution )
			resolution_label( buffer, size, m_resolutions[ choice ].m_width, m_resolutions[ choice ].m_height );
		else if( option.m_special == special_t::display )
			copy_text( buffer, size, display_choices[ choice ].m_label );
		else
			copy_text( buffer, size, option.m_choices[ choice ].m_label );

		return true;
	}

	std::size_t GameOptionsModel::current_choice( std::size_t index ) const noexcept {
		const std::size_t count = choice_count( index );
		if( count == 0 )
			return count;

		switch( options[ index ].m_special ) {
		case special_t::resolution:
			for( std::size_t choice = 0; choice < count; ++choice ) {
				const os::display_size_t& size = m_resolutions[ choice ];
				if( size.m_width == m_video.m_width && size.m_height == m_video.m_height )
					return choice;
			}

			return count;

		case special_t::display:
			return m_display == display_mode_t::unknown ? count : static_cast< std::size_t >( m_display );

		default:
			return choice_of( options[ index ], m_values[ index ].m_value );
		}
	}

	bool GameOptionsModel::choose( std::size_t index, std::size_t choice ) {
		if( choice >= choice_count( index ) )
			return false;

		video_mode_t mode{ m_video.m_width, m_video.m_height, m_display };
		switch( options[ index ].m_special ) {
		case special_t::resolution:
			mode.m_width  = m_resolutions[ choice ].m_width;
			mode.m_height = m_resolutions[ choice ].m_height;
			return try_video_mode( mode );

		case special_t::display:
			mode.m_display = static_cast< display_mode_t >( choice );
			return try_video_mode( mode );

		default:
			return apply( index, options[ index ].m_choices[ choice ].m_value );
		}
	}

	// -- a typed value --

	bool GameOptionsModel::set_value( std::size_t index, const char* text ) {
		if( !valid( index ) || !m_values[ index ].m_present || !text )
			return false;

		// a percent row may keep the '%' it shows.
		double parsed{ };
		if( !parse_decimal( trim( text, " \t%" ), parsed ) )
			return false;

		const option_t& option = options[ index ];
		float           value  = static_cast< float >( parsed );
		switch( option.m_kind ) {
		case option_kind_t::number:
			// a percent row is typed as a percent; a value past an end is moved to it, as the client's own
			// settings do.
			if( option.m_percent )
				value /= 100.0f;

			return apply( index, std::clamp( value, option.m_minimum, option.m_maximum ) );

		case option_kind_t::toggle:
			return set_toggle( index, value );

		case option_kind_t::choice:
			if( option.m_special != special_t::none || choice_of( option, value ) == option.m_choice_count )
				return false;

			return apply( index, value );

		case option_kind_t::key:
		case option_kind_t::bound:
			break;
		}

		return false;
	}
	bool GameOptionsModel::set_toggle( std::size_t index, float value ) {
		// inverted or not, at the same sensitivity.
		if( options[ index ].m_special == special_t::invert ) {
			const float pitch = m_values[ index ].m_value;
			return ( value != 0.0f ) == ( pitch < 0.0f ) || apply( index, -pitch );
		}

		return ( value == 0.0f || value == 1.0f ) && apply( index, value );
	}

	// -- taking an edit back --

	GameOptionsModel::before_t GameOptionsModel::values_now( ) const {
		return { m_values, std::make_unique< bind_table_t >( m_binds ) };
	}

	void GameOptionsModel::keep_undo( const before_t& before, const char* text ) {
		forget_undo( );

		// the values that changed.
		for( std::size_t index = 0; index < options_size; ++index ) {
			const value_t& old = before.m_values[ index ];
			const value_t& now = m_values[ index ];
			if( old.m_present && now.m_present && !same( old.m_value, now.m_value ) )
				m_undo_values.push_back( { index, old.m_value, now.m_value } );
		}

		// the binds that changed.
		for( std::int32_t code = 1; code < key_end; ++code ) {
			const char* old = before.m_binds->m_commands[ static_cast< std::size_t >( code ) ].data( );
			const char* now = command_on( code );
			if( std::strcmp( old, now ) != 0 )
				m_undo_binds.push_back( { code, old, now } );
		}

		if( m_undo_values.empty( ) && m_undo_binds.empty( ) )
			return;

		copy_text( m_undo_text.data( ), m_undo_text.size( ), text );
		++m_undo_serial;
	}

	bool GameOptionsModel::undo( ) {
		if( !can_undo( ) )
			return false;

		// each change back, unless something else changed it since.
		const std::vector< value_change_t > values = std::move( m_undo_values );
		const std::vector< bind_change_t >  binds  = std::move( m_undo_binds );
		forget_undo( );

		bool done = true;
		for( const value_change_t& change : values ) {
			const value_t& now = m_values[ change.m_option ];
			if( now.m_present && same( now.m_value, change.m_after ) )
				done = apply( change.m_option, change.m_before ) && done;
		}

		for( const bind_change_t& change : binds ) {
			if( change.m_after == command_on( change.m_code ) )
				done = bind( change.m_code, change.m_before.c_str( ) ) && done;
		}

		relist( );
		return done;
	}

	void GameOptionsModel::forget_undo( ) noexcept {
		m_undo_values.clear( );
		m_undo_binds.clear( );
		m_undo_text[ 0 ] = '\0';
	}

	bool GameOptionsModel::take_off( std::int32_t code, const char* command ) {
		return bind( code, settings::bind_without( command_on( code ), command ).c_str( ) );
	}

	bool GameOptionsModel::take_off_all( const char* command ) {
		bool done = true;
		for( std::int32_t code = 1; code < key_end; ++code ) {
			if( settings::bind_has( command_on( code ), command ) )
				done = take_off( code, command ) && done;
		}

		return done;
	}

	// -- the defaults --

	bool GameOptionsModel::default_value( std::size_t index, float& value ) const noexcept {
		if( !valid( index ) || options[ index ].m_kind == option_kind_t::key )
			return false;

		for( const value_default_t& entry : value_defaults ) {
			if( std::strcmp( entry.m_variable, options[ index ].m_variable ) == 0 ) {
				value = entry.m_value;
				return true;
			}
		}

		return false;
	}

	bool GameOptionsModel::at_default( std::size_t index ) const noexcept {
		if( !valid( index ) )
			return false;

		const option_t& option = options[ index ];
		if( option.m_kind == option_kind_t::key )
			return keys_at_default( option.m_variable );

		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;

		if( option.m_special == special_t::invert )
			return m_values[ index ].m_value >= 0.0f;

		return same( m_values[ index ].m_value, value );
	}

	bool GameOptionsModel::reset_value( std::size_t index ) {
		float value{ };
		if( !m_values[ index ].m_present || !default_value( index, value ) )
			return false;
		if( at_default( index ) )
			return true;

		// not inverted, at the same sensitivity.
		if( options[ index ].m_special == special_t::invert )
			value = std::fabs( m_values[ index ].m_value );

		return apply( index, value );
	}

	// -- Reset and Restore defaults --

	bool GameOptionsModel::reset( std::size_t index ) {
		if( !valid( index ) )
			return false;

		if( options[ index ].m_kind != option_kind_t::key )
			return reset_value( index );

		if( !bound_by_default( options[ index ].m_variable ) )
			return false;

		const std::string text   = std::string{ "Reset the keys of " } + options[ index ].m_label;
		const before_t    before = values_now( );
		const bool        done   = reset_keys( index );
		keep_undo( before, text.c_str( ) );

		return done;
	}

	bool GameOptionsModel::restore_defaults( page_t page ) {
		const before_t before = values_now( );
		const bool     done   = reset_page( page );
		keep_undo( before, "Restored the defaults" );

		return done;
	}

	bool GameOptionsModel::reset_page( page_t page ) {
		bool done = true;
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			if( option.m_page != page )
				continue;

			// a row without a default stays.
			if( option.m_kind == option_kind_t::key ) {
				if( bound_by_default( option.m_variable ) )
					done = reset_keys( index ) && done;

				continue;
			}

			float value{ };
			if( m_values[ index ].m_present && default_value( index, value ) )
				done = reset_value( index ) && done;
		}

		return done;
	}

	// -- the game test's check --

	std::size_t GameOptionsModel::mismatches( ) const {
		// the options that are plain variables.
		std::size_t count{ };
		for( std::size_t index = 0; index < options_size; ++index ) {
			const option_t& option = options[ index ];
			const bool      video = option.m_special == special_t::resolution || option.m_special == special_t::display;
			if( !m_values[ index ].m_present || option.m_kind == option_kind_t::key || video )
				continue;

			float      now{ };
			const bool known = m_sources.m_variable &&
			                   m_sources.m_variable( m_sources.m_context, option.m_variable, now );
			if( !known || !same( now, m_values[ index ].m_value ) )
				++count;
		}

		// the video mode.
		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		const bool   known = m_video_known && m_sources.m_video_mode &&
		                   m_sources.m_video_mode( m_sources.m_context, mode );
		if( known && ( mode.m_width != m_video.m_width || mode.m_height != m_video.m_height ) )
			++count;

		// the binds.
		for( std::int32_t code = 1; m_sources.m_binding && code < key_end; ++code ) {
			const char* now = m_sources.m_binding( m_sources.m_context, code );
			if( std::strcmp( now ? now : "", command_on( code ) ) != 0 )
				++count;
		}

		return count;
	}
}
