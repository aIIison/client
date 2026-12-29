#include "taskbar.h"

#include "text_windows.h"

#include <Windows.h>
#include <propsys.h>
#include <propkey.h>  // needs what propsys.h declares
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <filesystem>
#include <initializer_list>
#include <system_error>

#pragma comment( lib, "shell32.lib" )
#pragma comment( lib, "ole32.lib" )
#pragma comment( lib, "propsys.lib" )

namespace p2sr::os {
	namespace {
		using property_store_t = Microsoft::WRL::ComPtr< IPropertyStore >;

		// scripts/setup.iss and scripts/install.ps1 give the shortcuts the same one.
		constexpr const wchar_t* app_id = L"P2SR.Client";

		bool set_text( IPropertyStore& store, const PROPERTYKEY& key, const std::wstring& text ) {
			// the store takes a copy.
			PROPVARIANT value{ };
			value.vt      = VT_LPWSTR;
			value.pwszVal = const_cast< wchar_t* >( text.c_str( ) );

			return SUCCEEDED( store.SetValue( key, value ) );
		}

		// empty when it isn't set.
		std::wstring read_text( IPropertyStore& store, const PROPERTYKEY& key ) {
			PROPVARIANT  value{ };
			std::wstring text;

			if( SUCCEEDED( store.GetValue( key, &value ) ) && value.vt == VT_LPWSTR && value.pwszVal )
				text = value.pwszVal;

			PropVariantClear( &value );
			return text;
		}

		property_store_t open_shortcut( const std::wstring& path, GETPROPERTYSTOREFLAGS access ) {
			property_store_t store;
			SHGetPropertyStoreFromParsingName( path.c_str( ), nullptr, access, IID_PPV_ARGS( &store ) );

			return store;
		}

		// does it start the client as the client's own shortcut does, without the app ID?
		bool unclaimed( IPropertyStore& shortcut, const std::wstring& program ) {
			const std::wstring target = read_text( shortcut, PKEY_Link_TargetParsingPath );
			if( CompareStringOrdinal( target.c_str( ), -1, program.c_str( ), -1, TRUE ) != CSTR_EQUAL )
				return false;

			return read_text( shortcut, PKEY_Link_Arguments ).empty( ) &&
			       read_text( shortcut, PKEY_AppUserModel_ID ).empty( );
		}

		bool claim_pin( const std::wstring& path, const std::wstring& program ) {
			// everybody else's is only read.
			property_store_t shortcut = open_shortcut( path, GPS_DEFAULT );
			if( !shortcut || !unclaimed( *shortcut.Get( ), program ) )
				return false;

			shortcut = open_shortcut( path, GPS_READWRITE );
			if( !shortcut || !set_text( *shortcut.Get( ), PKEY_AppUserModel_ID, app_id ) || FAILED( shortcut->Commit( ) ) )
				return false;

			// the taskbar reads it again.
			SHChangeNotify( SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str( ), nullptr );
			return true;
		}
	}

	void claim_taskbar_button( ) {
		SetCurrentProcessExplicitAppUserModelID( app_id );
	}

	bool claim_window( void* window, const std::string& program ) {
		property_store_t store;
		if( program.empty( ) || !IsWindow( static_cast< HWND >( window ) ) ||
		    FAILED( SHGetPropertyStoreForWindow( static_cast< HWND >( window ), IID_PPV_ARGS( &store ) ) ) )
			return false;

		// p2sr.rc has the icon as number 1. the ID goes last: with it the taskbar reads the others.
		const std::wstring path = to_wide( program );
		return set_text( *store.Get( ), PKEY_AppUserModel_RelaunchCommand, L"\"" + path + L"\"" ) &&
		       set_text( *store.Get( ), PKEY_AppUserModel_RelaunchDisplayNameResource, L"P2SR Client" ) &&
		       set_text( *store.Get( ), PKEY_AppUserModel_RelaunchIconResource, path + L",-1" ) &&
		       set_text( *store.Get( ), PKEY_AppUserModel_ID, app_id );
	}

	void release_window( void* window ) noexcept {
		property_store_t store;
		if( FAILED( SHGetPropertyStoreForWindow( static_cast< HWND >( window ), IID_PPV_ARGS( &store ) ) ) )
			return;

		const PROPVARIANT nothing{ };

		for( const PROPERTYKEY& key : { PKEY_AppUserModel_ID, PKEY_AppUserModel_RelaunchCommand,
		                                PKEY_AppUserModel_RelaunchDisplayNameResource,
		                                PKEY_AppUserModel_RelaunchIconResource } )
			store->SetValue( key, nothing );
	}

	std::string pins_folder( ) {
		PWSTR       pinned{ };
		std::string folder;

		if( SUCCEEDED( SHGetKnownFolderPath( FOLDERID_UserPinned, 0, nullptr, &pinned ) ) )
			folder = to_utf8( pinned ) + "\\TaskBar";

		CoTaskMemFree( pinned );
		return folder;
	}

	int claim_pins( const std::string& folder, const std::string& program ) {
		const HRESULT com = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );

		const std::wstring                  own = to_wide( program );
		std::error_code                     error;
		int                                 claimed = 0;
		std::filesystem::directory_iterator file{ std::filesystem::u8path( folder ), error };

		for( ; !error && file != std::filesystem::directory_iterator{ }; file.increment( error ) )
			if( file->path( ).extension( ) == L".lnk" && claim_pin( file->path( ).native( ), own ) )
				++claimed;

		if( SUCCEEDED( com ) )
			CoUninitialize( );

		return claimed;
	}
}
