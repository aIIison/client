// one row of the settings list: a heading, a setting with its value, its state, its menu and its tool.
#include "settings_model.h"

#include "settings_keys.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::settings {
	// -- headings --

	// name is what heading buttons and pictures are set by: a client section's shown name, a mod's
	// section's own.
	void SettingsModel::add_heading( row_kind_t kind, const char* label, const char* name, std::int32_t anchor ) {
		if( m_count >= max_rows )
			return;

		row_t& row   = m_rows[ m_count ];
		row          = { };
		row.m_id     = -1;
		row.m_index  = static_cast< std::int32_t >( m_count++ );
		row.m_anchor = anchor;
		row.m_kind   = static_cast< std::int32_t >( kind );
		copy_text( row.m_label, label );

		// its button, its picture and its note.
		for( const heading_button_t& button : m_buttons ) {
			if( button.m_label[ 0 ] && std::strcmp( button.m_section, name ) == 0 )
				copy_text( row.m_button, button.m_label );
		}

		for( const heading_image_t& image : m_images ) {
			if( image.m_source[ 0 ] && std::strcmp( image.m_section, name ) == 0 )
				copy_text( row.m_image, image.m_source );
		}

		if( m_heading_state )
			m_heading_state( m_heading_state_context, name, row.m_note, sizeof( row.m_note ) );
	}

	bool SettingsModel::set_heading_button( const char* section, const char* label ) {
		if( !section || !section[ 0 ] )
			return false;

		heading_button_t* free{ };

		// it has one already: its label changes.
		for( heading_button_t& button : m_buttons ) {
			if( button.m_label[ 0 ] && std::strcmp( button.m_section, section ) == 0 ) {
				copy_text( button.m_label, label ? label : "" );
				rebuild( );

				return true;
			}

			if( !button.m_label[ 0 ] && !free )
				free = &button;
		}

		// a new one, unless there is nothing to show.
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

		// it has one already: its picture changes.
		for( heading_image_t& image : m_images ) {
			if( image.m_source[ 0 ] && std::strcmp( image.m_section, section ) == 0 ) {
				copy_text( image.m_source, source ? source : "" );
				rebuild( );

				return true;
			}

			if( !image.m_source[ 0 ] && !free )
				free = &image;
		}

		// a new one, unless there is nothing to show.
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

		// a tool's row hides while it has nothing to do.
		const row_tool_t* tool = this->tool( setting );
		if( tool && tool->m_shown && !tool->m_shown( tool->m_context ) )
			return;

		row_t& row   = m_rows[ m_count ];
		row          = { };
		row.m_id     = static_cast< std::int32_t >( setting );
		row.m_index  = static_cast< std::int32_t >( m_count++ );
		row.m_anchor = -1;
		row.m_kind   = static_cast< std::int32_t >( row_kind_t::setting );
		row.m_type   = static_cast< std::int32_t >( info.m_type );
		copy_text( row.m_label, info.m_label );
		copy_text( row.m_description, info.m_description );

		// a row of buttons only shows no switch.
		if( buttons_only( setting ) )
			row.m_type = -1;

		fill_value( row, setting, info );

		// its state replaces the note under it, and may lock it.
		if( m_row_state ) {
			char note[ sizeof( row.m_note ) ]{ };
			row.m_locked = m_row_state( m_row_state_context, setting, note, sizeof( note ) );
			if( note[ 0 ] )
				copy_text( row.m_note, note );
		}

		// its menu, or a tool's buttons.
		if( m_row_menu && !tool )
			row.m_menu = m_row_menu( m_row_menu_context, setting, row.m_tag, sizeof( row.m_tag ) ) != 0;
		if( tool )
			fill_tool( row, *tool );

		// Reset shows only where it does something; a tool toggle has nothing to reset.
		const bool resettable = !row.m_locked && !( tool && tool->m_state );
		row.m_changed         = resettable && changed_from_default( setting );
		if( row.m_changed )
			mark_headings_changed( );
	}

	// the row's value as its control shows it.
	void SettingsModel::fill_value( row_t& row, setting_id_t setting, const setting_info_t& info ) const {
		switch( info.m_type ) {
		case setting_type_t::toggle:
			row.m_on = on( setting );
			if( row.m_type >= 0 )
				copy_text( row.m_value, row.m_on ? "On" : "Off" );

			break;

		case setting_type_t::integer:
		case setting_type_t::decimal:
			fill_number( row, setting, info );
			break;

		case setting_type_t::text: {
			copy_text( row.m_value, m_config.text( setting ) );

			// a colour's swatch.
			rgba_t swatch{ };
			bool   alpha{ };
			row.m_colour = colour( setting, swatch, alpha );
			if( row.m_colour )
				format_hex_colour( swatch, colour_format_t::rgba, row.m_swatch, sizeof( row.m_swatch ) );

			break;
		}

		case setting_type_t::choice: {
			// the label the dropdown shows.
			const char* label = choice_label( setting, current_choice( setting ) );
			copy_text( row.m_value, label ? label : "" );
			break;
		}

		case setting_type_t::key: {
			const std::int32_t code = m_config.key( setting );
			const char*        name = key_display_name( code );
			row.m_capturing         = m_capturing == setting;
			copy_text( row.m_value, name ? name : "Unknown key" );
			if( row.m_capturing )
				copy_text( row.m_value, "Press a key" );

			if( code != key_none )
				note_same_key( row, setting, code );

			break;
		}
		}
	}

	void SettingsModel::fill_number( row_t& row, setting_id_t setting, const setting_info_t& info ) const {
		row.m_number  = static_cast< float >( stored( setting ) );
		row.m_minimum = static_cast< float >( info.m_minimum );
		row.m_maximum = static_cast< float >( info.m_maximum );
		copy_text( row.m_value, value_text( info, row.m_number ) );

		const std::string minimum = value_text( info, info.m_minimum );
		const std::string maximum = value_text( info, info.m_maximum );
		std::snprintf( row.m_range, sizeof( row.m_range ), "%s to %s", minimum.c_str( ), maximum.c_str( ) );
	}

	// another key setting on the same key.
	void SettingsModel::note_same_key( row_t& row, setting_id_t setting, std::int32_t code ) const {
		const std::size_t count = m_config.count( );
		for( setting_id_t other = 0; other < count; ++other ) {
			const setting_info_t* other_info = m_config.info( other );
			if( other == setting || !other_info || other_info->m_type != setting_type_t::key )
				continue;

			if( m_config.key( other ) == code ) {
				row.m_conflict = true;
				std::snprintf( row.m_note, sizeof( row.m_note ), "Also bound to %s", other_info->m_label );
				return;
			}
		}
	}

	// a tool row's buttons and its note.
	void SettingsModel::fill_tool( row_t& row, const row_tool_t& tool ) const {
		row.m_tool = true;

		char* const icons[ max_row_actions ]{ row.m_action_icon0, row.m_action_icon1 };
		char* const tips[ max_row_actions ]{ row.m_action_tip0, row.m_action_tip1 };
		char* const labels[ max_row_actions ]{ row.m_action_label0, row.m_action_label1 };

		// each button's icon or label, and its tip.
		for( std::size_t index = 0; index < max_row_actions; ++index ) {
			const char* icon  = tool.m_icons[ index ];
			const char* label = tool.m_labels[ index ];
			const char* tip   = tool.m_tips[ index ];
			if( !icon && !label )
				break;

			if( icon )
				std::snprintf( icons[ index ], sizeof( row.m_action_icon0 ), "/p2sr/theme/icons/%s.tga", icon );

			copy_text( labels[ index ], sizeof( row.m_action_label0 ), label ? label : "" );
			copy_text( tips[ index ], sizeof( row.m_action_tip0 ), tip ? tip : "" );
			row.m_actions = static_cast< std::int32_t >( index + 1 );
		}

		// the second one only while it has something to do.
		if( row.m_actions > 1 && tool.m_second_shown && !tool.m_second_shown( tool.m_context ) )
			row.m_actions = 1;

		if( !tool.m_note )
			return;

		const char* note = tool.m_note( tool.m_context );
		if( note && note[ 0 ] )
			copy_text( row.m_note, note );
	}

	// a heading's Reset section shows when a row under it can be reset: the last row's section and
	// owner.
	void SettingsModel::mark_headings_changed( ) {
		bool section = false;
		for( std::size_t index = m_count - 1; index-- > 0; ) {
			row_t& above = m_rows[ index ];
			if( above.is( row_kind_t::section ) && !section ) {
				above.m_changed = true;
				section         = true;
			}

			if( above.is( row_kind_t::owner ) ) {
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
			return static_cast< float >( stored( setting ) ) != static_cast< float >( info->m_default );

		default:
			return stored( setting ) != info->m_default;
		}
	}

	// -- a row's state and menu --

	bool SettingsModel::locked( setting_id_t setting ) const {
		char note[ sizeof( row_t::m_note ) ]{ };
		return m_row_state && m_row_state( m_row_state_context, setting, note, sizeof( note ) );
	}

	std::uint32_t SettingsModel::offers( setting_id_t setting ) const {
		char tag[ sizeof( row_t::m_tag ) ]{ };
		return offers( setting, tag, sizeof( tag ) );
	}

	std::uint32_t SettingsModel::offers( setting_id_t setting, char* tag, std::size_t size ) const {
		if( !tag || size == 0 )
			return 0;

		tag[ 0 ] = '\0';
		return m_row_menu ? m_row_menu( m_row_menu_context, setting, tag, size ) : 0;
	}

	// -- the tools' rows --

	bool SettingsModel::set_row_tool( const row_tool_t& tool ) {
		if( !tool.m_setting )
			return false;

		// again for the same setting replaces it.
		for( std::size_t index = 0; index < m_tool_count; ++index ) {
			if( std::strcmp( m_tools[ index ].m_setting, tool.m_setting ) == 0 ) {
				m_tools[ index ] = tool;
				rebuild( );

				return true;
			}
		}

		if( m_tool_count >= m_tools.size( ) )
			return false;

		m_tools[ m_tool_count++ ] = tool;
		rebuild( );

		return true;
	}

	// one with no state and no buttons is a plain row.
	const row_tool_t* SettingsModel::tool( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		for( std::size_t index = 0; info && index < m_tool_count; ++index ) {
			const row_tool_t& tool = m_tools[ index ];
			if( std::strcmp( tool.m_setting, info->m_name ) != 0 )
				continue;

			const bool used = tool.m_state || tool.m_icons[ 0 ] || tool.m_labels[ 0 ];
			return used ? &tool : nullptr;
		}

		return nullptr;
	}

	bool SettingsModel::act( setting_id_t setting, std::int32_t action ) {
		const row_tool_t* tool = this->tool( setting );
		if( !tool || !tool->m_act || locked( setting ) )
			return false;
		if( action < 0 || action >= static_cast< std::int32_t >( max_row_actions ) )
			return false;

		// a toggle's action is 0; a button's is its index, when it has one.
		const bool toggles = action == 0 && tool->m_state;
		if( !toggles && !tool->m_icons[ action ] && !tool->m_labels[ action ] )
			return false;
		if( action == 1 && tool->m_second_shown && !tool->m_second_shown( tool->m_context ) )
			return false;

		tool->m_act( tool->m_context, action );
		rebuild( );

		return true;
	}

	bool SettingsModel::on( setting_id_t setting ) const {
		const row_tool_t* tool = this->tool( setting );
		return tool && tool->m_state ? tool->m_state( tool->m_context ) : stored( setting ) != 0.0;
	}

	bool SettingsModel::buttons_only( setting_id_t setting ) const {
		const setting_info_t* info = m_config.info( setting );
		const row_tool_t*     tool = this->tool( setting );

		if( !info || !tool )
			return false;

		return !tool->m_state && info->m_type == setting_type_t::toggle;
	}

	bool SettingsModel::tools_changed( ) const {
		// a row that comes or goes.
		for( std::size_t index = 0; index < m_tool_count; ++index ) {
			const row_tool_t& tool = m_tools[ index ];
			if( tool.m_shown && tool.m_shown( tool.m_context ) != m_tool_shown[ index ] )
				return true;
		}

		// one whose state, buttons or note changed.
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( tool_changed( m_rows[ index ] ) )
				return true;
		}

		return false;
	}

	bool SettingsModel::tool_changed( const row_t& row ) const {
		const bool        used = row.m_tool && row.is( row_kind_t::setting );
		const row_tool_t* tool = used ? this->tool( static_cast< setting_id_t >( row.m_id ) ) : nullptr;
		if( !tool )
			return false;

		if( tool->m_state && tool->m_state( tool->m_context ) != row.m_on )
			return true;

		// its second button came or went.
		const bool second = tool->m_icons[ 1 ] || tool->m_labels[ 1 ];
		if( tool->m_second_shown && second && tool->m_second_shown( tool->m_context ) != ( row.m_actions > 1 ) )
			return true;

		if( !tool->m_note )
			return false;

		const char* note = tool->m_note( tool->m_context );
		return std::strcmp( note ? note : "", row.m_note ) != 0;
	}
}
