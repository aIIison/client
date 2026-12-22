#include "share_panel.h"

#include "files.h"
#include "screen_input.h"
#include "shell.h"
#include "text.h"

#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::share {
	namespace {
		bool copy_os( const char* text ) {
			return os::copy_text( text );
		}

		bool paste_os( std::string& text ) {
			return os::paste_text( text );
		}

		bool show_os( const char* path ) {
			return os::open_folder( path );
		}

		// a whole number from the event's first argument.
		bool index_of( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}
	}

	bool SharePanel::bind( const sources_t& sources ) {
		unbind( );
		const panel_actions_t& actions = sources.m_actions;
		if( !sources.m_ui || sources.m_model == invalid_model || !kind_name( sources.m_kind ) || !actions.m_name ||
		    !actions.m_export || !actions.m_preview || !actions.m_keep || !actions.m_drop )
			return false;

		m_sources = sources;
		if( !m_sources.m_copy )
			m_sources.m_copy = copy_os;
		if( !m_sources.m_paste )
			m_sources.m_paste = paste_os;
		if( !m_sources.m_show_folder )
			m_sources.m_show_folder = show_os;

		Ui&              ui    = *sources.m_ui;
		const ui_model_t model = sources.m_model;
		const ui_field_t file_fields[]{
		    { "index", ui_value_t::integer, offsetof( file_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( file_row_t, m_name ), sizeof( file_row_t::m_name ) },
		};
		bool bound =
		    ui.bind_integer( model, "share_mode", &m_mode ) &&
		    ui.bind_text( model, "share_name", m_name, sizeof( m_name ) ) &&
		    ui.bind_text( model, "share_summary", m_summary, sizeof( m_summary ) ) &&
		    ui.bind_text( model, "share_note", m_note, sizeof( m_note ) ) &&
		    ui.bind_toggle( model, "share_failed", &m_failed ) && ui.bind_toggle( model, "share_ready", &m_ready ) &&
		    ui.bind_list( model, "share_files", file_fields, sizeof( file_fields ) / sizeof( file_fields[ 0 ] ),
		                  m_files.data( ), sizeof( file_row_t ), &m_file_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		// share('verb'): one event, so each button names what it does and
		// the UI's sounds hear share('close') as going back (ui/ui_sounds.h).
		event( "share", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< SharePanel* >( context )->act( count > 0 ? arguments[ 0 ] : "" );
		} );
		event( "share_rename", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< SharePanel* >( context )->set_name( count > 0 ? arguments[ 0 ] : "" );
		} );
		event( "share_file", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( index_of( arguments, count, index ) )
				static_cast< SharePanel* >( context )->open_file( index );
		} );

		m_bound = bound;
		if( !bound )
			m_sources = { };

		return bound;
	}

	void SharePanel::unbind( ) {
		if( m_bound )
			close( );
		m_bound   = false;
		m_sources = { };
	}

	bool SharePanel::act( const char* verb ) {
		if( !m_bound || !verb )
			return false;

		const auto is = [ verb ]( const char* name ) { return std::strcmp( verb, name ) == 0; };
		if( is( "toggle" ) ) {
			if( showing( ) )
				close( );
			else
				open( panel_mode_t::exporting );
			return true;
		}
		if( is( "export" ) || is( "import" ) ) {
			open( is( "export" ) ? panel_mode_t::exporting : panel_mode_t::importing );
			return true;
		}
		if( is( "close" ) ) {
			close( );
			return true;
		}
		if( is( "copy" ) )
			return copy( );
		if( is( "save" ) )
			return save( );
		if( is( "paste" ) )
			return paste( );
		if( is( "keep" ) )
			return keep( );
		if( is( "folder" ) )
			return show_folder( );

		return false;
	}

	void SharePanel::open( panel_mode_t mode ) {
		if( !m_bound || mode == panel_mode_t::closed ) {
			close( );
			return;
		}

		if( m_sources.m_actions.m_opening )
			m_sources.m_actions.m_opening( m_sources.m_actions.m_context );
		drop( );
		m_mode = static_cast< std::int32_t >( mode );
		m_code.clear( );
		m_summary[ 0 ] = '\0';
		m_note[ 0 ]    = '\0';
		m_failed       = false;
		if( mode == panel_mode_t::exporting ) {
			std::string name;
			m_sources.m_actions.m_name( m_sources.m_actions.m_context, name );
			copy_text( m_name, name );
		} else {
			m_name[ 0 ] = '\0';
			list_files( );
		}
		publish( );
	}

	void SharePanel::close( ) {
		drop( );
		m_mode         = static_cast< std::int32_t >( panel_mode_t::closed );
		m_note[ 0 ]    = '\0';
		m_summary[ 0 ] = '\0';
		m_failed       = false;
		publish( );
	}

	void SharePanel::set_name( const char* name ) {
		copy_text( m_name, name ? name : "" );
		publish( );
	}

	bool SharePanel::make_code( ) {
		m_code.clear( );
		const std::string name = trim( m_name );
		if( name.empty( ) ) {
			say( "Give it a name first.", true );
			return false;
		}

		std::string payload, error;
		if( !m_sources.m_actions.m_export( m_sources.m_actions.m_context, name, payload, error ) ) {
			say( error, true );
			return false;
		}
		m_code = encode( m_sources.m_kind, m_sources.m_version, payload );

		return true;
	}

	bool SharePanel::copy( ) {
		if( mode( ) != panel_mode_t::exporting || !make_code( ) )
			return false;
		if( !m_sources.m_copy( m_code.c_str( ) ) ) {
			say( "The clipboard couldn't be reached. Save it as a file instead.", true );
			return false;
		}

		say( "Copied. Paste the code anywhere to share it.", false );
		return true;
	}

	bool SharePanel::save( ) {
		if( mode( ) != panel_mode_t::exporting || !make_code( ) )
			return false;

		std::string path;
		if( !save_file( m_sources.m_user_data, m_sources.m_kind, trim( m_name ), m_code, path ) ) {
			say( "The file couldn't be saved. Copy the code instead.", true );
			return false;
		}

		say( "Saved as " + base_name( path ) + " in your shared folder.", false );
		return true;
	}

	bool SharePanel::paste( ) {
		if( mode( ) != panel_mode_t::importing )
			return false;

		std::string text;
		if( !m_sources.m_paste( text ) ) {
			drop( );
			say( "The clipboard holds no text. Copy a code first.", true );
			return false;
		}

		return load( text );
	}

	bool SharePanel::open_file( std::size_t index ) {
		if( mode( ) != panel_mode_t::importing || index >= m_file_count )
			return false;

		std::string text;
		if( !read_file( m_paths[ index ], text, 1024 * 1024 ) ) {
			drop( );
			say( "That file couldn't be read.", true );
			return false;
		}

		return load( text );
	}

	bool SharePanel::load( const std::string& text ) {
		if( mode( ) != panel_mode_t::importing )
			return false;

		drop( );
		std::string    payload;
		kind_t         found_kind{ };
		std::int32_t   found_version{ };
		const decode_t result = decode( text, m_sources.m_kind, m_sources.m_version, payload, found_kind,
		                                found_version );
		if( result != decode_t::ok ) {
			say( refusal( result, m_sources.m_kind, found_kind ), true );
			return false;
		}

		std::string name, summary, error;
		if( !m_sources.m_actions.m_preview( m_sources.m_actions.m_context, payload, name, summary, error ) ) {
			say( error, true );
			return false;
		}

		m_ready = true;
		copy_text( m_name, name );
		copy_text( m_summary, summary );
		say( "", false );
		return true;
	}

	bool SharePanel::keep( ) {
		if( mode( ) != panel_mode_t::importing || !m_ready )
			return false;

		const std::string name = trim( m_name );
		if( name.empty( ) ) {
			say( "Give it a name first.", true );
			return false;
		}

		std::string error;
		if( !m_sources.m_actions.m_keep( m_sources.m_actions.m_context, name, error ) ) {
			say( error, true );
			return false;
		}

		// kept: nothing to drop on closing.
		m_ready = false;
		close( );
		return true;
	}

	bool SharePanel::show_folder( ) {
		if( !m_bound || !m_sources.m_user_data || !m_sources.m_user_data[ 0 ] )
			return false;

		// the folder may not be there before the first save.
		const std::string shared = folder( m_sources.m_user_data );
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( shared ), error );
		if( !m_sources.m_show_folder( shared.c_str( ) ) ) {
			say( "The folder couldn't be opened. It is " + shared + ".", true );
			return false;
		}

		return true;
	}

	bool SharePanel::key( std::int32_t key ) {
		if( !showing( ) )
			return false;

		if( key == ui_key::escape )
			close( );
		else if( key == ui_key::enter && m_ready )
			keep( );

		return true;
	}

	void SharePanel::drop( ) {
		if( !m_ready )
			return;

		m_ready        = false;
		m_summary[ 0 ] = '\0';
		m_sources.m_actions.m_drop( m_sources.m_actions.m_context );
	}

	void SharePanel::list_files( ) {
		const std::vector< file_t > files = share::list_files( m_sources.m_user_data, m_sources.m_kind, max_files );
		m_file_count                      = files.size( );
		for( std::size_t index = 0; index < files.size( ); ++index ) {
			m_files[ index ].m_index = static_cast< std::int32_t >( index );
			copy_text( m_files[ index ].m_name, files[ index ].m_name );
			m_paths[ index ] = files[ index ].m_path;
		}
	}

	void SharePanel::say( const std::string& text, bool failed ) {
		copy_text( m_note, text );
		m_failed = failed;
		publish( );
	}

	void SharePanel::publish( ) {
		if( m_bound )
			m_sources.m_ui->dirty_all( m_sources.m_model );
	}
}
