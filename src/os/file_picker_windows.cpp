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
		// the common item dialog, on the picker's own thread: COM is set up
		// there (single-threaded, as the dialog asks) and torn down with it.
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

		void run_dialog( file_pick_t& pick, const std::wstring& title, const std::wstring& label,
		                 const std::wstring& extension, bool multiple ) {
			const HRESULT com = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );
			if( FAILED( com ) ) {
				pick.m_problem = "COM couldn't be set up: " + system_error_text( static_cast< unsigned long >( com ) );
				pick.m_status.store( pick_status_t::unavailable, std::memory_order_release );
				return;
			}

			pick_status_t    status = pick_status_t::unavailable;
			IFileOpenDialog* dialog{ };
			HRESULT          result = CoCreateInstance( CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
			                                            IID_PPV_ARGS( &dialog ) );
			if( SUCCEEDED( result ) ) {
				const std::wstring      pattern = L"*." + extension;
				const COMDLG_FILTERSPEC types[]{ { label.c_str( ), pattern.c_str( ) } };

				FILEOPENDIALOGOPTIONS options{ };
				dialog->GetOptions( &options );
				dialog->SetOptions( options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST |
				                    ( multiple ? FOS_ALLOWMULTISELECT : 0 ) );
				dialog->SetFileTypes( 1, types );
				dialog->SetDefaultExtension( extension.c_str( ) );
				dialog->SetTitle( title.c_str( ) );

				// no owner: the game's window belongs to another thread, and a
				// cross-thread owner would be disabled behind the dialog.
				result = dialog->Show( nullptr );
				if( result == HRESULT_FROM_WIN32( ERROR_CANCELLED ) )
					status = pick_status_t::cancelled;
				else if( SUCCEEDED( result ) ) {
					IShellItemArray* items{ };
					result = dialog->GetResults( &items );
					DWORD count{ };
					if( SUCCEEDED( result ) && SUCCEEDED( result = items->GetCount( &count ) ) ) {
						for( DWORD index = 0; index < count && SUCCEEDED( result ); ++index ) {
							IShellItem* item{ };
							result = items->GetItemAt( index, &item );
							if( SUCCEEDED( result ) ) {
								result = add_path( pick, item );
								item->Release( );
							}
						}
					}
					if( items )
						items->Release( );
					if( SUCCEEDED( result ) && !pick.m_paths.empty( ) ) {
						pick.m_path = pick.m_paths.front( );
						status      = pick_status_t::picked;
					}
				}
				dialog->Release( );
			}
			if( status == pick_status_t::unavailable && pick.m_problem.empty( ) )
				pick.m_problem = "the file dialog couldn't be shown: " +
				                 system_error_text( static_cast< unsigned long >( result ) );

			CoUninitialize( );
			pick.m_status.store( status, std::memory_order_release );
		}
	}

	namespace {
		std::shared_ptr< const file_pick_t > start_pick( const char* title, const char* filter_label,
		                                                 const char* extension, bool multiple ) {
			auto pick = std::make_shared< file_pick_t >( );
			try {
				std::thread{ [ pick, title = to_wide( title ? title : "" ),
				               label     = to_wide( filter_label ? filter_label : "" ),
				               extension = to_wide( extension ? extension : "" ), multiple ] {
					run_dialog( *pick, title, label, extension, multiple );
				} }.detach( );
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
