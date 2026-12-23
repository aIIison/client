#include "settings_model.h"

#include "feature_settings.h"
#include "elements/number_steps.h"
#include "row_steps.h"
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
		constexpr const char* client_owner = "client";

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

		// a mod's section as it names it.
		const char* section_of( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : "General";
		}

		// a decimal setting's value in its range, as the float the config
		// stores: one that rounds past an end (a maximum of 0.1) steps back in.
		float decimal_in_range( double value, const setting_info_t& info ) noexcept {
			float decimal = static_cast< float >( std::clamp( value, info.m_minimum, info.m_maximum ) +
			                                      0.0 );  // + 0.0: a typed -0 is 0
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

	SettingsModel::SettingsModel( Config& config, bool game_pages ) : m_config( config ), m_game_pages( game_pages ) {
	}

	bool SettingsModel::listed( const setting_info_t& info ) noexcept {
		if( info.m_store == setting_store_t::state )
			return false;

		// the client's keys are game binds on the Controls page; its
		// old key settings stay only to move a player's keys there.
		if( info.m_type == setting_type_t::key && info.m_owner && std::strcmp( info.m_owner, client_owner ) == 0 )
			return false;

		// a choice that offers nothing here has no row: e.g. NVIDIA Reflex on
		// a GPU without it (core/latency_rows.h).
		if( info.m_type == setting_type_t::choice && offered_count( info ) == 0 )
			return false;

		// a row a group's row stands for shows through that row, a
		// held row as a key row on Controls.
		return info.m_name && !std::strchr( info.m_name, '.' ) && !FeatureSettings::grouped( info.m_name ) &&
		       !FeatureSettings::held_row( info.m_name );
	}

	// a mod's name from its manifest: the label of its switch on the Mods
	// page, "mods.<id>" (ModLoader's add_switch); its id until it has one.
	const char* SettingsModel::owner_label( const std::string& owner ) const {
		if( owner == client_owner )
			return "Client";

		const setting_info_t* info = m_config.info( m_config.find( ( "mods." + owner ).c_str( ) ) );
		return info && info->m_label && info->m_label[ 0 ] ? info->m_label : owner.c_str( );
	}

	// name is what heading buttons and pictures are set by: a client
	// section's shown name, a mod's section's own.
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

		if( m_row_state ) {
			char note[ sizeof( row.m_note ) ]{ };
			row.m_locked = m_row_state( m_row_state_context, setting, note, sizeof( note ) );
			if( note[ 0 ] )
				copy_text( row.m_note, note );
		}

		if( m_row_menu && !tool )
			row.m_menu = m_row_menu( m_row_menu_context, setting, row.m_tag, sizeof( row.m_tag ) ) != 0;
		if( tool )
			fill_tool( row, *tool );

		// Reset shows only where it does something. A tool toggle has nothing
		// to reset.
		row.m_changed = !row.m_locked && !( tool && tool->m_state ) && changed_from_default( setting );
		if( row.m_changed )
			mark_headings_changed( );
	}

	// the row's value as its control shows it.
	void SettingsModel::fill_value( row_t& row, setting_id_t setting, const setting_info_t& info ) const {
		switch( info.m_type ) {
		case setting_type_t::toggle:
			row.m_on = on( setting );
			copy_text( row.m_value, row.m_type < 0 ? "" : row.m_on ? "On" : "Off" );
			break;

		case setting_type_t::integer:
		case setting_type_t::decimal: {
			const bool whole = info.m_type == setting_type_t::integer;
			row.m_number     = static_cast< float >( stored( setting ) );
			row.m_minimum    = static_cast< float >( info.m_minimum );
			row.m_maximum    = static_cast< float >( info.m_maximum );
			format_number( row.m_value, row.m_number, whole );

			char minimum[ 24 ]{ }, maximum[ 24 ]{ };
			format_number( minimum, info.m_minimum, whole );
			format_number( maximum, info.m_maximum, whole );
			std::snprintf( row.m_range, sizeof( row.m_range ), "%s to %s", minimum, maximum );
			break;
		}

		case setting_type_t::text: {
			copy_text( row.m_value, m_config.text( setting ) );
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
			row.m_capturing         = m_capturing == setting;
			const char* name        = key_display_name( code );
			copy_text( row.m_value, row.m_capturing ? "Press a key" : name ? name : "Unknown key" );

			if( code != key_none )
				note_same_key( row, setting, code );

			break;
		}
		}
	}

	// another key setting on the same key.
	void SettingsModel::note_same_key( row_t& row, setting_id_t setting, std::int32_t code ) const {
		const std::size_t count = m_config.count( );
		for( setting_id_t other = 0; other < count; ++other ) {
			const setting_info_t* other_info = m_config.info( other );
			if( other != setting && other_info && other_info->m_type == setting_type_t::key &&
			    m_config.key( other ) == code ) {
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

		for( std::size_t index = 0; index < max_row_actions && ( tool.m_icons[ index ] || tool.m_labels[ index ] );
		     ++index ) {
			if( tool.m_icons[ index ] )
				std::snprintf( icons[ index ], sizeof( row.m_action_icon0 ), "/p2sr/theme/icons/%s.tga",
				               tool.m_icons[ index ] );

			copy_text( labels[ index ], sizeof( row.m_action_label0 ),
			           tool.m_labels[ index ] ? tool.m_labels[ index ] : "" );
			copy_text( tips[ index ], sizeof( row.m_action_tip0 ), tool.m_tips[ index ] ? tool.m_tips[ index ] : "" );
			row.m_actions = static_cast< std::int32_t >( index + 1 );
		}

		if( row.m_actions > 1 && tool.m_second_shown && !tool.m_second_shown( tool.m_context ) )
			row.m_actions = 1;
		if( tool.m_note ) {
			const char* note = tool.m_note( tool.m_context );
			if( note && note[ 0 ] )
				copy_text( row.m_note, note );
		}
	}

	// a heading's Reset section shows when a row under it can be reset: the
	// last row's section and owner.
	void SettingsModel::mark_headings_changed( ) {
		bool section = false;
		for( std::size_t index = m_count - 1; index-- > 0; ) {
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
			return static_cast< float >( stored( setting ) ) != static_cast< float >( info->m_default );

		default:
			return stored( setting ) != info->m_default;
		}
	}

	bool SettingsModel::locked( setting_id_t setting ) const {
		char note[ sizeof( row_t::m_note ) ]{ };
		return m_row_state && m_row_state( m_row_state_context, setting, note, sizeof( note ) );
	}

	std::uint32_t SettingsModel::offers( setting_id_t setting ) const {
		char tag[ sizeof( row_t::m_tag ) ]{ };
		return offers( setting, tag, sizeof( tag ) );
	}

	std::uint32_t SettingsModel::offers( setting_id_t setting, char* tag, std::size_t size ) const {
		if( tag && size )
			tag[ 0 ] = '\0';

		return m_row_menu && tag && size ? m_row_menu( m_row_menu_context, setting, tag, size ) : 0;
	}

	bool SettingsModel::has_rows( const char* owner ) const {
		if( !owner || !owner[ 0 ] || std::strcmp( owner, client_owner ) == 0 )
			return false;

		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && info->m_owner && std::strcmp( info->m_owner, owner ) == 0 && listed( *info ) )
				return true;
		}

		return false;
	}

	std::vector< std::string > SettingsModel::sections_of( const std::string& owner ) const {
		// in the order their first setting was added.
		std::vector< std::string > sections;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && owner == info->m_owner && listed( *info ) &&
			    std::find( sections.begin( ), sections.end( ), section_of( *info ) ) == sections.end( ) )
				sections.emplace_back( section_of( *info ) );
		}

		return sections;
	}

	bool SettingsModel::in_section( const setting_info_t& info, const section_key_t& key ) const {
		if( key.m_owner != info.m_owner || !listed( info ) )
			return false;

		// a section of the Session settings panel: its rows by the panel's table.
		if( key.m_session ) {
			const session_row_t* row = find_session_row( info.m_name );
			return row && key.m_section == row->m_section;
		}

		if( key.m_owner == client_owner )
			return !panel_only( info.m_name ) && !hidden_row( info.m_name ) && key.m_section == shown_section( info ) &&
			       follows_shown( find_session_row( info.m_name ) );

		return key.m_section.empty( ) || key.m_section == section_of( info );
	}

	bool SettingsModel::session_row_shown( const session_row_t& row ) const {
		// the route rows stand in one table entry: the loaded map's, when it has one.
		if( std::strcmp( row.m_name, route_rows_name ) == 0 )
			return m_where.m_map[ 0 ] &&
			       m_config.find( ( std::string( route_rows_name ) + m_where.m_map ).c_str( ) ) != invalid_setting;

		const setting_id_t    setting = m_config.find( row.m_name );
		const setting_info_t* info    = m_config.info( setting );
		if( !info || !listed( *info ) || !session_shows( row.m_when, m_where ) )
			return false;

		// a row under a switch shows while the switch is on, or off (m_off).
		return follows_shown( &row );
	}

	bool SettingsModel::follows_shown( const session_row_t* row ) const {
		const setting_id_t parent = row && row->m_follows ? m_config.find( row->m_follows ) : invalid_setting;
		return !row || !row->m_follows || ( parent != invalid_setting && on( parent ) != row->m_off );
	}

	void SettingsModel::add_settings( const section_key_t& key ) {
		// a section of the Session settings panel: its rows in the panel's
		// order, each where it applies.
		if( key.m_session ) {
			for( const session_row_t& row : session_rows ) {
				if( key.m_section == row.m_section && session_row_shown( row ) ) {
					const setting_id_t setting =
					    m_config.find( std::strcmp( row.m_name, route_rows_name ) == 0
					                       ? ( std::string( route_rows_name ) + m_where.m_map ).c_str( )
					                       : row.m_name );
					add_setting( setting, *m_config.info( setting ) );
				}
			}

			return;
		}

		// a client section in groups: each under its heading, in the
		// layout's order; a group with no row to show has no heading.
		const row_group_t* groups{ };
		const std::size_t  group_count = key.m_owner == client_owner ? row_groups( key.m_section.c_str( ), groups ) : 0;

		for( std::size_t group = 0; group < group_count; ++group ) {
			const std::size_t heading = m_count;
			add_heading( row_kind_t::section, groups[ group ].m_label, "", -1 );

			for( std::size_t row = 0; row < groups[ group ].m_count; ++row ) {
				const setting_id_t    setting = m_config.find( groups[ group ].m_rows[ row ] );
				const setting_info_t* info    = m_config.info( setting );
				if( info && in_section( *info, key ) )
					add_setting( setting, *info );
			}

			if( m_count == heading + 1 )
				m_count = heading;
		}

		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && in_section( *info, key ) &&
			    !( group_count > 0 && grouped( key.m_section.c_str( ), info->m_name ) ) )
				add_setting( setting, *info );
		}
	}

	std::vector< SettingsModel::section_key_t > SettingsModel::sections_on( std::size_t layout ) const {
		std::vector< section_key_t > keys;

		// the Session settings panel: its sections in its order, each where
		// it applies and has a row to show.
		if( layout == session_page ) {
			for( const session_section_t& section : session_sections ) {
				if( !session_shows( section.m_when, m_where ) )
					continue;

				for( const session_row_t& row : session_rows ) {
					if( std::strcmp( row.m_section, section.m_name ) == 0 && session_row_shown( row ) ) {
						keys.push_back( { client_owner, section.m_name, true } );
						break;
					}
				}
			}

			return keys;
		}

		// Mods: each mod with rows, by id.
		if( layout == mods_page ) {
			for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
				const setting_info_t* info = m_config.info( setting );
				if( !info || !listed( *info ) || std::strcmp( info->m_owner, client_owner ) == 0 )
					continue;
				if( std::none_of( keys.begin( ), keys.end( ),
				                  [ info ]( const section_key_t& key ) { return key.m_owner == info->m_owner; } ) )
					keys.push_back( { info->m_owner, {} } );
			}

			std::sort( keys.begin( ), keys.end( ), []( const section_key_t& left, const section_key_t& right ) {
				return left.m_owner < right.m_owner;
			} );

			return keys;
		}

		// a client page: its sections in the layout's order, any the layout
		// doesn't name after them in the order their first setting was added.
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || !listed( *info ) || std::strcmp( info->m_owner, client_owner ) != 0 ||
			    panel_only( info->m_name ) || hidden_row( info->m_name ) )
				continue;

			const char* section = shown_section( *info );
			if( section_page( section ) == layout &&
			    std::none_of( keys.begin( ), keys.end( ),
			                  [ section ]( const section_key_t& key ) { return key.m_section == section; } ) )
				keys.push_back( { client_owner, section } );
		}

		std::stable_sort( keys.begin( ), keys.end( ), []( const section_key_t& left, const section_key_t& right ) {
			return section_rank( left.m_section.c_str( ) ) < section_rank( right.m_section.c_str( ) );
		} );

		return keys;
	}

	void SettingsModel::build_pages( ) {
		m_page_count = 0;
		for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
			if( layout_pages[ layout ].m_game != m_game_pages || sections_on( layout ).empty( ) )
				continue;

			list_page_t& page = m_pages[ m_page_count ];
			page.m_index      = static_cast< std::int32_t >( m_page_count );
			copy_text( page.m_id, layout_pages[ layout ].m_id );
			copy_text( page.m_label, layout_pages[ layout ].m_label );
			m_layouts[ m_page_count++ ] = layout;
		}

		// the page by id; the list's first when it's gone, a game page's
		// none (it has no rows).
		m_page = -1;
		for( std::size_t index = 0; index < m_page_count; ++index ) {
			if( m_page_id == m_pages[ index ].m_id )
				m_page = static_cast< std::int32_t >( index );
		}

		if( m_page < 0 && !m_game_pages && m_page_count > 0 )
			m_page = 0;
		if( m_page >= 0 )
			m_page_id = m_pages[ static_cast< std::size_t >( m_page ) ].m_id;
	}

	void SettingsModel::rebuild( ) {
		for( std::size_t index = 0; index < m_tool_count; ++index )
			m_tool_shown[ index ] = !m_tools[ index ].m_shown || m_tools[ index ].m_shown( m_tools[ index ].m_context );

		build_pages( );
		m_count         = 0;
		m_section_count = 0;

		if( m_page < 0 ) {
			blank_rows( );
			return;
		}

		// every section of the page under its heading; on Mods each mod (or
		// the one shown) under its name, with its sections under theirs.
		for( const section_key_t& key : sections_on( m_layouts[ static_cast< std::size_t >( m_page ) ] ) ) {
			if( m_section_count >= max_sections )
				break;

			const bool client = key.m_owner == client_owner;
			if( !client && !m_owner.empty( ) && key.m_owner != m_owner )
				continue;

			add_section( key );
		}

		place_slot_rows( );

		// the highlighted section by name; the first when it's gone.
		m_selected = 0;
		for( std::size_t index = 0; index < m_section_count; ++index ) {
			if( m_keys[ index ].m_owner == m_selection.m_owner && m_keys[ index ].m_section == m_selection.m_section )
				m_selected = static_cast< std::int32_t >( index );
		}

		if( m_section_count > 0 )
			m_selection = m_keys[ static_cast< std::size_t >( m_selected ) ];

		mark_focus( );
		blank_rows( );
	}

	void SettingsModel::add_section( const section_key_t& key ) {
		const bool  client  = key.m_owner == client_owner;
		const auto  section = static_cast< std::int32_t >( m_section_count );
		const char* label   = client ? key.m_section.c_str( ) : owner_label( key.m_owner );
		section_t&  entry   = m_sections[ m_section_count ];
		entry.m_index       = section;
		entry.m_row         = static_cast< std::int32_t >( m_count );
		copy_text( entry.m_label, label );
		m_keys[ m_section_count++ ] = key;

		add_heading( row_kind_t::owner, label, client ? label : "", section );

		// a panel section's note on what resets when the game restarts.
		const session_section_t* panel = key.m_session ? find_session_section( label ) : nullptr;
		if( panel && panel->m_note && m_count > 0 && !m_rows[ m_count - 1 ].m_note[ 0 ] )
			copy_text( m_rows[ m_count - 1 ].m_note, panel->m_note );
		if( client ) {
			add_settings( key );
			return;
		}

		for( const std::string& name : sections_of( key.m_owner ) ) {
			add_heading( row_kind_t::section, name.c_str( ), name.c_str( ), -1 );
			add_settings( { key.m_owner, name } );
		}
	}

	// a game page's rows know the part of the page they show in.
	void SettingsModel::place_slot_rows( ) {
		std::int32_t section{ -1 };
		for( std::size_t index = 0; m_slot_count > 0 && index < m_count; ++index ) {
			if( m_rows[ index ].m_kind == static_cast< std::int32_t >( row_kind_t::owner ) )
				section = m_rows[ index ].m_anchor;
			if( section >= 0 && static_cast< std::size_t >( section ) < m_slot_count ) {
				m_rows[ index ].m_seg   = m_slots[ static_cast< std::size_t >( section ) ].m_seg;
				m_rows[ index ].m_place = m_slots[ static_cast< std::size_t >( section ) ].m_place;
			}
		}
	}

	void SettingsModel::set_page_slots( const page_slot_t* slots, std::size_t count ) noexcept {
		m_slot_count = std::min( count, m_slots.size( ) );
		for( std::size_t index = 0; slots && index < m_slot_count; ++index )
			m_slots[ index ] = slots[ index ];
	}

	void SettingsModel::blank_rows( ) {
		for( std::size_t index = m_count; index < m_listed; ++index ) {
			m_rows[ index ]          = { };
			m_rows[ index ].m_id     = -1;
			m_rows[ index ].m_index  = static_cast< std::int32_t >( index );
			m_rows[ index ].m_anchor = -1;
			m_rows[ index ].m_kind   = static_cast< std::int32_t >( row_kind_t::none );
		}

		m_listed = std::max( m_listed, m_count );
	}

	void SettingsModel::jump( std::int32_t section, std::int32_t row, bool instant ) {
		m_jump_section = section;
		m_jump_row     = row;
		m_jump_instant = instant;
		++m_jump_serial;
	}

	bool SettingsModel::select_page( std::size_t page ) {
		if( page >= m_page_count )
			return false;

		m_page_id   = m_pages[ page ].m_id;
		m_selection = { };
		set_focus( invalid_setting, false );
		rebuild( );
		jump( 0, -1, true );

		return true;
	}

	bool SettingsModel::show_page( const char* id, const char* owner ) {
		m_page_id   = id ? id : "";
		m_owner     = owner ? owner : "";
		m_selection = { };
		set_focus( invalid_setting, false );
		rebuild( );
		jump( 0, -1, true );

		return m_page >= 0 && m_section_count > 0;
	}

	bool SettingsModel::select( std::size_t section, bool instant ) {
		if( section >= m_section_count )
			return false;

		m_selected  = static_cast< std::int32_t >( section );
		m_selection = m_keys[ section ];
		jump( m_selected, -1, instant );

		return true;
	}

	bool SettingsModel::spied( std::size_t section ) {
		if( section >= m_section_count || static_cast< std::int32_t >( section ) == m_selected )
			return false;

		m_selected  = static_cast< std::int32_t >( section );
		m_selection = m_keys[ section ];

		return true;
	}

	bool SettingsModel::reveal( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || !listed( *info ) )
			return false;

		const std::size_t layout = std::strcmp( info->m_owner, client_owner ) == 0 ? shown_page( *info ) : mods_page;
		std::size_t       page   = 0;

		while( page < m_page_count && m_layouts[ page ] != layout )
			++page;

		if( page >= m_page_count )
			return false;

		// another page starts there at once; on this one the list scrolls.
		const bool turn = static_cast< std::int32_t >( page ) != m_page;
		m_page_id       = m_pages[ page ].m_id;
		rebuild( );

		for( std::size_t index = 0; index < m_section_count; ++index ) {
			if( in_section( *info, m_keys[ index ] ) ) {
				m_selected  = static_cast< std::int32_t >( index );
				m_selection = m_keys[ index ];
				jump( m_selected, row_of_setting( setting ), turn );

				return true;
			}
		}

		return false;
	}

	void SettingsModel::search_entries( std::size_t page, search_add_fn_t add, void* sink ) const {
		if( page < m_page_count )
			entries_on( m_layouts[ page ], add, sink );
	}

	void SettingsModel::search_entries( const char* id, search_add_fn_t add, void* sink ) const {
		const std::size_t layout = layout_page( id );
		if( layout < layout_page_count )
			entries_on( layout, add, sink );
	}

	void SettingsModel::entries_on( std::size_t layout, search_add_fn_t add, void* sink ) const {
		const std::vector< section_key_t > keys = sections_on( layout );
		for( std::size_t index = 0; index < keys.size( ); ++index ) {
			const section_key_t&             key      = keys[ index ];
			const bool                       client   = key.m_owner == client_owner;
			const char*                      label    = client ? key.m_section.c_str( ) : owner_label( key.m_owner );
			const std::vector< std::string > sections = client ? std::vector< std::string >{ key.m_section }
			                                                   : sections_of( key.m_owner );

			for( const std::string& section : sections ) {
				const section_key_t part{ key.m_owner, section };
				for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
					const setting_info_t* info = m_config.info( setting );
					if( !info || !in_section( *info, part ) )
						continue;

					// its values by place, for the search's "Changed by place".
					char places[ sizeof( row_t::m_tag ) ]{ };
					if( m_row_menu && !tool( setting ) )
						m_row_menu( m_row_menu_context, setting, places, sizeof( places ) );

					add( sink,
					     { info->m_label, info->m_description, label, info->m_name,
					       static_cast< std::int32_t >( index ), static_cast< std::int32_t >( setting ), places } );
				}
			}
		}
	}

	bool SettingsModel::changed( bool result ) {
		rebuild( );

		return result;
	}

	bool SettingsModel::set_row_tool( const row_tool_t& tool ) {
		if( !tool.m_setting )
			return false;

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

	const row_tool_t* SettingsModel::tool( setting_id_t setting ) const noexcept {
		const setting_info_t* info = m_config.info( setting );
		for( std::size_t index = 0; info && index < m_tool_count; ++index ) {
			if( std::strcmp( m_tools[ index ].m_setting, info->m_name ) == 0 )
				return m_tools[ index ].m_state || m_tools[ index ].m_icons[ 0 ] || m_tools[ index ].m_labels[ 0 ]
				           ? &m_tools[ index ]
				           : nullptr;
		}

		return nullptr;
	}

	bool SettingsModel::act( setting_id_t setting, std::int32_t action ) {
		const row_tool_t* tool = this->tool( setting );
		if( !tool || !tool->m_act || locked( setting ) || action < 0 ||
		    action >= static_cast< std::int32_t >( max_row_actions ) )
			return false;

		// a toggle's action is 0; a button's is its index, when it has one.
		if( !( action == 0 && tool->m_state ) && !tool->m_icons[ action ] && !tool->m_labels[ action ] )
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

		return info && tool && !tool->m_state && info->m_type == setting_type_t::toggle;
	}

	bool SettingsModel::tools_changed( ) const {
		// a row that comes or goes, or whose note changed.
		for( std::size_t index = 0; index < m_tool_count; ++index ) {
			const row_tool_t& tool = m_tools[ index ];
			if( tool.m_shown && tool.m_shown( tool.m_context ) != m_tool_shown[ index ] )
				return true;
		}

		for( std::size_t index = 0; index < m_count; ++index ) {
			const row_t& row = m_rows[ index ];
			if( !row.m_tool || row.m_kind != static_cast< std::int32_t >( row_kind_t::setting ) )
				continue;

			const row_tool_t* tool = this->tool( static_cast< setting_id_t >( row.m_id ) );
			if( tool && tool->m_state && tool->m_state( tool->m_context ) != row.m_on )
				return true;
			if( tool && tool->m_second_shown && ( tool->m_icons[ 1 ] || tool->m_labels[ 1 ] ) &&
			    tool->m_second_shown( tool->m_context ) != ( row.m_actions > 1 ) )
				return true;
			if( tool && tool->m_note ) {
				const char* note = tool->m_note( tool->m_context );
				if( std::strcmp( note ? note : "", row.m_note ) != 0 )
					return true;
			}
		}

		return false;
	}

	bool SettingsModel::toggle( setting_id_t setting ) {
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::toggle || locked( setting ) )
			return false;

		// a tool's toggle does what its bind does; a row of buttons
		// only runs its first.
		if( this->tool( setting ) )
			return act( setting, 0 );

		return put( setting, stored( setting ) == 0.0 ? 1.0 : 0.0 );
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
		return typed( *info, text, number ) && put( setting, number );
	}

	colour_format_t SettingsModel::colour_format( setting_id_t setting ) const noexcept {
		// a colour's default starts with '#', so a text default such as "add"
		// is never taken for one.
		const setting_info_t* info = m_config.info( setting );
		if( !info || info->m_type != setting_type_t::text || !info->m_default_text || info->m_default_text[ 0 ] != '#' )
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

		// a colour whose own digits may carry its alpha stays "#RRGGBB" while
		// it is solid, as it was stored before.
		const colour_alpha_t* pair   = colour_alpha( setting );
		const setting_id_t    paired = paired_alpha( pair );
		const bool            digits = pair && !pair->m_alpha[ 0 ] && colour.m_a != 255;
		char                  text[ 12 ]{ };
		format_hex_colour( colour, digits ? colour_format_t::rgba : format, text, sizeof( text ) );
		const bool written = m_config.set_text( setting, text );
		const bool opacity = paired != invalid_setting && !locked( paired ) &&
		                     m_config.set_integer( paired, colour.m_a );

		return changed( written || opacity );
	}

	bool SettingsModel::set_colour_alpha( const char* colour, const char* alpha ) {
		if( !colour )
			return false;
		if( !alpha )
			alpha = "";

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

	std::string SettingsModel::value_text( const setting_info_t& info, double value ) {
		if( info.m_type == setting_type_t::toggle )
			return value != 0.0 ? "On" : "Off";

		char text[ 32 ]{ };
		format_number( text, value, info.m_type == setting_type_t::integer );

		return text;
	}

	double SettingsModel::stepped( const setting_info_t& info, double value, double steps ) noexcept {
		const bool   whole = info.m_type == setting_type_t::integer;
		const double next  = step_number( value, steps, row_steps( info.m_name ), info.m_minimum, info.m_maximum,
                                         whole ? 1.0 : finest_decimal );
		return whole ? std::round( next ) : decimal_in_range( next, info );
	}

	bool SettingsModel::typed( const setting_info_t& info, const char* text, double& value ) {
		double number{ };
		if( !text || !parse_decimal( text, number ) )
			return false;

		value = info.m_type == setting_type_t::integer
		            ? std::round( std::clamp( number, info.m_minimum, info.m_maximum ) )
		            : decimal_in_range( number, info );
		return true;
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

		return put( setting, stepped( *info, stored( setting ), steps ) );
	}

	bool SettingsModel::reset( setting_id_t setting ) {
		if( locked( setting ) )
			return false;
		if( m_capturing == setting )
			m_capturing = invalid_setting;

		// a session row's value is only in this session: nothing to save.
		if( m_session && m_session->session( setting ) ) {
			const bool done = m_session->reset( setting );
			rebuild( );

			return done;
		}

		return changed( m_config.reset( setting ) );
	}

	double SettingsModel::stored( setting_id_t setting ) const noexcept {
		return m_session ? m_session->value( setting ) : m_config.saved( setting );
	}

	bool SettingsModel::put( setting_id_t setting, double value ) {
		if( m_session && m_session->session( setting ) ) {
			const bool done = m_session->set( setting, value );
			rebuild( );

			return done;
		}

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
		if( heading >= m_count || m_rows[ heading ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) )
			return false;

		// its rows run to the next heading of its level or above.
		const std::int32_t          level = m_rows[ heading ].m_kind;
		std::vector< setting_id_t > settings;

		for( std::size_t index = heading + 1; index < m_count && m_rows[ index ].m_kind > level; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) && row.m_changed )
				settings.push_back( static_cast< setting_id_t >( row.m_id ) );
		}

		if( settings.empty( ) )
			return false;

		m_capturing  = invalid_setting;
		bool reset   = false;
		bool session = false;

		for( const setting_id_t setting : settings ) {
			if( m_session && m_session->session( setting ) )
				session = m_session->reset( setting ) || session;
			else
				reset = m_config.reset( setting ) || reset;
		}

		if( session && !reset ) {
			rebuild( );
			return true;
		}

		return changed( reset || session );
	}

	std::int32_t SettingsModel::row_of_setting( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; setting != invalid_setting && index < m_count; ++index ) {
			if( m_rows[ index ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) &&
			    static_cast< setting_id_t >( m_rows[ index ].m_id ) == setting )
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

	bool SettingsModel::focus_section( std::size_t section ) {
		if( section >= m_section_count )
			return false;

		for( auto index = static_cast< std::size_t >( m_sections[ section ].m_row ) + 1;
		     index < m_count && m_rows[ index ].m_anchor < 0; ++index ) {
			if( m_rows[ index ].m_kind == static_cast< std::int32_t >( row_kind_t::setting ) ) {
				set_focus( static_cast< setting_id_t >( m_rows[ index ].m_id ), true );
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

		for( std::int32_t index = at + ( direction < 0 ? -1 : 1 );
		     index >= 0 && index < static_cast< std::int32_t >( m_count ); index += direction < 0 ? -1 : 1 ) {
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
