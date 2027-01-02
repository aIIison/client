#include "settings_model.h"

#include "feature_settings.h"
#include "setting_info.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// the settings screen's list: its pages, their sections and rows, and where the list and the
// keyboard are.
namespace p2sr::settings {
	namespace {
		constexpr const char* client_owner = "client";

		// a mod's section as it names it.
		const char* section_of( const setting_info_t& info ) noexcept {
			return info.m_section && info.m_section[ 0 ] ? info.m_section : "General";
		}

		bool owned_by( const setting_info_t& info, const char* owner ) noexcept {
			return std::strcmp( info.m_owner, owner ) == 0;
		}

		bool advanced( shown_as_t shown ) noexcept {
			return shown == shown_as_t::advanced;
		}

		// a row the keyboard goes over: a setting's or an Advanced row, not one folded away.
		bool takes_focus( const row_t& row ) noexcept {
			return ( row.is( row_kind_t::setting ) || row.is( row_kind_t::fold ) ) && !row.m_folded;
		}
	}

	SettingsModel::SettingsModel( Config& config, bool own_pages ) : m_config( config ), m_own_pages( own_pages ) {
	}

	bool SettingsModel::listed( const setting_info_t& info ) noexcept {
		// a value the client only remembers.
		if( info.m_store == setting_store_t::state )
			return false;

		// the client's keys are game binds on the Keys & mouse page; its old key settings stay only to move a
		// player's keys there.
		if( info.m_type == setting_type_t::key && info.m_owner && owned_by( info, client_owner ) )
			return false;

		// a choice that offers nothing here has no row: e.g. NVIDIA Reflex on a GPU without it
		// (core/latency_rows.h).
		if( info.m_type == setting_type_t::choice && offered_count( info ) == 0 )
			return false;

		// a page or a tool shows its own settings, whose names have a dot.
		if( !info.m_name || std::strchr( info.m_name, '.' ) )
			return false;

		// a row a group's row stands for shows through that row, a held row as a key row on Keys & mouse.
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

	bool SettingsModel::any_rows( const char* owner ) const {
		if( !owner || !owner[ 0 ] || std::strcmp( owner, client_owner ) == 0 )
			return false;

		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || !info->m_owner )
				continue;

			if( owned_by( *info, owner ) && listed( *info ) )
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

	const char* SettingsModel::label_of( const section_key_t& key ) const {
		return key.m_owner == client_owner ? section_label( key.m_section.c_str( ) ) : owner_label( key.m_owner );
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
		const setting_info_t* info = m_config.info( session_setting( row ) );
		if( !info )
			return false;

		// a map's route row shows while it offers a choice. its name ends with the map's, which may have a dot.
		if( std::strcmp( row.m_name, route_rows_name ) == 0 )
			return offered_count( *info ) > 0;

		return listed( *info ) && session_shows( row.m_when, m_where );
	}

	// a row under a switch shows while the switch is on, or off (m_off). until then it is in the list folded away, so
	// it unfolds in its place.
	bool SettingsModel::waiting( setting_id_t setting ) const {
		const setting_info_t* const info = m_config.info( setting );
		const session_row_t* const  row  = info ? find_session_row( info->m_name ) : nullptr;

		if( unused( setting ) )
			return true;

		if( !row || !row->m_follows )
			return false;

		const setting_id_t parent = m_config.find( row->m_follows );
		return parent == invalid_setting || on( parent ) == row->m_off;
	}

	bool SettingsModel::unused( setting_id_t setting ) const {
		const setting_info_t* const info = m_config.info( setting );
		const layout_row_t* const   row  = info ? find_layout_row( info->m_name ) : nullptr;

		return row && row->m_used && !row->m_used( m_config );
	}

	// a section's rows where they apply. a slider on a page is one here too.
	std::vector< SettingsModel::listed_row_t > SettingsModel::panel_rows( const std::string& section ) const {
		std::vector< listed_row_t > rows;
		const session_section_t*    panel  = find_session_section( section.c_str( ) );
		const bool                  folded = panel && panel->m_advanced;

		for( const session_row_t& row : session_rows ) {
			if( section != row.m_section || !session_row_shown( row ) )
				continue;

			const layout_row_t* layout = find_layout_row( row.m_name );
			const bool          slider = layout && layout->m_shown_as == shown_as_t::slider;
			const shown_as_t    open   = slider ? shown_as_t::slider : shown_as_t::plain;
			rows.push_back( { session_setting( row ), folded ? shown_as_t::advanced : open } );
		}

		return rows;
	}

	std::vector< SettingsModel::section_key_t > SettingsModel::panel_sections( ) const {
		std::vector< section_key_t > keys;
		for( const session_section_t& section : session_sections ) {
			if( session_shows( section.m_when, m_where ) && !panel_rows( section.m_name ).empty( ) )
				keys.push_back( { client_owner, section.m_name, true } );
		}

		return keys;
	}

	// -- a section's rows --

	std::vector< SettingsModel::listed_row_t > SettingsModel::rows_in( const section_key_t& key ) const {
		if( key.m_session )
			return panel_rows( key.m_section );

		// the rows the layout names, then the section's others.
		std::vector< listed_row_t > rows;
		const layout_section_t*     section = key.m_owner == client_owner ? find_section( key.m_section.c_str( ) )
		                                                                  : nullptr;
		if( section )
			rows = layout_rows( *section );

		const std::vector< listed_row_t > others = own_rows( key );
		rows.insert( rows.end( ), others.begin( ), others.end( ) );

		return rows;
	}

	// each of the layout's rows that is there: a setting, else one of the game's options.
	std::vector< SettingsModel::listed_row_t > SettingsModel::layout_rows( const layout_section_t& section ) const {
		std::vector< listed_row_t > rows;
		for( const layout_row_t& row : section ) {
			const setting_id_t setting = m_config.find( row.m_name );
			std::size_t        option{ };

			if( client_row_shown( setting ) )
				rows.push_back( { setting, row.m_shown_as, row.m_old_names } );
			else if( setting == invalid_setting && m_game_rows && m_game_rows->find_row( row.m_name, option ) )
				rows.push_back(
				    { game_row_base + static_cast< setting_id_t >( option ), row.m_shown_as, row.m_old_names } );
		}

		return rows;
	}

	// a mod's rows (all of them for no section), or the client's no layout names, as they were added.
	std::vector< SettingsModel::listed_row_t > SettingsModel::own_rows( const section_key_t& key ) const {
		std::vector< listed_row_t > rows;

		if( key.m_owner == client_owner ) {
			for( const setting_id_t setting : unnamed_settings( ) ) {
				if( client_row_shown( setting ) && key.m_section == shown_section( *m_config.info( setting ) ) )
					rows.push_back( { setting } );
			}

			return rows;
		}

		for( setting_id_t setting = 0; setting < m_config.count( ); ++setting ) {
			const setting_info_t* info = m_config.info( setting );
			if( !info || key.m_owner != info->m_owner )
				continue;

			if( listed( *info ) && ( key.m_section.empty( ) || key.m_section == section_of( *info ) ) )
				rows.push_back( { setting } );
		}

		return rows;
	}

	const std::vector< setting_id_t >& SettingsModel::unnamed_settings( ) const {
		// a setting stays once it is added, so only the new ones are looked at.
		for( ; m_unnamed_to < m_config.count( ); ++m_unnamed_to ) {
			const setting_info_t* info = m_config.info( m_unnamed_to );

			if( info && owned_by( *info, client_owner ) && !find_layout_row( info->m_name ) )
				m_unnamed.push_back( m_unnamed_to );
		}

		return m_unnamed;
	}

	// a client row on Settings' own pages: not the panel's alone, and not one that waits for its tool.
	bool SettingsModel::client_row_shown( setting_id_t setting ) const {
		const setting_info_t* info = m_config.info( setting );
		return info && listed( *info ) && !off_settings( *info ) && !hidden_row( info->m_name );
	}

	// -- the sections of a page --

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
			if( !info || !listed( *info ) || owned_by( *info, client_owner ) )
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

	// a client page's sections with a row to show, in the layout's order; those the layout doesn't name come after
	// General's own, in the order their first setting was added.
	std::vector< SettingsModel::section_key_t > SettingsModel::client_sections( std::size_t layout ) const {
		std::vector< section_key_t > keys;
		std::size_t                  count{ };
		const layout_section_t*      named = layout_sections( count );

		for( std::size_t index = 0; index < count; ++index ) {
			const section_key_t key{ client_owner, named[ index ].m_id };
			if( named[ index ].m_page == layout && !rows_in( key ).empty( ) )
				keys.push_back( key );
		}

		if( layout != general_page )
			return keys;

		for( const setting_id_t setting : unnamed_settings( ) ) {
			if( !client_row_shown( setting ) )
				continue;

			const char* section = shown_section( *m_config.info( setting ) );
			const auto  same    = [ section ]( const section_key_t& key ) { return key.m_section == section; };
			if( !find_section( section ) && std::none_of( keys.begin( ), keys.end( ), same ) )
				keys.push_back( { client_owner, section } );
		}

		return keys;
	}

	// -- building the list --

	void SettingsModel::build_pages( ) {
		m_page_count = 0;

		// the pages with rows.
		for( std::size_t layout = 0; layout < layout_page_count; ++layout ) {
			if( layout_pages[ layout ].m_own != m_own_pages )
				continue;

			// the Favourites page is there without any too, and says how to add one.
			const bool stays = layout == favourites_page && m_favourites != invalid_setting;
			if( !stays && sections_on( layout ).empty( ) )
				continue;

			list_page_t& page = m_pages[ m_page_count ];
			page.m_index      = static_cast< std::int32_t >( m_page_count );
			copy_text( page.m_id, layout_pages[ layout ].m_id );
			copy_text( page.m_label, layout_pages[ layout ].m_label );
			m_layouts[ m_page_count++ ] = layout;
		}

		// the page by id; the list's first when it's gone; a page with its own document has no rows then.
		m_page = -1;
		for( std::size_t index = 0; index < m_page_count; ++index ) {
			if( m_page_id == m_pages[ index ].m_id )
				m_page = static_cast< std::int32_t >( index );
		}

		// an empty Favourites page isn't the one Settings opens on.
		const bool empty = m_page_count > 1 && lists_favourites( 0 ) && favourite_rows( ).empty( );
		if( m_page < 0 && !m_own_pages && m_page_count > 0 )
			m_page = empty ? 1 : 0;
		if( m_page >= 0 )
			m_page_id = m_pages[ static_cast< std::size_t >( m_page ) ].m_id;
	}

	void SettingsModel::rebuild( ) {
		build_pages( );
		m_count         = 0;
		m_section_count = 0;

		if( m_page < 0 ) {
			blank_rows( );
			return;
		}

		// every section of the page under its heading; on Mods each mod (or the one shown) under its name,
		// with its sections under theirs. the favourites have no headings.
		const std::size_t layout = m_layouts[ static_cast< std::size_t >( m_page ) ];
		if( layout == favourites_page ) {
			for( const listed_row_t& row : favourite_rows( ) ) {
				const std::size_t before = m_count;
				add_listed( row );
				if( m_count > before )
					m_rows[ before ].m_folded = unused( row.m_id );
			}
		}

		for( const section_key_t& key : sections_on( layout ) ) {
			if( m_section_count >= max_sections )
				break;

			const bool client = key.m_owner == client_owner;
			if( !client && !m_owner.empty( ) && key.m_owner != m_owner )
				continue;

			add_section( key );
		}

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
		const char* label   = label_of( key );
		const auto  section = static_cast< std::int32_t >( m_section_count );
		section_t&  entry   = m_sections[ m_section_count ];
		entry.m_index       = section;
		entry.m_row         = static_cast< std::int32_t >( m_count );
		copy_text( entry.m_label, label );
		m_keys[ m_section_count++ ] = key;

		// its heading, and its rows; a mod's under its own sections.
		add_heading( row_kind_t::owner, label, client ? key.m_section.c_str( ) : "", section );

		if( client ) {
			add_rows( key );
			return;
		}

		for( const std::string& name : sections_of( key.m_owner ) ) {
			add_heading( row_kind_t::section, name.c_str( ), name.c_str( ), -1 );
			add_rows( { key.m_owner, name } );
		}
	}

	// a section's rows, those under Advanced after its row.
	void SettingsModel::add_rows( const section_key_t& key ) {
		const session_section_t* panel = key.m_session ? find_session_section( key.m_section.c_str( ) ) : nullptr;
		const layout_section_t*  named = panel ? nullptr : find_section( key.m_section.c_str( ) );
		const char*              names = panel ? panel->m_advanced : nullptr;
		if( named )
			names = named->m_advanced;

		const bool  open     = open_fold( key.m_section );
		bool        folded   = false;
		std::size_t fold_row = max_rows;

		for( const listed_row_t& row : rows_in( key ) ) {
			if( !folded && advanced( row.m_shown_as ) ) {
				fold_row = m_count;
				add_fold( key.m_section, names, open );
				folded = true;

				// until a row under it is of use.
				if( m_count > fold_row )
					m_rows[ fold_row ].m_folded = true;
			}

			if( fold_row < m_count && !waiting( row.m_id ) )
				m_rows[ fold_row ].m_folded = false;

			const std::size_t before = m_count;
			add_listed( row );
			if( m_count > before )
				m_rows[ before ].m_folded = ( folded && !open ) || waiting( row.m_id );
		}
	}

	void SettingsModel::list_every_page( ) {
		build_pages( );

		const std::string   page      = m_page_id;
		const section_key_t selection = m_selection;

		// each page once; the list keeps the rows of the longest (blank_rows).
		for( std::size_t index = 0; index < m_page_count; ++index ) {
			m_page_id = m_pages[ index ].m_id;
			rebuild( );
		}

		// back to the page shown.
		m_page_id   = page;
		m_selection = selection;
		rebuild( );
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

		return m_page >= 0 && !empty( );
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
		for( std::size_t page = 0; page < m_page_count; ++page ) {
			for( const section_key_t& key : sections_on( m_layouts[ page ] ) ) {
				const std::vector< listed_row_t > rows = rows_in( key );

				const auto same = [ setting ]( const listed_row_t& row ) { return row.m_id == setting; };
				const auto row  = std::find_if( rows.begin( ), rows.end( ), same );
				if( row == rows.end( ) || waiting( setting ) )
					continue;

				// one under Advanced shows.
				if( advanced( row->m_shown_as ) && !open_fold( key.m_section ) )
					m_open_folds.push_back( key.m_section );

				// another page starts there at once; on this one the list scrolls.
				const bool turn = static_cast< std::int32_t >( page ) != m_page;
				m_page_id       = m_pages[ page ].m_id;
				m_selection     = key;
				rebuild( );
				jump( m_selected, row_of_setting( setting ), turn );

				return true;
			}
		}

		return false;
	}

	// -- the Advanced rows --

	bool SettingsModel::open_fold( const std::string& section ) const noexcept {
		return std::find( m_open_folds.begin( ), m_open_folds.end( ), section ) != m_open_folds.end( );
	}

	bool SettingsModel::fold( setting_id_t row ) {
		const std::size_t index = row - fold_row_base;
		if( !fold_row( row ) || index >= m_section_count )
			return false;

		const std::string& section = m_keys[ index ].m_section;
		const auto         open    = std::find( m_open_folds.begin( ), m_open_folds.end( ), section );
		if( open == m_open_folds.end( ) )
			m_open_folds.push_back( section );
		else
			m_open_folds.erase( open );

		return changed( true );
	}

	std::size_t SettingsModel::sections_of_page( const char* id ) const {
		const std::size_t layout = layout_page( id );
		return layout < layout_page_count ? sections_on( layout ).size( ) : 0;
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
			search_entry_t entry{ };
			entry.m_section       = label_of( keys[ index ] );
			entry.m_section_index = static_cast< std::int32_t >( index );

			for( const listed_row_t& listed : rows_in( keys[ index ] ) ) {
				if( !waiting( listed.m_id ) )
					add_entry( listed, entry, add, sink );
			}
		}
	}

	void SettingsModel::elsewhere_entries( std::size_t layout, search_add_fn_t add, void* sink ) const {
		std::size_t             count{ };
		const layout_section_t* sections = layout_sections( count );

		for( std::size_t index = 0; index < count; ++index ) {
			const layout_section_t& section = sections[ index ];
			if( section.m_page != layout || !section.m_where )
				continue;

			// each row says where it is in place of what it does.
			search_entry_t entry{ };
			entry.m_section     = section.m_label;
			entry.m_description = section.m_where;

			for( const layout_row_t& row : section ) {
				const setting_id_t setting = m_config.find( row.m_name );
				if( setting != invalid_setting )
					add_entry( { setting, row.m_shown_as, row.m_old_names }, entry, add, sink );
			}
		}
	}

	// one row, under the section the entry has; its own description unless the entry has one.
	void SettingsModel::add_entry( const listed_row_t& listed, search_entry_t entry, search_add_fn_t add,
	                               void* sink ) const {
		const setting_info_t* info = m_config.info( listed.m_id );
		row_t                 row{ };
		if( info ) {
			copy_text( row.m_label, info->m_label );
			copy_text( row.m_description, info->m_description );
		}
		else
			m_game_rows->fill_row( option_of( listed.m_id ), row );

		// its name, and what it was called before.
		std::string keywords = info ? info->m_name : row.m_name;
		if( listed.m_old_names )
			keywords += std::string{ " " } + listed.m_old_names;

		// what it does, when the entry says something else in its place.
		if( entry.m_description )
			keywords += std::string{ " " } + row.m_description;
		else
			entry.m_description = row.m_description;

		// its values by place, for the search's "Changed by place".
		const setting_id_t place = place_setting( listed.m_id );
		if( m_row_menu && place != invalid_setting && !tool( listed.m_id ) )
			m_row_menu( m_row_menu_context, place, row.m_tag, sizeof( row.m_tag ) );

		entry.m_label    = row.m_label;
		entry.m_keywords = keywords.c_str( );
		entry.m_item     = static_cast< std::int32_t >( listed.m_id );
		entry.m_places   = row.m_tag;
		add( sink, entry );
	}

	// -- the keyboard's row --

	std::int32_t SettingsModel::row_of_setting( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; setting != invalid_setting && index < m_count; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.m_id >= 0 && static_cast< setting_id_t >( row.m_id ) == setting )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	bool SettingsModel::shows_any( const char* section ) const noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const row_t& row = m_rows[ index ];
			if( row.m_id < 0 || row.m_folded )
				continue;

			// null for a row that is no setting of the client's.
			const setting_info_t* info = m_config.info( static_cast< setting_id_t >( row.m_id ) );
			if( info && std::strcmp( info->m_section, section ) == 0 )
				return true;
		}

		return false;
	}

	void SettingsModel::mark_focus( ) {
		const std::int32_t focused = m_focus_shown ? row_of_setting( m_focus ) : -1;
		for( std::size_t index = 0; index < m_count; ++index )
			m_rows[ index ].m_focused = static_cast< std::int32_t >( index ) == focused;
	}

	bool SettingsModel::focus_edge( std::int32_t direction ) {
		for( std::size_t step = 0; step < m_count; ++step ) {
			const row_t& row = m_rows[ direction < 0 ? step : m_count - 1 - step ];
			if( takes_focus( row ) ) {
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
			if( takes_focus( row ) ) {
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

		// the next setting row that way.
		const std::int32_t by   = direction < 0 ? -1 : 1;
		const auto         last = static_cast< std::int32_t >( m_count );
		for( std::int32_t index = at + by; index >= 0 && index < last; index += by ) {
			const row_t& row = m_rows[ static_cast< std::size_t >( index ) ];
			if( takes_focus( row ) ) {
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
