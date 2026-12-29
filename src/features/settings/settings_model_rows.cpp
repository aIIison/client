#include "settings_model.h"

#include "elements/number_steps.h"
#include "row_steps.h"
#include "settings_keys.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>

// one row of the settings list: a heading, a setting with its value, its state, its menu and its tool.
namespace p2sr::settings {
	// -- headings --

	// name is what a heading's button and note go by: a client section's id, a mod's section's own.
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
		copy_text( row.m_name, name );

		// its button and its note.
		for( const heading_button_t& button : m_buttons ) {
			if( button.m_label[ 0 ] && std::strcmp( button.m_section, name ) == 0 )
				copy_text( row.m_button, button.m_label );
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

	void SettingsModel::set_row_image( const char* setting, const char* source ) {
		m_image_setting = setting ? setting : "";
		m_image_source  = source ? source : "";
		rebuild( );
	}

	// the row that opens and closes the rows after it.
	void SettingsModel::add_fold( const std::string& section, const char* names, bool open ) {
		if( m_count >= max_rows )
			return;

		// its section is the last one added.
		const auto id  = fold_row_base + static_cast< setting_id_t >( m_section_count - 1 );
		row_t&     row = m_rows[ m_count ];
		row            = { };
		row.m_id       = static_cast< std::int32_t >( id );
		row.m_index    = static_cast< std::int32_t >( m_count++ );
		row.m_anchor   = -1;
		row.m_place    = -1;
		row.m_kind     = static_cast< std::int32_t >( row_kind_t::fold );
		row.m_type     = -1;
		row.m_on       = open;

		copy_text( row.m_name, section );
		copy_text( row.m_label, "Advanced" );
		copy_text( row.m_description, names ? names : "" );
	}

	// -- a setting's row --

	void SettingsModel::add_listed( const listed_row_t& listed ) {
		if( m_count >= max_rows )
			return;

		row_t& row   = m_rows[ m_count ];
		row          = { };
		row.m_id     = static_cast< std::int32_t >( listed.m_id );
		row.m_index  = static_cast< std::int32_t >( m_count++ );
		row.m_anchor = -1;
		row.m_kind   = static_cast< std::int32_t >( row_kind_t::setting );
		row.m_slider = listed.m_shown_as == shown_as_t::slider || listed.m_shown_as == shown_as_t::advanced_slider;

		row.m_favourite = favourite( listed.m_id );

		// a game option, or a setting.
		if( game_row( listed.m_id ) )
			add_game_row( row, listed.m_id );
		else
			add_setting( row, listed.m_id, *m_config.info( listed.m_id ) );

		value_row_t number{ };
		if( row.m_slider && number_row( listed.m_id, number ) )
			row.m_along = static_cast< float >(
			    slider_place( number.m_value, row_steps( number.m_name ), number.m_minimum, number.m_maximum ) );

		if( row.m_changed )
			mark_headings_changed( );
	}

	void SettingsModel::add_game_row( row_t& row, setting_id_t id ) {
		m_game_rows->fill_row( option_of( id ), row );

		// its values by place are those of the setting the client keeps it in.
		const setting_id_t place = place_setting( id );
		row.m_place              = place == invalid_setting ? -1 : static_cast< std::int32_t >( place );
		row.m_menu               = offers( id, row.m_tag, sizeof( row.m_tag ) ) != 0;
	}

	setting_id_t SettingsModel::place_setting( setting_id_t row ) const {
		if( !game_row( row ) )
			return m_config.info( row ) ? row : invalid_setting;

		const char* kept = m_game_rows ? m_game_rows->kept_setting( option_of( row ) ) : nullptr;
		return kept ? m_config.find( kept ) : invalid_setting;
	}

	void SettingsModel::add_setting( row_t& row, setting_id_t setting, const setting_info_t& info ) {
		const row_tool_t* tool = this->tool( setting );
		row.m_type             = static_cast< std::int32_t >( info.m_type );
		row.m_place            = static_cast< std::int32_t >( setting );
		copy_text( row.m_label, info.m_label );
		copy_text( row.m_description, info.m_description );

		// a row of buttons only shows no switch.
		if( buttons_only( setting ) )
			row.m_type = -1;

		fill_value( row, setting, info );

		// a value that goes back when the game restarts says so.
		if( m_session && m_session->session( setting ) )
			copy_text( row.m_mark, "This session" );
		if( m_image_setting == info.m_name )
			copy_text( row.m_image, m_image_source );

		// its state replaces the note under it, and may lock it.
		if( m_row_state ) {
			char note[ sizeof( row.m_note ) ]{ };
			row.m_locked = m_row_state( m_row_state_context, setting, note, sizeof( note ) );
			if( note[ 0 ] )
				copy_text( row.m_note, note );
		}

		// its menu, or a tool's buttons; both when they stand beside its own switch.
		if( m_row_menu && ( !tool || tool->m_beside ) )
			row.m_menu = m_row_menu( m_row_menu_context, setting, row.m_tag, sizeof( row.m_tag ) ) != 0;
		if( can_be_favourite( setting ) )
			row.m_menu = true;
		if( tool )
			fill_tool( row, *tool );

		// Reset shows only where it does something; a tool toggle has nothing to reset.
		row.m_changed = !row.m_locked && !( tool && tool->m_state ) && changed_from_default( setting );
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
			copy_text( row.m_value, choice_label( setting, current_choice( setting ) ) );
			break;
		}

		case setting_type_t::key: {
			const std::int32_t code = m_config.key( setting );
			const char*        name = key_display_name( code );
			row.m_capturing         = m_capturing == setting;
			copy_text( row.m_value, name ? name : "Unknown key" );
			if( row.m_capturing )
				copy_text( row.m_value, "Press a key" );

			if( code != sdk::KEY_NONE )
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
		row.m_tool_note  = note && note[ 0 ];
		if( row.m_tool_note )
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
		// a game option's row says so itself.
		if( game_row( setting ) && m_game_rows ) {
			row_t row{ };
			m_game_rows->fill_row( option_of( setting ), row );
			return row.m_changed;
		}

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

		std::uint32_t star{ };
		if( can_be_favourite( setting ) )
			star = favourite( setting ) ? row_offer::remove_favourite : row_offer::add_favourite;

		// a game option: two values for a key, and values by place where the client keeps it.
		if( game_row( setting ) ) {
			value_row_t         number{ };
			const setting_id_t  kept     = place_setting( setting );
			const bool          bindable = m_game_rows && m_game_rows->value_row( option_of( setting ), number );
			const std::uint32_t places   = kept == invalid_setting ? 0 : offers( kept, tag, size ) & row_offer::places;

			return star | places | ( bindable ? row_offer::value_bind : 0 );
		}

		return star | ( m_row_menu ? m_row_menu( m_row_menu_context, setting, tag, size ) : 0 );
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
		// a game option and an Advanced row have no setting: as they show.
		if( game_row( setting ) || fold_row( setting ) ) {
			const std::int32_t row = row_of_setting( setting );
			return row >= 0 && m_rows[ static_cast< std::size_t >( row ) ].m_on;
		}

		const row_tool_t* tool = this->tool( setting );
		return tool && tool->m_state ? tool->m_state( tool->m_context ) : stored( setting ) != 0.0;
	}

	bool SettingsModel::buttons_only( setting_id_t setting ) const {
		const setting_info_t* info = m_config.info( setting );
		const row_tool_t*     tool = this->tool( setting );

		if( !info || !tool )
			return false;

		return !tool->m_state && !tool->m_beside && info->m_type == setting_type_t::toggle;
	}

	bool SettingsModel::tools_changed( ) const {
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

		// without one the row keeps its own.
		const char* note = tool->m_note( tool->m_context );
		if( !note || !note[ 0 ] )
			return row.m_tool_note;

		// as the row shows it, cut to its length.
		char shown[ sizeof( row.m_note ) ]{ };
		copy_text( shown, note );

		return std::strcmp( shown, row.m_note ) != 0;
	}
}
