#include "triggers_page.h"

#include "callback.h"
#include "cm_maps.h"
#include "files.h"
#include "folders.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"
#include "triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// the Split triggers page in Settings: the sets on disk, a row for each, and what its buttons do.
namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		// the row fields RML binds: {{ set.title }}, set.user and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "user", ui_value_t::toggle, offsetof( page_row_t, m_user ), 0 },
		    { "current", ui_value_t::toggle, offsetof( page_row_t, m_current ), 0 },
		    { "map", ui_value_t::text, offsetof( page_row_t, m_map ), sizeof( page_row_t::m_map ) },
		    { "title", ui_value_t::text, offsetof( page_row_t, m_title ), sizeof( page_row_t::m_title ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "revert", ui_value_t::text, offsetof( page_row_t, m_revert ), sizeof( page_row_t::m_revert ) },
		    { "confirm", ui_value_t::text, offsetof( page_row_t, m_confirm ), sizeof( page_row_t::m_confirm ) },
		};

		// the maps with a set file in one folder.
		void add_maps( const std::string& folder, bool user, std::vector< set_entry_t >& entries ) {
			std::error_code error;

			for( fs::directory_iterator file{ fs::u8path( folder ), error }, end; !error && file != end;
			     file.increment( error ) ) {
				const std::string map = map_of_file( path_text( file->path( ).filename( ) ) );
				if( map.empty( ) )
					continue;

				// a map with both files has one entry.
				auto found = std::find_if( entries.begin( ), entries.end( ),
				                           [ &map ]( const set_entry_t& entry ) { return entry.m_map == map; } );
				if( found == entries.end( ) ) {
					entries.push_back( { map, false, false } );
					found = entries.end( ) - 1;
				}

				( user ? found->m_user : found->m_base ) = true;
			}
		}

		// the chamber's name, or the map when it isn't one we know.
		const char* title_of( const char* map ) noexcept {
			if( const cm_map_t* chamber = find_cm_map( map ) )
				return chamber->m_name;

			const transition_map_t* transition = find_transition_map( map );
			return transition ? transition->m_name : map;
		}

		// how many splits the active set of a map has; none for one that can't be read.
		std::size_t count_splits( const char* user_data, const char* map ) {
			trigger_set_t set;
			std::string   error;
			if( !load_for_map( user_data, map, set, error ) )
				return 0;

			return static_cast< std::size_t >(
			    std::count_if( set.m_rules.begin( ), set.m_rules.end( ),
			                   [ &set ]( const rule_t& rule ) { return action_of( set, rule ) == action_t::split; } ) );
		}
	}

	std::vector< set_entry_t > list_sets( const char* user_data ) {
		std::vector< set_entry_t > entries;

		if( !user_data || !user_data[ 0 ] )
			return entries;

		const std::string root = std::string{ user_data } + "/triggers/";
		add_maps( root + "user", true, entries );
		add_maps( root + "base", false, entries );
		std::sort( entries.begin( ), entries.end( ),
		           []( const set_entry_t& left, const set_entry_t& right ) { return left.m_map < right.m_map; } );

		return entries;
	}

	bool revert_to_base( const char* user_data, const char* map, std::string& error ) {
		error.clear( );

		const std::string path = user_path( user_data, map );
		std::error_code   remove_error;

		if( !map || !map[ 0 ] || !fs::is_regular_file( fs::u8path( path ), remove_error ) ) {
			error = std::string{ "no set of yours for " } + ( map ? map : "this map" );
			return false;
		}

		if( !fs::remove( fs::u8path( path ), remove_error ) ) {
			error = path + " couldn't be deleted: " + remove_error.message( );
			return false;
		}

		return true;
	}

	bool make_yours( const char* user_data, const char* map, std::string& error ) {
		error = "this map's set couldn't be copied";
		if( !user_data || !map || !map[ 0 ] )
			return false;

		std::error_code   exists_error;
		std::string       text;
		const std::string path = user_path( user_data, map );
		if( fs::exists( fs::u8path( path ), exists_error ) || !read_file( base_path( user_data, map ), text ) )
			return false;

		// the first set of the player's own has no folder yet.
		std::error_code folder_error;
		fs::create_directories( fs::u8path( path ).parent_path( ), folder_error );

		if( !write_file( path, text ) ) {
			error = path + " couldn't be written";
			return false;
		}

		error.clear( );
		return true;
	}

	void page_row( const set_entry_t& entry, std::size_t splits, const char* current_map, page_row_t& row ) noexcept {
		row           = { };
		row.m_user    = entry.m_user;
		row.m_current = current_map && current_map[ 0 ] && entry.m_map == current_map;
		copy_text( row.m_map, entry.m_map.c_str( ) );

		// what the row says.
		copy_text( row.m_title, title_of( row.m_map ) );
		copy_text( row.m_revert, entry.m_base ? "Revert" : "Delete" );
		copy_text( row.m_confirm, entry.m_base ? "Go back to the community set? Yours is deleted."
		                                       : "Delete your set? This map has no community set." );

		std::snprintf( row.m_detail, sizeof( row.m_detail ), "%zu %s%s", splits, splits == 1 ? "split." : "splits.",
		               entry.m_user && entry.m_base ? " Replaces the community set." : "" );
	}

	TriggersPage::~TriggersPage( ) {
		remove( );
	}

	void TriggersPage::on_map_loaded( const map_loaded_event_t& ) {
		if( m_model != invalid_model && m_sources.m_ui->showing( screen_id ) )
			refresh( );
	}

	void TriggersPage::dirty( const char* name ) {
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, name );
	}

	bool TriggersPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;

		if( !sources.m_ui || !sources.m_user_data )
			return false;

		// the user data folder is copied: the caller's text may go.
		m_sources             = sources;
		m_user_data           = sources.m_user_data;
		m_sources.m_user_data = m_user_data.c_str( );

		// max_rows rows from the start: the UI keeps a pointer to them.
		m_rows.assign( max_rows, page_row_t{ } );

		// its screen and values.
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind.list( "sets", row_fields, m_rows.data( ), m_count );
		bind.value( "confirm", m_confirm );
		bind.value( "can_make", m_can_make );
		bind.value( "loaded", m_loaded );
		bind.value( "loaded_map", m_loaded_map );
		bind.value( "yours", m_yours );

		bind_events( bind );

		if( sources.m_settings )
			bind.also( add_to_settings( *sources.m_settings ) );

		if( sources.m_events )
			m_listening = sources.m_events->add_listener< map_loaded_event_t >(
			    member_callback< &TriggersPage::on_map_loaded >, this );

		const bool installed = bind.m_bound && ui.add_screen( screen_id, document );
		refresh( );

		return installed;
	}

	void TriggersPage::bind_events( model_binder_t& bind ) {
		bind.event< &TriggersPage::revert_pressed >( "revert" );
		bind.event< &TriggersPage::cancel_revert >( "cancel" );
		bind.event< &TriggersPage::make_yours >( "make_yours" );
		bind.event< &TriggersPage::edit >( "edit" );
		bind.event< &TriggersPage::edit_loaded >( "make" );
		bind.event< &TriggersPage::opened >( "opened" );
		bind.event< &TriggersPage::key >( "key" );
		bind.event< &TriggersPage::close >( "close" );
	}

	// -- in Settings' navigation and search --

	bool TriggersPage::add_to_settings( settings::SettingsScreen& settings ) {
		if( !settings.bind_navigation( m_model ) || !settings.bind_search( m_model ) )
			return false;

		if( !settings.add_page( page_id, "Split triggers", screen_id ) ||
		    !settings.set_page_sections( page_id, section_count ) )
			return false;

		settings::search_source_t search{ };
		search.m_entries = member_callback< &TriggersPage::search_entries >;
		search.m_show    = member_callback< &TriggersPage::show_search_entry >;
		search.m_context = this;

		return settings.add_search_source( page_id, search );
	}

	// its settings, then each map with a set.
	void TriggersPage::search_entries( settings::search_add_fn_t add, void* sink ) const {
		m_sources.m_settings->page_entries( page_id, 0, add, sink );

		for( std::size_t index = 0; index < m_count; ++index ) {
			const bool               yours = m_rows[ index ].m_user;
			settings::search_entry_t set{ };
			set.m_label         = m_rows[ index ].m_title;
			set.m_description   = m_rows[ index ].m_detail;
			set.m_section       = yours ? "Your sets" : "Community sets";
			set.m_keywords      = m_rows[ index ].m_map;
			set.m_section_index = yours ? yours_section : community_section;
			set.m_item          = m_rows[ index ].m_index;
			add( sink, set );
		}
	}

	bool TriggersPage::show_search_entry( std::int32_t section, std::int32_t item ) {
		settings::SettingsScreen& settings = *m_sources.m_settings;
		if( settings::SettingsScreen::page_row( item ) )
			return settings.show_page_row( m_model, page_id, section, item );

		if( !settings.show_page( page_id ) )
			return false;

		settings.set_subsection( m_model, section, item, true );
		return true;
	}

	void TriggersPage::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< map_loaded_event_t >( member_callback< &TriggersPage::on_map_loaded >,
			                                                           this );

		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );

			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_listening = false;
		m_model     = invalid_model;
		m_count     = 0;
	}

	const char* TriggersPage::current_map( ) const noexcept {
		return m_sources.m_state ? m_sources.m_state->m_map : "";
	}

	void TriggersPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		// what is on disk, the map loaded now first.
		std::vector< set_entry_t > entries = list_sets( m_user_data.c_str( ) );
		const char*                loaded  = current_map( );
		std::stable_partition( entries.begin( ), entries.end( ),
		                       [ loaded ]( const set_entry_t& entry ) { return entry.m_map == loaded; } );

		m_count    = 0;
		m_yours    = 0;
		m_confirm  = -1;
		m_can_make = loaded[ 0 ] != '\0';

		// the player's own sets first, then the community's.
		for( const bool user : { true, false } ) {
			for( const set_entry_t& entry : entries ) {
				if( entry.m_user != user || m_count >= max_rows )
					continue;

				page_row_t& row = m_rows[ m_count ];
				page_row( entry, count_splits( m_user_data.c_str( ), entry.m_map.c_str( ) ), loaded, row );
				row.m_index = static_cast< std::int32_t >( m_count );

				m_yours += user ? 1 : 0;
				m_can_make = m_can_make && !row.m_current;
				++m_count;
			}
		}

		copy_text( m_loaded, title_of( loaded ) );
		copy_text( m_loaded_map, loaded );

		m_sources.m_ui->dirty_all( m_model );
	}

	// -- a row's buttons --

	void TriggersPage::revert_pressed( std::size_t index ) {
		if( m_confirm == static_cast< std::int32_t >( index ) )
			revert( index );
		else
			ask_revert( index );
	}

	bool TriggersPage::ask_revert( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_user )
			return false;

		m_confirm = static_cast< std::int32_t >( index );
		dirty( "confirm" );

		return true;
	}

	void TriggersPage::cancel_revert( ) {
		m_confirm = -1;
		dirty( "confirm" );
	}

	bool TriggersPage::edit( std::size_t index ) {
		if( index >= m_count )
			return false;

		if( !m_rows[ index ].m_current ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "The trigger editor works in the map you are in: load %s first.",
			               m_rows[ index ].m_title );
			m_sources.m_ui->toast( text );

			return false;
		}

		return edit_loaded( );
	}

	bool TriggersPage::edit_loaded( ) {
		return m_sources.m_edit && m_sources.m_edit( m_sources.m_context );
	}

	bool TriggersPage::revert( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_user )
			return false;

		// back to the community's set, or to none.
		std::string error;
		if( !revert_to_base( m_user_data.c_str( ), m_rows[ index ].m_map, error ) ) {
			m_sources.m_ui->toast( error.c_str( ), toast_t::error );
			return false;
		}

		set_changed( index );
		return true;
	}

	bool TriggersPage::make_yours( std::size_t index ) {
		if( index >= m_count || m_rows[ index ].m_user )
			return false;

		std::string error;
		if( !triggers::make_yours( m_user_data.c_str( ), m_rows[ index ].m_map, error ) ) {
			m_sources.m_ui->toast( error.c_str( ), toast_t::error );
			return false;
		}

		set_changed( index );
		return true;
	}

	void TriggersPage::set_changed( std::size_t index ) {
		if( m_rows[ index ].m_current && m_sources.m_reload )
			m_sources.m_reload( m_sources.m_context );

		refresh( );
	}

	// -- the keys, opening and closing --

	void TriggersPage::key( std::int32_t key, bool shift, bool control ) {
		if( key == ui_key::escape && m_confirm >= 0 ) {
			cancel_revert( );
			return;
		}

		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings || !settings->own_page_key( m_model, page_id, key, shift, control ) )
			close( );
	}

	void TriggersPage::opened( ) {
		refresh( );

		if( m_sources.m_settings )
			m_sources.m_settings->show_page_rows( page_id );
	}

	bool TriggersPage::open( ) {
		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void TriggersPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
