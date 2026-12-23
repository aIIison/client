// the settings screen's list: its pages, their sections and rows, and where the list and the
// keyboard are.
#include "settings_model.h"

#include "feature_settings.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::settings {
	namespace {
		constexpr const char* client_owner = "client";

		// a mod's section as it names it.
		const char* section_of( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : "General";
		}

		bool has_owner( const setting_info_t& info, const char* owner ) noexcept {
			return std::strcmp( info.m_owner, owner ) == 0;
		}
	}

	SettingsModel::SettingsModel( Config& config, bool game_pages ) : m_config( config ), m_game_pages( game_pages ) {
	}

	bool SettingsModel::listed( const setting_info_t& info ) noexcept {
		// a value the client only remembers.
		if( info.m_store == setting_store_t::state )
			return false;

		// the client's keys are game binds on the Controls page; its old key settings stay only to move a
		// player's keys there.
		if( info.m_type == setting_type_t::key && info.m_owner && has_owner( info, client_owner ) )
			return false;

		// a choice that offers nothing here has no row: e.g. NVIDIA Reflex on a GPU without it
		// (core/latency_rows.h).
		if( info.m_type == setting_type_t::choice && offered_count( info ) == 0 )
			return false;

		// a page or a tool shows its own settings, whose names have a dot.
		if( !info.m_name || std::strchr( info.m_name, '.' ) )
			return false;

		// a row a group's row stands for shows through that row, a held row as a key row on Controls.
		return !FeatureSettings::grouped( info.m_name ) && !FeatureSettings::held_row( info.m_name );
	}

	// -- the pages' sections --

	// a mod's name from its manifest: the label of its switch on the Mods page, "mods.<id>"
	// (ModLoader's add_switch); its id until it has one.
	const char* SettingsModel::owner_label( const std::string& owner ) const {
		if( owner == client_owner )
			return "Client";

		const std::string     name = "mods." + owner;
		const setting_info_t* info = m_config.info( m_config.find( name.c_str( ) ) );
		if( !info || !info->m_label || !info->m_label[ 0 ] )
			return owner.c_str( );

		return info->m_label;
	}

	bool SettingsModel::has_rows( const char* owner ) const {
		if( !owner || !owner[ 0 ] || std::strcmp( owner, client_owner ) == 0 )
			return false;

		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( info && info->m_owner && has_owner( *info, owner ) && listed( *info ) )
				return true;
		}

		return false;
	}

	// in the order their first setting was added.
	std::vector< std::string > SettingsModel::sections_of( const std::string& owner ) const {
		std::vector< std::string > sections;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || owner != info->m_owner || !listed( *info ) )
				continue;

			if( std::find( sections.begin( ), sections.end( ), section_of( *info ) ) == sections.end( ) )
				sections.emplace_back( section_of( *info ) );
		}

		return sections;
	}

	// whether a section lists a setting.
	bool SettingsModel::in_section( const setting_info_t& info, const section_key_t& key ) const {
		if( key.m_owner != info.m_owner || !listed( info ) )
			return false;

		// a section of the Session settings panel: its rows by the panel's table.
		if( key.m_session ) {
			const session_row_t* row = find_session_row( info.m_name );
			return row && key.m_section == row->m_section;
		}

		// the client's: by the layout, without the panel's own rows.
		if( key.m_owner == client_owner ) {
			if( panel_only( info.m_name ) || hidden_row( info.m_name ) )
				return false;

			return key.m_section == shown_section( info ) && follows_shown( find_session_row( info.m_name ) );
		}

		return key.m_section.empty( ) || key.m_section == section_of( info );
	}

	// -- the Session settings panel --

	setting_id_t SettingsModel::session_setting( const session_row_t& row ) const {
		if( std::strcmp( row.m_name, route_rows_name ) != 0 )
			return m_config.find( row.m_name );

		// the route rows stand in one table entry: the loaded map's, when it has one.
		if( !m_where.m_map[ 0 ] )
			return invalid_setting;

		const std::string name = std::string{ route_rows_name } + m_where.m_map;
		return m_config.find( name.c_str( ) );
	}

	bool SettingsModel::session_row_shown( const session_row_t& row ) const {
		const setting_id_t setting = session_setting( row );
		if( std::strcmp( row.m_name, route_rows_name ) == 0 )
			return setting != invalid_setting;

		const setting_info_t* info = m_config.info( setting );
		if( !info || !listed( *info ) || !session_shows( row.m_when, m_where ) )
			return false;

		// a row under a switch shows while the switch is on, or off (m_off).
		return follows_shown( &row );
	}

	bool SettingsModel::follows_shown( const session_row_t* row ) const {
		if( !row || !row->m_follows )
			return true;

		const setting_id_t parent = m_config.find( row->m_follows );
		return parent != invalid_setting && on( parent ) != row->m_off;
	}

	// the panel's rows of a section in its order, each where it applies.
	void SettingsModel::add_panel_settings( const section_key_t& key ) {
		for( const session_row_t& row : session_rows ) {
			if( key.m_section != row.m_section || !session_row_shown( row ) )
				continue;

			const setting_id_t setting = session_setting( row );
			add_setting( setting, *m_config.info( setting ) );
		}
	}

	std::vector< SettingsModel::section_key_t > SettingsModel::panel_sections( ) const {
		std::vector< section_key_t > keys;
		for( const session_section_t& section : session_sections ) {
			if( !session_shows( section.m_when, m_where ) )
				continue;

			// one with a row to show.
			const auto shown = [ this, &section ]( const session_row_t& row ) {
				return std::strcmp( row.m_section, section.m_name ) == 0 && session_row_shown( row );
			};
			if( std::any_of( std::begin( session_rows ), std::end( session_rows ), shown ) )
				keys.push_back( { client_owner, section.m_name, true } );
		}

		return keys;
	}

	// -- the sections of a page --

	void SettingsModel::add_settings( const section_key_t& key ) {
		if( key.m_session ) {
			add_panel_settings( key );
			return;
		}

		// a client section's groups come first, in the layout's order.
		const row_group_t* groups{ };
		const std::size_t  group_count = key.m_owner == client_owner ? row_groups( key.m_section.c_str( ), groups ) : 0;
		for( std::size_t group = 0; group < group_count; ++group )
			add_group( groups[ group ], key );

		// then the rows no group names.
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || !in_section( *info, key ) )
				continue;

			if( group_count == 0 || !grouped( key.m_section.c_str( ), info->m_name ) )
				add_setting( setting, *info );
		}
	}

	// a group under its heading; one with no row to show has none.
	void SettingsModel::add_group( const row_group_t& group, const section_key_t& key ) {
		const std::size_t heading = m_count;
		add_heading( row_kind_t::section, group.m_label, "", -1 );

		for( std::size_t row = 0; row < group.m_count; ++row ) {
			const setting_id_t    setting = m_config.find( group.m_rows[ row ] );
			const setting_info_t* info    = m_config.info( setting );
			if( info && in_section( *info, key ) )
				add_setting( setting, *info );
		}

		if( m_count == heading + 1 )
			m_count = heading;
	}

	std::vector< SettingsModel::section_key_t > SettingsModel::sections_on( std::size_t layout ) const {
		if( layout == session_page )
			return panel_sections( );
		if( layout == mods_page )
			return mod_sections( );

		return client_sections( layout );
	}

	// each mod with rows, by id.
	std::vector< SettingsModel::section_key_t > SettingsModel::mod_sections( ) const {
		std::vector< section_key_t > keys;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || !listed( *info ) || has_owner( *info, client_owner ) )
				continue;

			const auto same = [ info ]( const section_key_t& key ) { return key.m_owner == info->m_owner; };
			if( std::none_of( keys.begin( ), keys.end( ), same ) )
				keys.push_back( { info->m_owner, {} } );
		}

		const auto by_owner = []( const section_key_t& left, const section_key_t& right ) {
			return left.m_owner < right.m_owner;
		};
		std::sort( keys.begin( ), keys.end( ), by_owner );

		return keys;
	}

	// a client page's sections in the layout's order, any the layout doesn't name after them in the order
	// their first setting was added.
	std::vector< SettingsModel::section_key_t > SettingsModel::client_sections( std::size_t layout ) const {
		std::vector< section_key_t > keys;
		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || !listed( *info ) || !has_owner( *info, client_owner ) )
				continue;
			if( panel_only( info->m_name ) || hidden_row( info->m_name ) )
				continue;

			const char* section = shown_section( *info );
			const auto  same    = [ section ]( const section_key_t& key ) { return key.m_section == section; };
			if( section_page( section ) == layout && std::none_of( keys.begin( ), keys.end( ), same ) )
				keys.push_back( { client_owner, section } );
		}

		const auto by_rank = []( const section_key_t& left, const section_key_t& right ) {
			return section_rank( left.m_section.c_str( ) ) < section_rank( right.m_section.c_str( ) );
		};
		std::stable_sort( keys.begin( ), keys.end( ), by_rank );

		return keys;
	}

	// -- building the list --

	void SettingsModel::build_pages( ) {
		m_page_count = 0;

		// the pages with rows.
		for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
			if( layout_pages[ layout ].m_game != m_game_pages || sections_on( layout ).empty( ) )
				continue;

			list_page_t& page = m_pages[ m_page_count ];
			page.m_index      = static_cast< std::int32_t >( m_page_count );
			copy_text( page.m_id, layout_pages[ layout ].m_id );
			copy_text( page.m_label, layout_pages[ layout ].m_label );
			m_layouts[ m_page_count++ ] = layout;
		}

		// the page by id; the list's first when it's gone, a game page's none (it has no rows).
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
		for( std::size_t index = 0; index < m_tool_count; ++index ) {
			const row_tool_t& tool = m_tools[ index ];
			m_tool_shown[ index ]  = !tool.m_shown || tool.m_shown( tool.m_context );
		}

		build_pages( );
		m_count         = 0;
		m_section_count = 0;

		if( m_page < 0 ) {
			blank_rows( );
			return;
		}

		// every section of the page under its heading; on Mods each mod (or the one shown) under its name,
		// with its sections under theirs.
		const std::size_t layout = m_layouts[ static_cast< std::size_t >( m_page ) ];
		for( const section_key_t& key : sections_on( layout ) ) {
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
			const section_key_t& key = m_keys[ index ];
			if( key.m_owner == m_selection.m_owner && key.m_section == m_selection.m_section )
				m_selected = static_cast< std::int32_t >( index );
		}

		if( m_section_count > 0 )
			m_selection = m_keys[ static_cast< std::size_t >( m_selected ) ];

		mark_focus( );
		blank_rows( );
	}

	void SettingsModel::add_section( const section_key_t& key ) {
		// its place in the navigation.
		const bool  client  = key.m_owner == client_owner;
		const char* label   = client ? key.m_section.c_str( ) : owner_label( key.m_owner );
		const auto  section = static_cast< std::int32_t >( m_section_count );
		section_t&  entry   = m_sections[ m_section_count ];
		entry.m_index       = section;
		entry.m_row         = static_cast< std::int32_t >( m_count );
		copy_text( entry.m_label, label );
		m_keys[ m_section_count++ ] = key;

		// its heading.
		add_heading( row_kind_t::owner, label, client ? label : "", section );

		// a panel section's note on what resets when the game restarts.
		const session_section_t* panel = key.m_session ? find_session_section( label ) : nullptr;
		const bool               noted = m_count > 0 && m_rows[ m_count - 1 ].m_note[ 0 ];
		if( panel && panel->m_note && m_count > 0 && !noted )
			copy_text( m_rows[ m_count - 1 ].m_note, panel->m_note );

		// its rows; a mod's under its own sections.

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
			row_t& row = m_rows[ index ];
			if( row.is( row_kind_t::owner ) )
				section = row.m_anchor;
			if( section < 0 || static_cast< std::size_t >( section ) >= m_slot_count )
				continue;

			const page_slot_t& slot = m_slots[ static_cast< std::size_t >( section ) ];
			row.m_seg               = slot.m_seg;
			row.m_place             = slot.m_place;
		}
	}

	void SettingsModel::set_page_slots( const page_slot_t* slots, std::size_t count ) noexcept {
		m_slot_count = std::min( count, m_slots.size( ) );
		for( std::size_t index = 0; slots && index < m_slot_count; ++index )
			m_slots[ index ] = slots[ index ];
	}

	void SettingsModel::blank_rows( ) {
		for( std::size_t index = m_count; index < m_listed; ++index ) {
			row_t& row   = m_rows[ index ];
			row          = { };
			row.m_id     = -1;
			row.m_index  = static_cast< std::int32_t >( index );
			row.m_anchor = -1;
			row.m_kind   = static_cast< std::int32_t >( row_kind_t::none );
		}

		m_listed = std::max( m_listed, m_count );
	}

	// -- which page and section show --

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

		// the page that lists it.
		const bool        client = has_owner( *info, client_owner );
		const std::size_t layout = client ? shown_page( *info ) : mods_page;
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
			if( !in_section( *info, m_keys[ index ] ) )
				continue;

			m_selected  = static_cast< std::int32_t >( index );
			m_selection = m_keys[ index ];
			jump( m_selected, row_of_setting( setting ), turn );

			return true;
		}

		return false;
	}

	// -- the search's rows --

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
			const section_key_t& key    = keys[ index ];
			const bool           client = key.m_owner == client_owner;
			const char*          label  = client ? key.m_section.c_str( ) : owner_label( key.m_owner );

			// a mod's come section by section.
			std::vector< std::string > sections{ key.m_section };
			if( !client )
				sections = sections_of( key.m_owner );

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

					const auto place = static_cast< std::int32_t >( index );
					const auto item  = static_cast< std::int32_t >( setting );
					add( sink, { info->m_label, info->m_description, label, info->m_name, place, item, places } );
				}
			}
		}
	}

	// -- the keyboard's row --

	std::int32_t SettingsModel::row_of_setting( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; setting != invalid_setting && index < m_count; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.is( row_kind_t::setting ) && static_cast< setting_id_t >( row.m_id ) == setting )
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
			if( row.is( row_kind_t::setting ) ) {
				set_focus( static_cast< setting_id_t >( row.m_id ), true );
				return true;
			}
		}

		return false;
	}

	bool SettingsModel::focus_section( std::size_t section ) {
		if( section >= m_section_count )
			return false;

		// from its heading to the next.
		const auto heading = static_cast< std::size_t >( m_sections[ section ].m_row );
		for( std::size_t index = heading + 1; index < m_count && m_rows[ index ].m_anchor < 0; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.is( row_kind_t::setting ) ) {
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

		// the next setting row that way.
		const std::int32_t by   = direction < 0 ? -1 : 1;
		const auto         last = static_cast< std::int32_t >( m_count );
		for( std::int32_t index = at + by; index >= 0 && index < last; index += by ) {
			const row_t& row = m_rows[ static_cast< std::size_t >( index ) ];
			if( row.is( row_kind_t::setting ) ) {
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

}
