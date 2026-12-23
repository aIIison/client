#include "file_picker.h"

#include "text_windows.h"

#include <Windows.h>
#include <shobjidl.h>

#include <string>
#include <thread>
#include <utility>

#pragma comment( lib, "ole32.lib" )
#pragma comment( lib, "uuid.lib" )

namespace p2sr::os {
	namespace {
		// what the dialog is asked for.
		struct request_t {
			std::wstring m_title;
			std::wstring m_label;
			std::wstring m_extension;
			bool         m_multiple;
		};

		// a chosen item's path, appended to the pick's paths.
		HRESULT add_path( file_pick_t& pick, IShellItem* item ) {
			PWSTR         path{ };
			const HRESULT result = item->GetDisplayName( SIGDN_FILESYSPATH, &path );
			if( SUCCEEDED( result ) ) {
				std::string utf8 = to_utf8_path( path, wcslen( path ) );
				if( !utf8.empty( ) )
					pick.m_paths.push_back( std::move( utf8 ) );

				CoTaskMemFree( path );
			}

			return result;
		}

		// the paths of every item the player chose.
		HRESULT add_chosen( file_pick_t& pick, IFileOpenDialog& dialog ) {
			IShellItemArray* items{ };
			HRESULT          result = dialog.GetResults( &items );
			if( FAILED( result ) )
				return result;

			DWORD count{ };
			result = items->GetCount( &count );

			for( DWORD index = 0; index < count && SUCCEEDED( result ); ++index ) {
				IShellItem* item{ };
				result = items->GetItemAt( index, &item );
				if( FAILED( result ) )
					break;

				result = add_path( pick, item );
				item->Release( );
			}

			items->Release( );
			return result;
		}

		// shows the dialog and waits for it; status becomes picked or cancelled when
		// it ended as one, and stays as it is when something failed.
		HRESULT show( file_pick_t& pick, const request_t& request, IFileOpenDialog& dialog, pick_status_t& status ) {
			const std::wstring      pattern = L"*." + request.m_extension;
			const COMDLG_FILTERSPEC types[]{ { request.m_label.c_str( ), pattern.c_str( ) } };

			FILEOPENDIALOGOPTIONS options{ };
			dialog.GetOptions( &options );
			dialog.SetOptions( options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST |
			                   ( request.m_multiple ? FOS_ALLOWMULTISELECT : 0 ) );
			dialog.SetFileTypes( 1, types );
			dialog.SetDefaultExtension( request.m_extension.c_str( ) );
			dialog.SetTitle( request.m_title.c_str( ) );

			// no owner: the game's window belongs to another thread, and a
			// cross-thread owner would be disabled behind the dialog.
			HRESULT result = dialog.Show( nullptr );
			if( result == HRESULT_FROM_WIN32( ERROR_CANCELLED ) ) {
				status = pick_status_t::cancelled;
				return result;
			}

			if( SUCCEEDED( result ) )
				result = add_chosen( pick, dialog );

			if( SUCCEEDED( result ) && !pick.m_paths.empty( ) ) {
				pick.m_path = pick.m_paths.front( );
				status      = pick_status_t::picked;
			}

			return result;
		}

		// the common item dialog on the picker's own thread: COM is set up there
		// (single-threaded, as the dialog asks) and torn down with it.
		void run_dialog( std::shared_ptr< file_pick_t > pick, request_t request ) {
			const HRESULT com = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );
			if( FAILED( com ) ) {
				pick->m_problem = "COM couldn't be set up: " + system_error_text( static_cast< unsigned long >( com ) );
				pick->m_status.store( pick_status_t::unavailable, std::memory_order_release );

				return;
			}

			pick_status_t    status = pick_status_t::unavailable;
			IFileOpenDialog* dialog{ };

			HRESULT result = CoCreateInstance( CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
			                                   IID_PPV_ARGS( &dialog ) );
			if( SUCCEEDED( result ) ) {
				result = show( *pick, request, *dialog, status );
				dialog->Release( );
			}

			if( status == pick_status_t::unavailable )
				pick->m_problem = "the file dialog couldn't be shown: " +
				                  system_error_text( static_cast< unsigned long >( result ) );

			CoUninitialize( );
			pick->m_status.store( status, std::memory_order_release );
		}

		std::shared_ptr< const file_pick_t > start_pick( const char* title, const char* filter_label,
		                                                 const char* extension, bool multiple ) {
			auto pick = std::make_shared< file_pick_t >( );
			try {
				request_t request;
				request.m_title     = to_wide( title ? title : "" );
				request.m_label     = to_wide( filter_label ? filter_label : "" );
				request.m_extension = to_wide( extension ? extension : "" );
				request.m_multiple  = multiple;

				std::thread{ run_dialog, pick, std::move( request ) }.detach( );
			} catch( ... ) {
				pick->m_problem = "the file dialog's thread couldn't be started";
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
