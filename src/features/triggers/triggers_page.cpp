#include "triggers_page.h"

#include "cm_maps.h"
#include "files.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"
#include "triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::triggers {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* set_extension{ ".triggers.json" };

		// the row fields RML binds: {{ set.title }}, set.user and so on.
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "user", ui_value_t::toggle, offsetof( page_row_t, m_user ), 0 },
		    { "base", ui_value_t::toggle, offsetof( page_row_t, m_base ), 0 },
		    { "current", ui_value_t::toggle, offsetof( page_row_t, m_current ), 0 },
		    { "first_base", ui_value_t::toggle, offsetof( page_row_t, m_first_base ), 0 },
		    { "map", ui_value_t::text, offsetof( page_row_t, m_map ), sizeof( page_row_t::m_map ) },
		    { "title", ui_value_t::text, offsetof( page_row_t, m_title ), sizeof( page_row_t::m_title ) },
		    { "state", ui_value_t::text, offsetof( page_row_t, m_state ), sizeof( page_row_t::m_state ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "revert", ui_value_t::text, offsetof( page_row_t, m_revert ), sizeof( page_row_t::m_revert ) },
		    { "confirm", ui_value_t::text, offsetof( page_row_t, m_confirm ), sizeof( page_row_t::m_confirm ) },
		};

		// the maps with a set file in one folder.
		void add_maps( const std::string& folder, bool user, std::vector< set_entry_t >& entries ) {
			std::error_code error;
			for( const fs::directory_entry& file : fs::directory_iterator( fs::u8path( folder ), error ) ) {
				const std::string name   = file.path( ).filename( ).u8string( );
				const std::size_t length = std::strlen( set_extension );
				if( name.size( ) <= length || name.compare( name.size( ) - length, length, set_extension ) != 0 )
					continue;

				const std::string map   = name.substr( 0, name.size( ) - length );
				auto              found = std::find_if( entries.begin( ), entries.end( ),
				                                        [ &map ]( const set_entry_t& entry ) { return entry.m_map == map; } );
				if( found == entries.end( ) ) {
					entries.push_back( { map, false, false } );
					found = entries.end( ) - 1;
				}
				( user ? found->m_user : found->m_base ) = true;
			}
		}

		// a whole non-negative number from an event's first argument.
		bool argument_index( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ -1 };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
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

	bool export_user_set( const char* user_data, const char* map, std::string& path, std::string& error ) {
		error.clear( );
		path.clear( );
		std::string text;
		if( !map || !map[ 0 ] || !read_file( user_path( user_data, map ), text ) ) {
			error = std::string{ "no set of yours for " } + ( map ? map : "this map" );
			return false;
		}

		trigger_set_t set;
		if( !read_set( text.data( ), text.size( ), set, error ) ) {
			error = std::string{ "your set for " } + map + " can't be read: " + error;
			return false;
		}

		const std::string folder = std::string{ user_data } + "/triggers/export";
		std::error_code   folder_error;
		fs::create_directories( fs::u8path( folder ), folder_error );
		path = folder + "/" + map + ".cfg";
		if( !write_file( path, export_sar( set ) ) ) {
			error = path + " couldn't be written";
			path.clear( );
			return false;
		}

		return true;
	}

	void page_row( const set_entry_t& entry, const char* commit, const char* current_map, page_row_t& row ) noexcept {
		row           = { };
		row.m_user    = entry.m_user;
		row.m_base    = entry.m_base;
		row.m_current = current_map && current_map[ 0 ] && entry.m_map == current_map;
		copy_text( row.m_map, entry.m_map.c_str( ) );

		const cm_map_t*         chamber    = find_cm_map( row.m_map );
		const transition_map_t* transition = chamber ? nullptr : find_transition_map( row.m_map );
		copy_text( row.m_title, chamber ? chamber->m_name : transition ? transition->m_name : row.m_map );
		copy_text( row.m_state, entry.m_user ? "Your set" : "Base set" );
		copy_text( row.m_revert, entry.m_base ? "Revert to base" : "Delete" );
		copy_text( row.m_confirm, entry.m_base ? "Go back to the base set? Your file for this map is deleted."
		                                       : "Delete your set? This map has no base set to go back to." );

		const bool has_commit = commit && commit[ 0 ];
		if( entry.m_user && entry.m_base )
			std::snprintf( row.m_detail, sizeof( row.m_detail ), "Replaces the base set%s%.7s",
			               has_commit ? " at " : "", has_commit ? commit : "" );
		else if( entry.m_user )
			copy_text( row.m_detail, "No base set for this map" );
		else if( has_commit )
			std::snprintf( row.m_detail, sizeof( row.m_detail ), "portal2-mtriggers at %.7s", commit );
		else
			copy_text( row.m_detail, "portal2-mtriggers" );
	}

	TriggersPage::~TriggersPage( ) {
		remove( );
	}

	void TriggersPage::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto& page = *static_cast< TriggersPage* >( context );
		if( page.m_model != invalid_model && page.m_sources.m_ui->showing( screen_id ) )
			page.refresh( );
	}

	bool TriggersPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_user_data )
			return false;

		m_sources             = sources;
		m_user_data           = sources.m_user_data;
		m_sources.m_user_data = m_user_data.c_str( );
		m_rows.assign( max_rows, page_row_t{ } );
		std::snprintf( m_folder, sizeof( m_folder ), "%s/triggers", m_user_data.c_str( ) );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "sets", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ),
		                           m_rows.data( ), sizeof( page_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		             ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) ) &&
		             ui.bind_integer( m_model, "confirm", &m_confirm ) &&
		             ui.bind_toggle( m_model, "can_make", &m_can_make ) &&
		             ui.bind_integer( m_model, "yours", &m_yours );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		// the first press asks, the confirm's button reverts.
		event( "revert", []( void* context, const char* const* arguments, std::size_t count ) {
			auto&       page = *static_cast< TriggersPage* >( context );
			std::size_t index{ };
			if( !argument_index( arguments, count, index ) )
				return;

			if( page.m_confirm == static_cast< std::int32_t >( index ) )
				page.revert( index );
			else
				page.ask_revert( index );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggersPage* >( context )->cancel_revert( );
		} );
		event( "edit", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				static_cast< TriggersPage* >( context )->edit( index );
		} );
		event( "make", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggersPage* >( context )->edit_loaded( );
		} );
		event( "export", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				static_cast< TriggersPage* >( context )->export_set( index );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< TriggersPage* >( context )->key( key );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< TriggersPage* >( context )->close( );
		} );

		// the page sits in Settings' navigation, which its document shows too.
		if( settings::SettingsScreen* settings = sources.m_settings )
			bound = bound && settings->bind_navigation( m_model ) &&
			        settings->add_page( page_id, "Triggers", screen_id ) &&
			        settings->set_page_sections( page_id, section_count );
		if( sources.m_events )
			m_listening = sources.m_events->add_listener< map_loaded_event_t >( &on_map_loaded, this );

		bound = bound && ui.add_screen( screen_id, document );
		refresh( );

		return bound;
	}

	void TriggersPage::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< map_loaded_event_t >( &on_map_loaded, this );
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

		upstream_commit_t commit;
		read_upstream( m_user_data + "/triggers/base", commit );
		const std::vector< set_entry_t > entries = list_sets( m_user_data.c_str( ) );
		std::size_t                      yours{ };
		const char*                      loaded = current_map( );
		m_count                                 = 0;
		m_confirm                               = -1;
		m_can_make                              = loaded && loaded[ 0 ];
		// the player's own sets first, then the base sets, each under its
		// heading: the first base set's row carries the second.
		for( const bool user : { true, false } ) {
			for( const set_entry_t& entry : entries ) {
				if( entry.m_user != user || m_count >= max_rows )
					continue;

				page_row_t& row = m_rows[ m_count ];
				page_row( entry, commit.m_commit.c_str( ), loaded, row );
				row.m_index      = static_cast< std::int32_t >( m_count );
				row.m_first_base = !user && m_count == yours;
				yours += user ? 1 : 0;
				m_can_make = m_can_make && !row.m_current;
				++m_count;
			}
		}

		m_yours = static_cast< std::int32_t >( yours );
		if( entries.empty( ) )
			copy_text( m_status, "No sets yet" );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu maps, %zu of yours", entries.size( ), yours );

		m_sources.m_ui->dirty_all( m_model );
	}

	bool TriggersPage::ask_revert( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_user )
			return false;

		m_confirm = static_cast< std::int32_t >( index );
		m_sources.m_ui->dirty( m_model, "confirm" );
		return true;
	}

	void TriggersPage::cancel_revert( ) {
		m_confirm = -1;
		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "confirm" );
	}

	bool TriggersPage::edit( std::size_t index ) {
		if( index >= m_count )
			return false;

		if( !m_rows[ index ].m_current ) {
			std::snprintf( m_notice, sizeof( m_notice ),
			               "The trigger editor works in the map you are playing: load %s, then press Edit.",
			               m_rows[ index ].m_title );
			m_sources.m_ui->dirty( m_model, "notice" );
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

		const page_row_t& row = m_rows[ index ];
		std::string       error;
		const bool        reverted = revert_to_base( m_user_data.c_str( ), row.m_map, error );
		if( reverted && row.m_base )
			std::snprintf( m_notice, sizeof( m_notice ), "%s uses the base set again; your file was deleted.",
			               row.m_title );
		else if( reverted )
			std::snprintf( m_notice, sizeof( m_notice ), "%s has no split triggers again; your file was deleted.",
			               row.m_title );
		else
			copy_text( m_notice, error );

		// the map being played follows at once.
		if( reverted && row.m_current && m_sources.m_reload )
			m_sources.m_reload( m_sources.m_context );
		refresh( );
		return reverted;
	}

	bool TriggersPage::export_set( std::size_t index ) {
		if( index >= m_count || !m_rows[ index ].m_user )
			return false;

		std::string path;
		std::string error;
		const bool  exported = export_user_set( m_user_data.c_str( ), m_rows[ index ].m_map, path, error );
		if( exported )
			std::snprintf( m_notice, sizeof( m_notice ), "Exported for SAR to %s", path.c_str( ) );
		else
			copy_text( m_notice, error );

		m_sources.m_ui->dirty( m_model, "notice" );
		return exported;
	}

	void TriggersPage::key( std::int32_t key ) {
		// Escape takes back a confirm first.
		if( key == ui_key::escape ) {
			if( m_confirm >= 0 )
				cancel_revert( );
			else
				close( );
			return;
		}

		// Page Up and Page Down: the other sub-section scrolls into view,
		// then the pages around, as on Settings' list.
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings || m_model == invalid_model || ( key != ui_key::page_up && key != ui_key::page_down ) )
			return;

		const std::int32_t direction = key == ui_key::page_up ? -1 : 1;
		const std::int32_t section   = settings->subsection( m_model ) + direction;
		if( section >= 0 && section < section_count )
			settings->set_subsection( m_model, section );
		else
			settings->turn_from( page_id, direction );
	}

	bool TriggersPage::open( ) {
		m_notice[ 0 ] = '\0';
		refresh( );

		return m_model != invalid_model && m_sources.m_ui->open( screen_id );
	}

	void TriggersPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
