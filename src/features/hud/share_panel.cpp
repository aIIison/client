#include "share_panel.h"

#include "callback.h"
#include "files.h"
#include "screen_input.h"
#include "shell.h"
#include "text.h"
#include "ui_bind.h"

#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::share {
	namespace {
		// the editor has given every action the panel can't do without.
		bool complete( const panel_actions_t& actions ) noexcept {
			const bool exports = actions.m_name && actions.m_export;
			const bool imports = actions.m_preview && actions.m_keep && actions.m_drop;

			return exports && imports;
		}
	}

	bool SharePanel::bind( const sources_t& sources ) {
		unbind( );

		if( !sources.m_ui || sources.m_model == invalid_model )
			return false;

		if( !kind_name( sources.m_kind ) || !complete( sources.m_actions ) )
			return false;

		m_sources = sources;

		// the OS's clipboard and file manager, unless the caller has its own.
		if( !m_sources.m_copy )
			m_sources.m_copy = os::copy_text;

		if( !m_sources.m_paste )
			m_sources.m_paste = os::paste_text;

		if( !m_sources.m_show_folder )
			m_sources.m_show_folder = os::open_folder;

		// the panel's values, in the editor's model.
		const ui_field_t file_fields[]{
		    { "index", ui_value_t::integer, offsetof( file_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( file_row_t, m_name ), sizeof( file_row_t::m_name ) },
		};

		model_binder_t bind{ *sources.m_ui, sources.m_model, this };
		bind.value( "share_mode", m_mode );
		bind.value( "share_name", m_name );
		bind.value( "share_summary", m_summary );
		bind.value( "share_note", m_note );
		bind.value( "share_failed", m_failed );
		bind.value( "share_ready", m_ready );
		bind.value( "share_unnamed", m_sources.m_unnamed );
		bind.list( "share_files", file_fields, m_files.data( ), m_file_count );

		// share('verb'): one event, so each button names what it does and
		// the UI's sounds hear share('close') as going back (ui/ui_sounds.h).
		bind.event( "share", member_callback< &SharePanel::on_share > );
		bind.event( "share_rename", member_callback< &SharePanel::on_rename > );
		bind.event< &SharePanel::on_file >( "share_file" );

		m_bound = bind.m_bound;
		if( !m_bound )
			m_sources = { };

		return m_bound;
	}

	void SharePanel::unbind( ) {
		if( m_bound )
			close( );

		m_bound   = false;
		m_sources = { };
	}

	void SharePanel::on_share( const char* const* arguments, std::size_t count ) {
		act( count > 0 ? arguments[ 0 ] : "" );
	}

	void SharePanel::on_rename( const char* const* arguments, std::size_t count ) {
		set_name( count > 0 ? arguments[ 0 ] : "" );
	}

	void SharePanel::on_file( std::int32_t index ) {
		if( index >= 0 )
			open_file( static_cast< std::size_t >( index ) );
	}

	bool SharePanel::act( const char* verb ) {
		if( !m_bound || !verb )
			return false;

		const auto is = [ verb ]( const char* name ) { return std::strcmp( verb, name ) == 0; };

		// the bar's Share button.
		if( is( "toggle" ) ) {
			if( showing( ) )
				close( );
			else
				open( panel_mode_t::exporting );

			return true;
		}

		// the panel's two sides, and its Close.
		if( is( "export" ) || is( "import" ) ) {
			open( is( "export" ) ? panel_mode_t::exporting : panel_mode_t::importing );
			return true;
		}

		if( is( "close" ) ) {
			close( );
			return true;
		}

		// the buttons on them.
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

		// the editor puts away what the panel would cover.
		if( m_sources.m_actions.m_opening )
			m_sources.m_actions.m_opening( m_sources.m_actions.m_context );

		// each side starts clean.
		drop( );
		m_mode = static_cast< std::int32_t >( mode );
		m_code.clear( );
		m_summary[ 0 ] = '\0';
		m_note[ 0 ]    = '\0';
		m_failed       = false;

		// export starts from the editor's name, import from the files there are.
		if( mode == panel_mode_t::exporting ) {
			std::string name;
			m_sources.m_actions.m_name( m_sources.m_actions.m_context, name );
			copy_text( m_name, name );
		}
		else {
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

		// a share needs a name.
		const std::string name = trim( m_name );
		if( name.empty( ) ) {
			say( "Give it a name first.", true );
			return false;
		}

		// the editor says what it holds.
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

		// what was previewed before goes first.
		drop( );
		std::string  payload;
		kind_t       found_kind{ };
		std::int32_t found_version{ };

		// is it a code this panel can use?
		const decode_t result = decode( text, m_sources.m_kind, m_sources.m_version, payload, found_kind,
		                                found_version );
		if( result != decode_t::ok ) {
			say( refusal( result, m_sources.m_kind, found_kind ), true );
			return false;
		}

		// the editor shows it at once.
		std::string name, summary, error;

		if( !m_sources.m_actions.m_preview( m_sources.m_actions.m_context, payload, name, summary, error ) ) {
			say( error, true );
			return false;
		}

		// it can be kept now, under its own name or another.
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
		if( name.empty( ) && !m_sources.m_unnamed ) {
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
		else if( ( key == ui_key::enter || key == ui_key::numpad_enter ) && m_ready )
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
