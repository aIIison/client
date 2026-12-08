#include "settings_model.h"

#include "feature_settings.h"
#include "hud/hud_layout.h"
#include "number_steps.h"
#include "settings_keys.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace p2sr::settings {
	namespace {
		constexpr const char* client_owner    = "client";
		constexpr const char* default_section = "General";
		// sections in the order the navigation lists them, related ones
		// together: running a chamber or a run first, then what you see
		// and keep, then the menus. any other section follows in the order
		// its first setting was added.
		constexpr const char* section_order[]{ "Timer", "Challenge mode", "Fullgame", "Practice", "Triggers", "HUD", "Portal gun", "Demos", "Leaderboards", "Menu", "Console", "Fixes", "Performance" };
		// a number steps by the smallest of these that crosses its range in
		// at most max_steps presses; a whole number by at least 1. a wide
		// range (a rate up to 1000) also takes a typed value.
		constexpr double number_steps[]{ 0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0 };
		constexpr double max_steps = 30.0;
		// decimals are shown with two places.
		constexpr double finest_decimal = 0.01;

		double number_step( double minimum, double maximum, bool whole ) noexcept {
			for( const double step : number_steps ) {
				if( ( !whole || step >= 1.0 ) && ( maximum - minimum ) / step <= max_steps )
					return step;
			}

			return whole ? std::ceil( ( maximum - minimum ) / max_steps ) : ( maximum - minimum ) / max_steps;
		}

		// a choice setting's list as offered now: up to the first null id.
		std::size_t offered_count( const setting_info_t& info ) noexcept {
			std::size_t count = 0;
			while( count < info.m_choice_count && info.m_choices[ count ].m_id )
				++count;
			return count;
		}

		// where id sits in that list; the first entry if it isn't there.
		std::size_t choice_index( const setting_info_t& info, const char* id ) noexcept {
			const std::size_t count = offered_count( info );
			for( std::size_t index = 0; index < count; ++index )
				if( std::strcmp( info.m_choices[ index ].m_id, id ) == 0 )
					return index;
			return 0;
		}

		// a client section shown under another name: the Triggers page has
		// the trigger sets, so the section of switches for them isn't a
		// second "Triggers" in the navigation (#872).
		const char* section_label( const std::string& section ) noexcept {
			return section == "Triggers" ? "Trigger tools" : section.c_str( );
		}

		const char* section_of( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : default_section;
		}

		std::size_t section_rank( const std::string& section ) noexcept {
			std::size_t rank = 0;
			while( rank < std::size( section_order ) && section != section_order[ rank ] )
				++rank;
			return rank;
		}

		// a decimal setting's value in its range, as the float the config
		// stores: one that rounds past an end (a maximum of 0.1) steps back in.
		float decimal_in_range( double value, const setting_info_t& info ) noexcept {
			float decimal = static_cast< float >( std::clamp( value, info.m_minimum, info.m_maximum ) + 0.0 );  // + 0.0: a typed -0 is 0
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

	bool SettingsModel::listed( const setting_info_t& info ) noexcept {
		// the client's keys are game binds on the Binds page (#424); its
		// old key settings stay only to move a player's keys there.
		if( info.m_type == setting_type_t::key && info.m_owner && std::strcmp( info.m_owner, client_owner ) == 0 )
			return false;

		return info.m_name && !std::strchr( info.m_name, '.' ) && !hud::single_layout_setting( info.m_name ) &&
		       std::strcmp( info.m_name, hud::old_inputs_hold_setting ) != 0;
	}

	// a mod's name from its manifest: the label of its switch on the Mods
	// page, "mods.<id>" (ModLoader's add_switch); its id until it has one.
	const char* SettingsModel::owner_label( const std::string& owner ) const {
		if( owner == client_owner )
			return "Client";

		const setting_info_t* info = m_config.info( m_config.find( ( "mods." + owner ).c_str( ) ) );
		return info && info->m_label && info->m_label[ 0 ] ? info->m_label : owner.c_str( );
	}

	void SettingsModel::add_heading( row_kind_t kind, const char* label ) {
		if( m_count >= max_rows )
			return;

		row_t& row  = m_rows[ m_count ];
		row         = { };
		row.m_id    = -1;
		row.m_index = static_cast< std::int32_t >( m_count++ );
		row.m_kind  = static_cast< std::int32_t >( kind );
		copy_text( row.m_label, label );
		for( const heading_button_t& button : m_buttons ) {
			if( button.m_label[ 0 ] && std::strcmp( button.m_section, label ) == 0 )
				copy_text( row.m_button, button.m_label );
		}
		for( const heading_image_t& image : m_images ) {
			if( image.m_source[ 0 ] && std::strcmp( image.m_section, label ) == 0 )
				copy_text( row.m_image, image.m_source );
		}
	}

	bool SettingsModel::set_heading_button( const char* section, const char* label ) {
		if( !section || !section[ 0 ] )
			return false;

		heading_button_t* free{ };
		for( heading_button_t& button : m_buttons ) {
			if( button.m_label[ 0 ] && std::strcmp( button.m_section, section ) == 0 ) {
				copy_text( button.m_label, label ? label : "" );
				rebuild( );
				return true;
			}
			if( !button.m_label[ 0 ] && !free )
				free = &button;
		}
		if( !label || !label[ 0 ] )
			return true;
		if( !free )
			return false;

		copy_text( free->m_section, section );
		copy_text( free->m_label, label );
		rebuild( );
		return true;
	}

	bool SettingsModel::set_heading_image( const char* section, const char* source ) {
		if( !section || !section[ 0 ] )
			return false;

		heading_image_t* free{ };
		for( heading_image_t& image : m_images ) {
			if( image.m_source[ 0 ] && std::strcmp( image.m_section, section ) == 0 ) {
				copy_text( image.m_source, source ? source : "" );
				rebuild( );
				return true;
			}
			if( !image.m_source[ 0 ] && !free )
				free = &image;
		}
		if( !source || !source[ 0 ] )
			return true;
		if( !free )
			return false;

		copy_text( free->m_section, section );
		copy_text( free->m_source, source );
		rebuild( );
		return true;
	}

	void SettingsModel::add_setting( setting_id_t setting, const setting_info_t& info ) {
		if( m_count >= max_rows )
			return;

		row_t& row  = m_rows[ m_count ];
		row         = { };
		row.m_id    = static_cast< std::int32_t >( setting );
		row.m_index = static_cast< std::int32_t >( m_count++ );
		row.m_kind  = static_cast< std::int32_t >( row_kind_t::setting );
		row.m_type  = static_cast< std::int32_t >( info.m_type );
		copy_text( row.m_label, info.m_label );
		copy_text( row.m_description, info.m_description );

		switch( info.m_type ) {
		case setting_type_t::toggle:
			row.m_on = m_config.saved( setting ) != 0.0;
			copy_text( row.m_value, row.m_on ? "On" : "Off" );
			break;

		case setting_type_t::integer:
		case setting_type_t::decimal: {
			const bool whole = info.m_type == setting_type_t::integer;
			row.m_number     = static_cast< float >( m_config.saved( setting ) );
			row.m_minimum    = static_cast< float >( info.m_minimum );
			row.m_maximum    = static_cast< float >( info.m_maximum );
			row.m_step       = static_cast< float >( number_step( info.m_minimum, info.m_maximum, whole ) );
			format_number( row.m_value, row.m_number, whole );

			char minimum[ 24 ]{ }, maximum[ 24 ]{ };
			format_number( minimum, info.m_minimum, whole );
			format_number( maximum, info.m_maximum, whole );
			std::snprintf( row.m_range, sizeof( row.m_range ), "%s to %s", minimum, maximum );
			break;
		}

		case setting_type_t::text:
			copy_text( row.m_value, m_config.text( setting ) );
			break;

		case setting_type_t::choice: {
			// the label the dropdown shows.
			const char* label = choice_label( setting, current_choice( setting ) );
			copy_text( row.m_value, label ? label : "" );
			break;
		}

		case setting_type_t::key: {
			const std::int32_t code = m_config.key( setting );
			row.m_capturing         = m_capturing == setting;
			const char* name        = key_display_name( code );
			copy_text( row.m_value, row.m_capturing ? "Press a key" : name ? name
			                                                               : "Unknown key" );

			// another key setting on the same key.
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

		if( m_row_state ) {
			char note[ sizeof( row.m_note ) ]{ };
			row.m_locked = m_row_state( m_row_state_context, setting, note, sizeof( note ) );
			if( note[ 0 ] )
				copy_text( row.m_note, note );
		}
		if( m_row_menu )
			row.m_menu = m_row_menu( m_row_menu_context, setting, row.m_tag, sizeof( row.m_tag ) ) != 0;

		// Reset shows only where it does something; a heading's Reset section
		// does when a row under it would.
		row.m_changed = !row.m_locked && changed_from_default( setting );
		bool section  = false;
		for( std::size_t index = m_count - 1; row.m_changed && index-- > 0; ) {
			row_t& above = m_rows[ index ];
			if( above.m_kind == static_cast< std::int32_t >( row_kind_t::section ) && !section ) {
				above.m_changed = true;
				section         = true;
			}
			if( above.m_kind == static_cast< std::int32_t >( row_kind_t::owner ) ) {
				above.m_changed = true;
				break;
			}
		}
	}

	bool SettingsModel::changed_from_default( setting_id_t setting ) const {
		const setting_info_t* info = m_config.info( setting );
		if( !info )
			return false;

		switch( info->m_type ) {
		case setting_type_t::text:
		case setting_type_t::choice:
			return std::strcmp( m_config.text( setting ), info->m_default_text ? info->m_default_text : "" ) != 0;
		case setting_type_t::key:
			return m_config.key( setting ) != static_cast< std::int32_t >( info->m_default );
		case setting_type_t::decimal:
			return static_cast< float >( m_config.saved( setting ) ) != static_cast< float >( info->m_default );
		default:
			return m_config.saved( setting ) != info->m_default;
		}
	}

	bool SettingsModel::locked( setting_id_t setting ) const {
		char note[ sizeof( row_t::m_note ) ]{ };
		return m_row_state && m_row_state( m_row_state_context, setting, note, sizeof( note ) );
	}

	std::uint32_t SettingsModel::offers( setting_id_t setting ) const {
		char tag[ sizeof( row_t::m_tag ) ]{ };
		return m_row_menu ? m_row_menu( m_row_menu_context, setting, tag, sizeof( tag ) ) : 0;
	}

	std::vector< std::string > SettingsModel::sections_of( const std::string& owner ) const {
		// in the order their first setting was added, then by section_order.
		std::vector< std::string > sections;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && owner == info->m_owner && listed( *info ) &&
			    std::find( sections.begin( ), sections.end( ), section_of( *info ) ) == sections.end( ) )
				sections.emplace_back( section_of( *info ) );
		}
		std::stable_sort( sections.begin( ), sections.end( ), []( const std::string& left, const std::string& right ) {
			return section_rank( left ) < section_rank( right );
		} );

		return sections;
	}

	void SettingsModel::add_settings( const std::string& owner, const std::string& section ) {
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && owner == info->m_owner && section == section_of( *info ) && listed( *info ) )
				add_setting( setting, *info );
		}
	}

	void SettingsModel::build_sections( ) {
		// the owners in order: the client first, then each mod by id.
		std::vector< std::string > owners;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && listed( *info ) && std::find( owners.begin( ), owners.end( ), info->m_owner ) == owners.end( ) )
				owners.emplace_back( info->m_owner );
		}
		std::sort( owners.begin( ), owners.end( ), []( const std::string& left, const std::string& right ) {
			if( ( left == client_owner ) != ( right == client_owner ) )
				return left == client_owner;
			return left < right;
		} );

		// each of the client's sections, then each mod as one entry.
		m_section_count = 0;
		const auto add  = [ this ]( const std::string& owner, const std::string& section, const std::string& label ) {
            if( m_section_count >= max_sections )
                return;

            section_t& entry = m_sections[ m_section_count ];
            entry.m_index    = static_cast< std::int32_t >( m_section_count );
            copy_text( entry.m_label, label.c_str( ) );
            m_keys[ m_section_count++ ] = { owner, section };
		};
		for( const std::string& owner : owners ) {
			if( owner != client_owner ) {
				add( owner, { }, owner_label( owner ) );
				continue;
			}

			for( const std::string& section : sections_of( owner ) )
				add( owner, section, section_label( section ) );
		}

		// the selection by name; the first section when it's gone.
		m_selected = 0;
		for( std::size_t index = 0; index < m_section_count; ++index ) {
			if( m_keys[ index ].m_owner == m_selection.m_owner && m_keys[ index ].m_section == m_selection.m_section )
				m_selected = static_cast< std::int32_t >( index );
		}
		if( m_section_count > 0 )
			m_selection = m_keys[ static_cast< std::size_t >( m_selected ) ];
	}

	void SettingsModel::rebuild( ) {
		build_sections( );
		m_count = 0;

		// the selected section under its name; a mod under its name, with its
		// sections as headings.
		if( m_section_count == 0 )
			return;

		const section_key_t& key = m_keys[ static_cast< std::size_t >( m_selected ) ];
		if( !key.m_section.empty( ) ) {
			add_heading( row_kind_t::owner, section_label( key.m_section ) );
			add_settings( key.m_owner, key.m_section );
			mark_focus( );
			return;
		}

		add_heading( row_kind_t::owner, owner_label( key.m_owner ) );
		for( const std::string& section : sections_of( key.m_owner ) ) {
			add_heading( row_kind_t::section, section.c_str( ) );
			add_settings( key.m_owner, section );
		}
		mark_focus( );
	}

	bool SettingsModel::select( std::size_t section ) {
		if( section >= m_section_count )
			return false;

		m_selection = m_keys[ section ];
		rebuild( );

		return true;
	}

	bool SettingsModel::reveal( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || !listed( *info ) )
			return false;

		for( std::size_t index = 0; index < m_section_count; ++index ) {
			const section_key_t& key = m_keys[ index ];
			if( key.m_owner == info->m_owner && ( key.m_section.empty( ) || key.m_section == section_of( *info ) ) )
				return select( index );
		}

		return false;
	}

	void SettingsModel::search_entries( search_add_fn_t add, void* sink ) const {
		for( std::size_t index = 0; index < m_section_count; ++index ) {
			const section_key_t&             key      = m_keys[ index ];
			const std::vector< std::string > sections = key.m_section.empty( ) ? sections_of( key.m_owner ) : std::vector< std::string >{ key.m_section };
			for( const std::string& section : sections ) {
				for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
					const setting_info_t* info = m_config.info( setting );
					if( !info || key.m_owner != info->m_owner || section != section_of( *info ) || !listed( *info ) )
						continue;

					add( sink, { info->m_label, info->m_description, m_sections[ index ].m_label, info->m_name, static_cast< std::int32_t >( index ), static_cast< std::int32_t >( setting ) } );
				}
			}
		}
	}

	bool SettingsModel::changed( bool result ) {
		if( result )
			m_config.save( );
		rebuild( );

		return result;
	}

	bool SettingsModel::toggle( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::toggle || locked( setting ) )
			return false;

		return changed( m_config.set_toggle( setting, m_config.saved( setting ) == 0.0 ) );
	}

	bool SettingsModel::set_value( setting_id_t setting, const char* text ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || !text || locked( setting ) )
			return false;

		// a choice takes its id; the config refuses one it doesn't offer.
		if( info->m_type == setting_type_t::text || info->m_type == setting_type_t::choice )
			return changed( m_config.set_text( setting, text ) );
		if( info->m_type != setting_type_t::integer && info->m_type != setting_type_t::decimal )
			return false;

		// numbers arrive as typed once the edit ends ("3", "-0.5", "0."):
		// kept in range, and a whole number rounded. text that isn't a
		// number ("", "-") changes nothing, and the field shows the value again.
		double number{ };
		if( !parse_decimal( text, number ) )
			return false;

		if( info->m_type == setting_type_t::integer )
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( std::clamp( number, info->m_minimum, info->m_maximum ) ) ) ) );

		return changed( m_config.set_decimal( setting, decimal_in_range( number, *info ) ) );
	}

	std::size_t SettingsModel::choice_count( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		return info && info->m_type == setting_type_t::choice ? offered_count( *info ) : 0;
	}

	const char* SettingsModel::choice_label( setting_id_t setting, std::size_t index ) const noexcept {
		if( index >= choice_count( setting ) )
			return nullptr;

		const setting_choice_t& choice = m_config.info( setting )->m_choices[ index ];
		return choice.m_label ? choice.m_label : choice.m_id;
	}

	std::size_t SettingsModel::current_choice( setting_id_t setting ) const noexcept {
		return choice_count( setting ) > 0 ? choice_index( *m_config.info( setting ), m_config.text( setting ) ) : 0;
	}

	bool SettingsModel::choose( setting_id_t setting, std::size_t index ) {
		if( index >= choice_count( setting ) || locked( setting ) )
			return false;

		return changed( m_config.set_text( setting, m_config.info( setting )->m_choices[ index ].m_id ) );
	}

	bool SettingsModel::step( setting_id_t setting, double steps ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || steps == 0.0 || locked( setting ) )
			return false;

		// a choice moves to the previous or next one, wrapping around.
		if( info->m_type == setting_type_t::choice ) {
			const std::size_t count = choice_count( setting );
			if( count == 0 )
				return false;

			const std::size_t index = current_choice( setting );
			return choose( setting, steps < 0.0 ? ( index + count - 1 ) % count : ( index + 1 ) % count );
		}

		const bool whole = info->m_type == setting_type_t::integer;
		if( !whole && info->m_type != setting_type_t::decimal )
			return false;

		// a row with its own list of values (#788) walks it.
		std::size_t         listed{ };
		const double* const values = row_steps( info->m_name, listed );
		if( whole && values ) {
			const double next = std::clamp( listed_step( m_config.saved( setting ), steps, values, listed ), info->m_minimum, info->m_maximum );
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( next ) ) ) );
		}

		const double size = number_step( info->m_minimum, info->m_maximum, whole );
		const double next = std::clamp( stepped( m_config.saved( setting ), steps, info->m_minimum, size, whole ? 1.0 : finest_decimal ), info->m_minimum, info->m_maximum );
		if( whole )
			return changed( m_config.set_integer( setting, static_cast< std::int32_t >( std::lround( next ) ) ) );

		return changed( m_config.set_decimal( setting, decimal_in_range( next, *info ) ) );
	}

	bool SettingsModel::reset( setting_id_t setting ) {
		if( locked( setting ) )
			return false;
		if( m_capturing == setting )
			m_capturing = invalid_setting;

		return changed( m_config.reset( setting ) );
	}

	bool SettingsModel::reset_section( std::size_t heading ) {
		if( heading >= m_count || m_rows[ heading ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
			return false;

		// its rows run to the next heading of its level or above.
		const std::int32_t           level = m_rows[ heading ].m_kind;
		std::vector< setting_id_t > settings;
		for( std::size_t index = heading + 1; index < m_count && m_rows[ index ].m_kind > level; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) && row.m_changed )
				settings.push_back( static_cast< setting_id_t >( row.m_id ) );
		}
		if( settings.empty( ) )
			return false;

		m_capturing = invalid_setting;
		bool reset  = false;
		for( const setting_id_t setting : settings )
			reset = m_config.reset( setting ) || reset;
		return changed( reset );
	}

	std::int32_t SettingsModel::row_of_setting( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; setting != invalid_setting && index < m_count; ++index ) {
			if( m_rows[ index ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) && static_cast< setting_id_t >( m_rows[ index ].m_id ) == setting )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void SettingsModel::mark_focus( ) {
		const std::int32_t focused = m_focus_shown ? row_of_setting( m_focus ) : -1;
		for( std::size_t index = 0; index < m_count; ++index )
			m_rows[ index ].m_focused = static_cast< std::int32_t >( index ) == focused;
	}

	bool SettingsModel::focus_edge( std::int32_t direction ) {
		for( std::size_t step = 0; step < m_count; ++step ) {
			const row_t& row = m_rows[ direction < 0 ? step : m_count - 1 - step ];
			if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) ) {
				set_focus( static_cast< setting_id_t >( row.m_id ), true );
				return true;
			}
		}

		return false;
	}

	bool SettingsModel::move_focus( std::int32_t direction ) {
		const std::int32_t at = row_of_setting( m_focus );
		if( at < 0 )
			return focus_edge( -1 );

		// the keyboard's first press shows where it is before it moves.
		if( !m_focus_shown ) {
			set_focus( m_focus, true );
			return true;
		}

		for( std::int32_t index = at + ( direction < 0 ? -1 : 1 ); index >= 0 && index < static_cast< std::int32_t >( m_count ); index += direction < 0 ? -1 : 1 ) {
			const row_t& row = m_rows[ static_cast< std::size_t >( index ) ];
			if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) ) {
				set_focus( static_cast< setting_id_t >( row.m_id ), true );
				return true;
			}
		}

		return false;
	}

	void SettingsModel::set_focus( setting_id_t setting, bool shown ) {
		m_focus       = setting;
		m_focus_shown = shown && setting != invalid_setting;
		mark_focus( );
	}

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
		if( !info || info->m_type != setting_type_t::key || locked( setting ) )
			return false;

		if( m_capturing == setting )
			m_capturing = invalid_setting;

		return changed( m_config.set_key( setting, key_none ) );
	}
}
