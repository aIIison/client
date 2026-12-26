// what the player changes in the settings list: switches, numbers, choices, colours and keys.
#include "settings_model.h"

#include "elements/number_steps.h"
#include "row_steps.h"
#include "settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::settings {
	namespace {
		// a decimal setting's value in its range, as the float the config stores: one that rounds past an
		// end (a maximum of 0.1) steps back in.
		float decimal_in_range( double value, const setting_info_t& info ) noexcept {
			// + 0.0: a typed -0 is 0.
			const double clamped = std::clamp( value, info.m_minimum, info.m_maximum ) + 0.0;
			float        decimal = static_cast< float >( clamped );
			if( decimal > info.m_maximum )
				decimal = std::nextafter( decimal, static_cast< float >( info.m_minimum ) );
			if( decimal < info.m_minimum )
				decimal = std::nextafter( decimal, static_cast< float >( info.m_maximum ) );

			return decimal;
		}

		// numbers without trailing zeros: 0.5, 2, 1.25.
		template < std::size_t size >
		void format_number( char ( &target )[ size ], double value, bool whole ) noexcept {
			if( whole ) {
				std::snprintf( target, size, "%d", static_cast< int >( std::lround( value ) ) );
				return;
			}

			format_fixed( target, size, value, 2 );

			// no zeros at the end, and no point without a digit after it.

			char* end = target + std::strlen( target ) - 1;

			while( end > target && *end == '0' )
				*end-- = '\0';

			if( end > target && *end == '.' )
				*end = '\0';
		}
	}

	bool SettingsModel::changed( bool result ) {
		rebuild( );
		return result;
	}

	bool SettingsModel::type( setting_id_t setting, setting_type_t& type ) const {
		if( const setting_info_t* info = m_config.info( setting ) ) {
			type = info->m_type;
			return true;
		}

		if( !game_row( setting ) || !m_game_rows )
			return false;

		row_t row{ };
		m_game_rows->fill_row( option_of( setting ), row );
		type = static_cast< setting_type_t >( row.m_type );

		return true;
	}

	bool SettingsModel::toggle( setting_id_t setting ) {
		if( game_row( setting ) )
			return m_game_rows && changed( m_game_rows->toggle( option_of( setting ) ) );

		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::toggle || locked( setting ) )
			return false;

		// a tool's toggle does what its bind does; a row of buttons only runs its first.
		const row_tool_t* tool = this->tool( setting );
		if( tool && !tool->m_beside )
			return act( setting, 0 );

		return put( setting, stored( setting ) == 0.0 ? 1.0 : 0.0 );
	}

	bool SettingsModel::set_value( setting_id_t setting, const char* text ) {
		if( game_row( setting ) )
			return m_game_rows && changed( m_game_rows->set_value( option_of( setting ), text ) );

		const setting_info_t* info = m_config.info( setting );
		if( !info || !text || locked( setting ) )
			return false;

		// a choice takes its id; the config refuses one it doesn't offer.
		if( info->m_type == setting_type_t::text || info->m_type == setting_type_t::choice )
			return changed( m_config.set_text( setting, text ) );

		if( info->m_type != setting_type_t::integer && info->m_type != setting_type_t::decimal )
			return false;

		// numbers arrive as typed once the edit ends ("3", "-0.5", "0."): kept in range, and a whole number
		// rounded. text that isn't a number ("", "-") changes nothing, and the field shows the value again.
		double number{ };
		return typed( *info, text, number ) && put( setting, number );
	}

	// -- colours --

	colour_format_t SettingsModel::colour_format( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::text )
			return colour_format_t::none;

		// a colour's default starts with '#', so a text default such as "add" is never taken for one.
		if( !info->m_default_text || info->m_default_text[ 0 ] != '#' )
			return colour_format_t::none;

		return hex_format( info->m_default_text );
	}

	const SettingsModel::colour_alpha_t* SettingsModel::colour_alpha( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		for( std::size_t index = 0; info && index < m_colour_alpha_count; ++index ) {
			if( std::strcmp( m_colour_alphas[ index ].m_colour, info->m_name ) == 0 )
				return &m_colour_alphas[ index ];
		}

		return nullptr;
	}

	setting_id_t SettingsModel::paired_alpha( const colour_alpha_t* pair ) const noexcept {
		if( !pair || !pair->m_alpha[ 0 ] )
			return invalid_setting;

		const setting_id_t    alpha      = m_config.find( pair->m_alpha );
		const setting_info_t* alpha_info = m_config.info( alpha );

		return alpha_info && alpha_info->m_type == setting_type_t::integer ? alpha : invalid_setting;
	}

	bool SettingsModel::colour( setting_id_t setting, rgba_t& out, bool& alpha ) const noexcept {
		const colour_format_t format = colour_format( setting );
		if( format == colour_format_t::none )
			return false;

		// a value edited by hand into something else shows as the default.
		if( !parse_hex_colour( m_config.text( setting ), out ) )
			parse_hex_colour( m_config.info( setting )->m_default_text, out );

		// its alpha: its own digits, or the setting paired with it.
		const colour_alpha_t* pair   = colour_alpha( setting );
		const setting_id_t    paired = paired_alpha( pair );
		const bool            digits = pair && !pair->m_alpha[ 0 ];
		alpha                        = format == colour_format_t::rgba || digits || paired != invalid_setting;

		if( paired != invalid_setting )
			out.m_a = static_cast< std::uint8_t >( std::clamp( m_config.integer( paired ), 0, 255 ) );
		else if( !alpha )
			out.m_a = 255;

		return true;
	}

	bool SettingsModel::set_colour( setting_id_t setting, const rgba_t& colour ) {
		const colour_format_t format = colour_format( setting );
		if( format == colour_format_t::none || locked( setting ) )
			return false;

		// a colour whose own digits may carry its alpha stays "#RRGGBB" while it is solid, as it was stored
		// before.
		const colour_alpha_t* pair   = colour_alpha( setting );
		const setting_id_t    paired = paired_alpha( pair );
		const bool            digits = pair && !pair->m_alpha[ 0 ] && colour.m_a != 255;

		char text[ 12 ]{ };
		format_hex_colour( colour, digits ? colour_format_t::rgba : format, text, sizeof( text ) );

		const bool written = m_config.set_text( setting, text );

		bool opacity{ };
		if( paired != invalid_setting && !locked( paired ) )
			opacity = m_config.set_integer( paired, colour.m_a );

		return changed( written || opacity );
	}

	bool SettingsModel::set_colour_alpha( const char* colour, const char* alpha ) {
		if( !colour )
			return false;

		if( !alpha )
			alpha = "";

		// again for the same colour replaces it.
		for( std::size_t index = 0; index < m_colour_alpha_count; ++index ) {
			if( std::strcmp( m_colour_alphas[ index ].m_colour, colour ) == 0 ) {
				copy_text( m_colour_alphas[ index ].m_alpha, alpha );
				rebuild( );

				return true;
			}
		}

		if( m_colour_alpha_count >= m_colour_alphas.size( ) )
			return false;

		colour_alpha_t& pair = m_colour_alphas[ m_colour_alpha_count++ ];
		copy_text( pair.m_colour, colour );
		copy_text( pair.m_alpha, alpha );
		rebuild( );

		return true;
	}

	// -- choices --

	// a choice setting's list as offered now: up to the first null id.
	std::size_t SettingsModel::offered_count( const setting_info_t& info ) noexcept {
		std::size_t count = 0;
		while( count < info.m_choice_count && info.m_choices[ count ].m_id )
			++count;

		return count;
	}

	std::size_t SettingsModel::choice_count( setting_id_t setting ) const noexcept {
		if( game_row( setting ) )
			return m_game_rows ? m_game_rows->choice_count( option_of( setting ) ) : 0;

		const setting_info_t* info = m_config.info( setting );
		return info && info->m_type == setting_type_t::choice ? offered_count( *info ) : 0;
	}

	std::string SettingsModel::choice_label( setting_id_t setting, std::size_t index ) const {
		if( index >= choice_count( setting ) )
			return { };

		if( game_row( setting ) ) {
			char label[ 64 ]{ };
			m_game_rows->choice_label( option_of( setting ), index, label, sizeof( label ) );
			return label;
		}

		const setting_choice_t& choice = m_config.info( setting )->m_choices[ index ];
		return choice.m_label ? choice.m_label : choice.m_id;
	}

	std::size_t SettingsModel::current_choice( setting_id_t setting ) const noexcept {
		if( game_row( setting ) )
			return m_game_rows ? m_game_rows->current_choice( option_of( setting ) ) : 0;

		const char* const id = m_config.text( setting );
		for( std::size_t index = 0; index < choice_count( setting ); ++index ) {
			if( std::strcmp( m_config.info( setting )->m_choices[ index ].m_id, id ) == 0 )
				return index;
		}

		return 0;
	}

	bool SettingsModel::choose( setting_id_t setting, std::size_t index ) {
		if( index >= choice_count( setting ) || locked( setting ) )
			return false;

		if( game_row( setting ) )
			return changed( m_game_rows->choose( option_of( setting ), index ) );

		const setting_choice_t& choice = m_config.info( setting )->m_choices[ index ];
		return changed( m_config.set_text( setting, choice.m_id ) );
	}

	// -- numbers --

	std::string SettingsModel::value_text( const setting_info_t& info, double value ) {
		if( info.m_type == setting_type_t::toggle )
			return value != 0.0 ? "On" : "Off";

		char text[ 32 ]{ };
		format_number( text, value, info.m_type == setting_type_t::integer );

		return percent_row( info.m_name ) ? std::string{ text } + "%" : text;
	}

	double SettingsModel::stepped( const setting_info_t& info, double value, double steps ) noexcept {
		const bool   whole  = info.m_type == setting_type_t::integer;
		const double finest = whole ? 1.0 : finest_decimal;
		const double next   = step_number( value, steps, row_steps( info.m_name ), info.m_minimum, info.m_maximum,
		                                   finest );

		return whole ? std::round( next ) : decimal_in_range( next, info );
	}

	bool SettingsModel::typed( const setting_info_t& info, const char* text, double& value ) {
		// a percent row may keep the % it shows.
		double number{ };
		if( !text || !parse_decimal( trim( text, " \t%" ), number ) )
			return false;

		value = decimal_in_range( number, info );
		if( info.m_type == setting_type_t::integer )
			value = std::round( std::clamp( number, info.m_minimum, info.m_maximum ) );

		return true;
	}

	bool SettingsModel::number_row( setting_id_t setting, value_row_t& row ) const {
		if( game_row( setting ) )
			return m_game_rows && m_game_rows->value_row( option_of( setting ), row );

		const setting_info_t* info = m_config.info( setting );
		if( !info || ( info->m_type != setting_type_t::integer && info->m_type != setting_type_t::decimal ) )
			return false;

		row.m_name    = info->m_name;
		row.m_minimum = info->m_minimum;
		row.m_maximum = info->m_maximum;
		row.m_value   = stored( setting );
		row.m_whole   = info->m_type == setting_type_t::integer;

		return true;
	}

	bool SettingsModel::slide( setting_id_t setting, double place ) {
		value_row_t row{ };
		if( !number_row( setting, row ) )
			return false;

		const double      finest = row.m_whole ? 1.0 : finest_decimal;
		const double      value  = slider_value( place, row_steps( row.m_name ), row.m_minimum, row.m_maximum, finest );
		const std::string text   = settings::value_text( value );

		// the mouse moved within one step: nothing to save or to send to the game.
		if( text == settings::value_text( row.m_value ) )
			return false;

		return set_value( setting, text.c_str( ) );
	}

	bool SettingsModel::step( setting_id_t setting, double steps ) {
		if( game_row( setting ) )
			return m_game_rows && changed( m_game_rows->step( option_of( setting ), steps ) );

		const setting_info_t* info = m_config.info( setting );
		if( !info || steps == 0.0 || locked( setting ) )
			return false;

		// a choice moves to the previous or next one, wrapping around.
		if( info->m_type == setting_type_t::choice ) {
			const std::size_t count = choice_count( setting );
			if( count == 0 )
				return false;

			const std::size_t by = steps < 0.0 ? count - 1 : 1;
			return choose( setting, ( current_choice( setting ) + by ) % count );
		}

		const bool whole = info->m_type == setting_type_t::integer;
		if( !whole && info->m_type != setting_type_t::decimal )
			return false;

		return put( setting, stepped( *info, stored( setting ), steps ) );
	}

	// -- saving and resetting --

	bool SettingsModel::reset( setting_id_t setting ) {
		if( game_row( setting ) )
			return m_game_rows && changed( m_game_rows->reset( option_of( setting ) ) );

		if( locked( setting ) )
			return false;

		if( m_capturing == setting )
			m_capturing = invalid_setting;

		// a session row's value is only in this session: nothing to save.
		if( m_session && m_session->session( setting ) )
			return changed( m_session->reset( setting ) );

		return changed( m_config.reset( setting ) );
	}

	double SettingsModel::stored( setting_id_t setting ) const noexcept {
		return m_session ? m_session->value( setting ) : m_config.saved( setting );
	}

	bool SettingsModel::put( setting_id_t setting, double value ) {
		if( m_session && m_session->session( setting ) )
			return changed( m_session->set( setting, value ) );

		switch( m_config.info( setting )->m_type ) {
		case setting_type_t::toggle:
			return changed( m_config.set_toggle( setting, value != 0.0 ) );

		case setting_type_t::integer:
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( value ) ) ) );

		default:
			return changed( m_config.set_decimal( setting, static_cast< float >( value ) ) );
		}
	}

	bool SettingsModel::reset_section( std::size_t heading ) {
		if( heading >= m_count || m_rows[ heading ].is( row_kind_t::setting ) )
			return false;

		// its rows run to the next heading of its level or above.
		const std::int32_t          level = m_rows[ heading ].m_kind;
		std::vector< setting_id_t > settings;

		for( std::size_t index = heading + 1; index < m_count && m_rows[ index ].m_kind > level; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.is( row_kind_t::setting ) && row.m_changed )
				settings.push_back( static_cast< setting_id_t >( row.m_id ) );
		}

		if( settings.empty( ) )
			return false;

		m_capturing = invalid_setting;
		bool reset  = false;
		for( const setting_id_t setting : settings ) {
			if( game_row( setting ) )
				reset = m_game_rows->reset( option_of( setting ) ) || reset;
			else if( m_session && m_session->session( setting ) )
				reset = m_session->reset( setting ) || reset;
			else
				reset = m_config.reset( setting ) || reset;
		}

		return changed( reset );
	}

	// -- key settings --

	bool SettingsModel::begin_capture( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::key || locked( setting ) )
			return false;

		m_capturing = setting;
		rebuild( );

		return true;
	}

	bool SettingsModel::capture_key( std::int32_t engine_code ) {
		if( !capturing( ) )
			return false;

		if( engine_code == key_escape ) {
			cancel_capture( );
			return false;
		}

		// keys the engine can't bind keep the editor waiting.
		if( !engine_key_name( engine_code ) )
			return false;

		const setting_id_t setting = m_capturing;
		m_capturing                = invalid_setting;

		return changed( m_config.set_key( setting, engine_code ) );
	}

	void SettingsModel::cancel_capture( ) {
		m_capturing = invalid_setting;
		rebuild( );
	}

	bool SettingsModel::clear_key( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::key || locked( setting ) )
			return false;

		if( m_capturing == setting )
			m_capturing = invalid_setting;

		return changed( m_config.set_key( setting, key_none ) );
	}
}
