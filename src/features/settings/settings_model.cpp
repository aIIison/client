#include "settings_model.h"

#include "settings_keys.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::settings {
	namespace {
		constexpr const char* client_owner    = "client";
		constexpr const char* default_section = "General";
		// a decimal setting steps by the smallest of these that crosses its
		// range in at most max_steps presses.
		constexpr double decimal_steps[]{ 0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0 };
		constexpr double max_steps = 30.0;

		double decimal_step( double minimum, double maximum ) noexcept {
			for( const double step : decimal_steps ) {
				if( ( maximum - minimum ) / step <= max_steps )
					return step;
			}

			return ( maximum - minimum ) / max_steps;
		}

		// copies text into a fixed buffer, cutting at a whole UTF-8
		// character when it doesn't fit.
		template < std::size_t size >
		void copy_text( char ( &target )[ size ], const char* source ) noexcept {
			std::size_t length = source ? std::strlen( source ) : 0;
			if( length >= size ) {
				length = size - 1;
				while( length > 0 && ( static_cast< unsigned char >( source[ length ] ) & 0xC0 ) == 0x80 )
					--length;
			}
			if( length > 0 )
				std::memcpy( target, source, length );
			target[ length ] = '\0';
		}

		bool contains_without_case( const char* text, const char* query ) noexcept {
			if( !text )
				return false;

			const std::size_t query_length = std::strlen( query );
			for( const char* start = text; *start; ++start ) {
				std::size_t matched = 0;
				while( matched < query_length && start[ matched ] &&
				       std::tolower( static_cast< unsigned char >( start[ matched ] ) ) == std::tolower( static_cast< unsigned char >( query[ matched ] ) ) )
					++matched;
				if( matched == query_length )
					return true;
			}

			return false;
		}

		const char* section_of( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : default_section;
		}

		// numbers without trailing zeros: 0.5, 2, 1.25.
		template < std::size_t size >
		void format_number( char ( &target )[ size ], double value, bool whole ) noexcept {
			if( whole ) {
				std::snprintf( target, size, "%d", static_cast< int >( std::lround( value ) ) );
				return;
			}

			std::snprintf( target, size, "%.2f", value );
			char* end = target + std::strlen( target ) - 1;
			while( end > target && *end == '0' )
				*end-- = '\0';
			if( end > target && *end == '.' )
				*end = '\0';
		}
	}

	SettingsModel::SettingsModel( Config& config )
	    : m_config( config ) {
	}

	bool SettingsModel::matches( const setting_info_t& info ) const noexcept {
		if( !m_query[ 0 ] )
			return true;

		return contains_without_case( info.m_label, m_query ) || contains_without_case( info.m_description, m_query ) || contains_without_case( info.m_name, m_query ) ||
		       contains_without_case( info.m_section, m_query ) || contains_without_case( info.m_owner, m_query );
	}

	void SettingsModel::add_heading( row_kind_t kind, const char* label ) {
		if( m_count >= max_rows )
			return;

		row_t& row = m_rows[ m_count++ ];
		row        = { };
		row.m_id   = -1;
		row.m_kind = static_cast< std::int32_t >( kind );
		copy_text( row.m_label, label );
	}

	void SettingsModel::add_setting( setting_id_t setting, const setting_info_t& info ) {
		if( m_count >= max_rows )
			return;

		row_t& row        = m_rows[ m_count++ ];
		row               = { };
		row.m_id          = static_cast< std::int32_t >( setting );
		row.m_kind        = static_cast< std::int32_t >( row_kind_t::setting );
		row.m_type        = static_cast< std::int32_t >( info.m_type );
		row.m_per_profile = info.m_per_profile;
		copy_text( row.m_label, info.m_label );
		copy_text( row.m_description, info.m_description );

		switch( info.m_type ) {
		case setting_type_t::toggle:
			row.m_on = m_config.toggle( setting );
			copy_text( row.m_value, row.m_on ? "On" : "Off" );
			break;

		case setting_type_t::integer:
		case setting_type_t::decimal: {
			const bool whole = info.m_type == setting_type_t::integer;
			row.m_number     = whole ? static_cast< float >( m_config.integer( setting ) ) : m_config.decimal( setting );
			row.m_minimum    = static_cast< float >( info.m_minimum );
			row.m_maximum    = static_cast< float >( info.m_maximum );
			row.m_step       = whole ? 1.0f : static_cast< float >( decimal_step( info.m_minimum, info.m_maximum ) );
			format_number( row.m_value, row.m_number, whole );

			char minimum[ 24 ]{ }, maximum[ 24 ]{ };
			format_number( minimum, info.m_minimum, whole );
			format_number( maximum, info.m_maximum, whole );
			std::snprintf( row.m_note, sizeof( row.m_note ), "%s to %s", minimum, maximum );
			break;
		}

		case setting_type_t::text:
			copy_text( row.m_value, m_config.text( setting ) );
			break;

		case setting_type_t::key: {
			const std::int32_t code = m_config.key( setting );
			row.m_capturing         = m_capturing == setting;
			const char* name        = key_display_name( code );
			copy_text( row.m_value, row.m_capturing ? "Press a key" : name ? name
			                                                               : "Unknown key" );

			// another key setting on the same key, in the active profile.
			if( code != key_none ) {
				const std::size_t count = m_config.count( );
				for( setting_id_t other = 0; other < count; ++other ) {
					const setting_info_t* other_info = m_config.info( other );
					if( other != setting && other_info && other_info->m_type == setting_type_t::key && m_config.key( other ) == code ) {
						row.m_conflict = true;
						std::snprintf( row.m_note, sizeof( row.m_note ), "Also bound to %s", other_info->m_label );
						break;
					}
				}
			}
			break;
		}
		}
	}

	void SettingsModel::rebuild( ) {
		m_count = 0;
		m_shown = 0;
		m_total = m_config.count( );

		// the owners in order: the client first, then each mod by id.
		std::vector< std::string > owners;
		for( setting_id_t setting = 0; setting < m_total; ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && matches( *info ) && std::find( owners.begin( ), owners.end( ), info->m_owner ) == owners.end( ) )
				owners.emplace_back( info->m_owner );
		}
		std::sort( owners.begin( ), owners.end( ), []( const std::string& left, const std::string& right ) {
			if( ( left == client_owner ) != ( right == client_owner ) )
				return left == client_owner;
			return left < right;
		} );

		for( const std::string& owner : owners ) {
			add_heading( row_kind_t::owner, owner == client_owner ? "Client" : owner.c_str( ) );

			// sections in the order their first setting was added.
			std::vector< std::string > sections;
			for( setting_id_t setting = 0; setting < m_total; ++setting ) {
				const setting_info_t* info = m_config.info( setting );
				if( info && owner == info->m_owner && matches( *info ) && std::find( sections.begin( ), sections.end( ), section_of( *info ) ) == sections.end( ) )
					sections.emplace_back( section_of( *info ) );
			}

			for( const std::string& section : sections ) {
				add_heading( row_kind_t::section, section.c_str( ) );
				for( setting_id_t setting = 0; setting < m_total; ++setting ) {
					const setting_info_t* info = m_config.info( setting );
					if( info && owner == info->m_owner && section == section_of( *info ) && matches( *info ) ) {
						add_setting( setting, *info );
						++m_shown;
					}
				}
			}
		}
	}

	void SettingsModel::set_query( const char* query ) {
		copy_text( m_query, query );
		rebuild( );
	}

	bool SettingsModel::changed( bool result ) {
		if( result )
			m_config.save( );
		rebuild( );

		return result;
	}

	bool SettingsModel::toggle( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::toggle )
			return false;

		return changed( m_config.set_toggle( setting, !m_config.toggle( setting ) ) );
	}

	bool SettingsModel::set_value( setting_id_t setting, const char* text ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || !text )
			return false;

		if( info->m_type == setting_type_t::text )
			return changed( m_config.set_text( setting, text ) );
		if( info->m_type != setting_type_t::integer && info->m_type != setting_type_t::decimal )
			return false;

		// numbers arrive as text from the slider ("3", "0.25").
		char*        end    = nullptr;
		const double number = std::strtod( text, &end );
		if( end == text || *end != '\0' || !std::isfinite( number ) )
			return false;

		if( info->m_type == setting_type_t::integer ) {
			if( std::fabs( number - std::round( number ) ) > 1e-6 )
				return false;
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( number ) ) ) );
		}

		return changed( m_config.set_decimal( setting, static_cast< float >( number ) ) );
	}

	bool SettingsModel::step( setting_id_t setting, std::int32_t direction ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || direction == 0 )
			return false;

		if( info->m_type == setting_type_t::integer ) {
			const double next = std::clamp( static_cast< double >( m_config.integer( setting ) ) + ( direction < 0 ? -1.0 : 1.0 ), info->m_minimum, info->m_maximum );
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( next ) ) ) );
		}
		if( info->m_type != setting_type_t::decimal )
			return false;

		// onto the step grid from the minimum, so presses never leave 0.30000001.
		const double size  = decimal_step( info->m_minimum, info->m_maximum );
		const double steps = std::round( ( m_config.decimal( setting ) - info->m_minimum ) / size ) + ( direction < 0 ? -1.0 : 1.0 );
		const double next  = std::clamp( info->m_minimum + steps * size, info->m_minimum, info->m_maximum );

		return changed( m_config.set_decimal( setting, static_cast< float >( next ) ) );
	}

	bool SettingsModel::reset( setting_id_t setting ) {
		if( m_capturing == setting )
			m_capturing = invalid_setting;

		return changed( m_config.reset( setting ) );
	}

	bool SettingsModel::begin_capture( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::key )
			return false;

		m_capturing = setting;
		rebuild( );

		return true;
	}

	bool SettingsModel::capture_key( std::int32_t engine_code ) {
		if( !capturing( ) )
			return false;

		const setting_id_t setting = m_capturing;
		if( engine_code == key_escape ) {
			cancel_capture( );
			return false;
		}

		// keys the engine can't bind keep the editor waiting.
		if( !engine_key_name( engine_code ) )
			return false;

		m_capturing = invalid_setting;

		return changed( m_config.set_key( setting, engine_code ) );
	}

	void SettingsModel::cancel_capture( ) {
		m_capturing = invalid_setting;
		rebuild( );
	}

	bool SettingsModel::clear_key( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::key )
			return false;

		if( m_capturing == setting )
			m_capturing = invalid_setting;

		return changed( m_config.set_key( setting, key_none ) );
	}

	void SettingsModel::set_profile( config_profile_t profile ) {
		if( profile >= config_profile_t::count )
			return;

		m_config.set_profile( profile );
		m_config.save( );
		rebuild( );
	}
}
