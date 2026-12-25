#include "demos_screen.h"

#include "demos.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

// what the Demos screen does to the files: renames and deletes the selected demo, and opens their folder.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;
	}

	// -- renaming --

	void DemosScreen::start_rename( ) {
		if( m_selected < 0 || m_missing )
			return;

		m_rename_focus = true;
		publish( );
	}

	void DemosScreen::leave_rename( ) {
		if( !m_rename_focus )
			return;

		m_rename_focus = false;
		publish( );
	}

	bool DemosScreen::rename( const char* name ) {
		// Escape in the field sends nothing: it shows the name again.
		if( m_selected < 0 || !name || !name[ 0 ] ) {
			publish( );
			return false;
		}

		const auto selected = static_cast< std::size_t >( m_selected );
		demo_t&    chosen   = m_index[ selected ];
		char       target[ max_store_path ];

		// a name the game can play and a file can have, and a new one.
		if( !playable_name( name ) )
			return refuse_rename( "The game can't play a demo with \" or ; or a letter like \xC3\xA9 in its name" );

		if( !rename_target( chosen.m_file, name, target, sizeof( target ) ) )
			return refuse_rename( "A demo's name can't have more than 99 letters, start or end with a dot, or "
			                      "use / \\ : * ? < > |" );

		if( std::strcmp( target, chosen.m_file ) == 0 ) {
			publish( );
			return false;
		}

		if( m_sizes[ selected ] == missing_file )
			return refuse_rename( "The demo's file is missing" );

		if( name_taken( target, selected ) )
			return refuse_rename( "Another demo already has that name" );

		// the file.
		const std::string from = m_folder + "/" + chosen.m_file;
		const std::string to   = m_folder + "/" + target;
		std::error_code   error;
		fs::rename( fs::u8path( from ), fs::u8path( to ), error );

		if( error )
			return refuse_rename( "The demo couldn't be renamed" );

		// the index under the new name; the store writes it on its worker.
		if( m_sources.m_store ) {
			demo_t renamed = chosen;
			copy_text( renamed.m_file, target );
			m_sources.m_store->forget_demo( chosen.m_file );
			m_sources.m_store->record_demo( renamed );
		}

		// the list.
		copy_text( chosen.m_file, target );
		build( );
		notify( "Demo renamed", toast_t::success );

		return true;
	}

	// does another demo than the entry except have that name, in the folder or the index, listed or not?
	bool DemosScreen::name_taken( const char* file, std::size_t except ) const {
		std::error_code error;

		// a change of case alone is the same file on Windows.
		if( !equal_without_case( file, m_index[ except ].m_file ) &&
		    fs::exists( fs::u8path( m_folder + "/" + file ), error ) )
			return true;

		for( std::size_t entry = 0; entry < m_index.size( ); ++entry ) {
			if( entry != except && equal_without_case( m_index[ entry ].m_file, file ) )
				return true;
		}

		return false;
	}

	bool DemosScreen::refuse_rename( const char* why ) {
		notify( why, toast_t::warning );
		publish( );

		return false;
	}

	// -- deleting --

	void DemosScreen::ask( confirm_t step ) noexcept {
		m_confirm = static_cast< std::int32_t >( step );
	}

	void DemosScreen::request_delete( ) {
		if( m_selected < 0 )
			return;

		// ask first, and once more for a PB.
		const demo_t& chosen = demo( m_selected );

		if( confirm( ) == confirm_t::none ) {
			ask( confirm_t::ask );
			publish( );
			return;
		}

		if( confirm( ) == confirm_t::ask && chosen.m_pb ) {
			ask( confirm_t::ask_pb );
			publish( );
			return;
		}

		ask( confirm_t::none );

		// a run goes as a whole.
		const demos_actions_t& actions = m_sources.m_actions;
		const bool             in_run  = run_demo( chosen.m_file );
		const bool             deleted = actions.m_delete && actions.m_delete( actions.m_context, chosen.m_file );

		drop_deleted( );

		if( deleted )
			notify( in_run ? "The run's demos are deleted" : "Demo deleted", toast_t::success );
		else
			notify( in_run ? "Not all of the run's demos could be deleted" : "The demo couldn't be deleted",
			        toast_t::warning );
	}

	// the selected demo leaves the index, with its run's others, as far as their files are gone. the store can't say
	// yet: it forgets them on its worker.
	void DemosScreen::drop_deleted( ) {
		const std::string attempt = attempt_of( demo( m_selected ).m_file );
		const auto        gone    = [ & ]( const demo_t& entry ) {
            return attempt_of( entry.m_file ) == attempt && file_size( entry ) == missing_file;
		};

		// the first row that stays is selected next, from this one down, or else up.
		std::size_t row = selected_row( );

		while( row + 1 < m_row_count && gone( demo( m_rows[ row ].m_index ) ) )
			++row;

		while( row > 0 && gone( demo( m_rows[ row ].m_index ) ) )
			--row;

		const std::string next = demo( m_rows[ row ].m_index ).m_file;

		// the others close the gaps, and older ones that had no room in the list move up.
		m_index.erase( std::remove_if( m_index.begin( ), m_index.end( ), gone ), m_index.end( ) );
		list_newest( );

		// where is that one now? when no row stayed it is nowhere, and build( ) selects the top row.
		const auto found = std::find_if( m_index.begin( ), m_index.end( ),
		                                 [ & ]( const demo_t& entry ) { return next == entry.m_file; } );
		set_selected( static_cast< std::int32_t >( found - m_index.begin( ) ) );
		build( );
	}

	void DemosScreen::cancel_delete( ) {
		if( confirm( ) == confirm_t::none )
			return;

		ask( confirm_t::none );
		publish( );
	}

	bool DemosScreen::open_folder( ) {
		const demos_actions_t& actions = m_sources.m_actions;

		return actions.m_open_folder && actions.m_open_folder( actions.m_context, m_folder.c_str( ) );
	}
}
