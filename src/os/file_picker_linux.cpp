#include "file_picker.h"

#include "desktop_linux.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace p2sr::os {
	namespace {
		// how one picker program ended.
		enum class run_t {
			picked,
			cancelled,
			missing,  // not installed, or it couldn't start
		};

		// runs a picker program and waits for it, on the picker's thread. zenity and
		// kdialog print the chosen path and exit with 0, and exit with 1 when cancelled.
		run_t run_picker( std::vector< std::string > arguments, std::string& path ) {
			program_result_t result = run_desktop_program( std::move( arguments ) );
			if( !result.m_ran )
				return run_t::missing;

			if( result.m_code != 0 )
				return run_t::cancelled;

			std::string& text = result.m_output;
			while( !text.empty( ) && ( text.back( ) == '\n' || text.back( ) == '\r' ) )
				text.pop_back( );

			if( text.empty( ) )
				return run_t::cancelled;

			path = std::move( text );
			return run_t::picked;
		}

		// with several files the program prints one path a line.
		void add_paths( file_pick_t& pick, const std::string& lines ) {
			std::size_t from = 0;
			while( from <= lines.size( ) ) {
				const std::size_t end  = std::min( lines.find( '\n', from ), lines.size( ) );
				std::string       path = lines.substr( from, end - from );
				if( !path.empty( ) && path.back( ) == '\r' )
					path.pop_back( );

				if( !path.empty( ) )
					pick.m_paths.push_back( std::move( path ) );

				from = end + 1;
			}

			if( !pick.m_paths.empty( ) )
				pick.m_path = pick.m_paths.front( );
		}

		pick_status_t status_of( run_t ran ) noexcept {
			switch( ran ) {
			case run_t::picked:
				return pick_status_t::picked;
			case run_t::cancelled:
				return pick_status_t::cancelled;
			default:
				return pick_status_t::unavailable;
			}
		}

		// what the picker is asked for.
		struct request_t {
			std::string m_title;
			std::string m_label;
			std::string m_extension;
			bool        m_multiple;
		};

		// the picker's thread, from start to end.
		void run_dialog( std::shared_ptr< file_pick_t > pick, request_t request ) {
			const std::string pattern = "*." + request.m_extension;
			const char*       home    = std::getenv( "HOME" );
			const std::string start   = home && home[ 0 ] ? std::string{ home } + "/" : std::string{ "." };

			// zenity first (GNOME and most desktops), then kdialog (KDE).
			std::vector< std::string > zenity{ "zenity", "--file-selection", "--title=" + request.m_title,
			                                   "--filename=" + start,
			                                   "--file-filter=" + request.m_label + " (" + pattern + ") | " + pattern };
			std::vector< std::string > kdialog{ "kdialog",           "--title", request.m_title,
			                                    "--getopenfilename", start,     pattern + "|" + request.m_label };

			if( request.m_multiple ) {
				zenity.insert( zenity.end( ), { "--multiple", "--separator=\n" } );
				kdialog.insert( kdialog.begin( ) + 3, { "--multiple", "--separate-output" } );
			}

			std::string lines;
			run_t       ran = run_picker( zenity, lines );
			if( ran == run_t::missing )
				ran = run_picker( kdialog, lines );

			if( ran == run_t::picked )
				add_paths( *pick, lines );
			else if( ran == run_t::missing )
				pick->m_problem = "no file picker was found: install zenity or kdialog";

			pick->m_status.store( status_of( ran ), std::memory_order_release );
		}

		std::shared_ptr< const file_pick_t > start_pick( const char* title, const char* filter_label,
		                                                 const char* extension, bool multiple ) {
			auto pick = std::make_shared< file_pick_t >( );
			try {
				request_t request;
				request.m_title     = title ? title : "";
				request.m_label     = filter_label ? filter_label : "";
				request.m_extension = extension ? extension : "";
				request.m_multiple  = multiple;

				std::thread{ run_dialog, pick, std::move( request ) }.detach( );
			} catch( ... ) {
				pick->m_problem = "the file picker's thread couldn't be started";
				pick->m_status.store( pick_status_t::unavailable, std::memory_order_release );
			}

			return pick;
		}
	}

	std::shared_ptr< const file_pick_t > pick_file( const char* title, const char* filter_label,
	                                                const char* extension ) {
		return start_pick( title, filter_label, extension, false );
	}

	std::shared_ptr< const file_pick_t > pick_files( const char* title, const char* filter_label,
	                                                 const char* extension ) {
		return start_pick( title, filter_label, extension, true );
	}
}
