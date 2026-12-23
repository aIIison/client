#include "user_data.h"

#include "text_windows.h"

#include <Windows.h>

#include <ctime>

namespace p2sr::os {
	std::string user_data_folder( ) {
		const DWORD length = GetEnvironmentVariableW( L"APPDATA", nullptr, 0 );
		if( length == 0 )
			return { };

		std::wstring folder( length, L'\0' );
		folder.resize( GetEnvironmentVariableW( L"APPDATA", folder.data( ), length ) );

		if( folder.empty( ) )
			return { };

		return to_utf8_path( folder.data( ), folder.size( ) ) + "/P2SR Client";
	}

	std::string user_data_folder( const std::string& data_switch ) {
		if( data_switch.empty( ) )
			return user_data_folder( );

		std::string folder = data_switch;
		for( char& character : folder ) {
			if( character == '\\' )
				character = '/';
		}

		return folder;
	}

	void local_time_text( char ( &out )[ 32 ] ) noexcept {
		SYSTEMTIME time{ };
		GetLocalTime( &time );
		std::snprintf( out, sizeof( out ), "%02u:%02u:%02u.%03u", time.wHour, time.wMinute, time.wSecond,
		               time.wMilliseconds );
	}

	std::int64_t local_offset_seconds( std::int64_t unix_time ) noexcept {
		const __time64_t time = unix_time;
		std::tm          local{ };
		if( _localtime64_s( &local, &time ) != 0 )
			return 0;

		// the local fields read as UTC, less the time itself.
		const __time64_t as_utc = _mkgmtime64( &local );
		return as_utc == -1 ? 0 : static_cast< std::int64_t >( as_utc - time );
	}

	bool append_file( const std::string& path, const char* data, std::size_t size ) {
		const HANDLE file = CreateFileW( to_wide_path( path ).c_str( ), FILE_APPEND_DATA,
		                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
		                                 FILE_ATTRIBUTE_NORMAL, nullptr );
		if( file == INVALID_HANDLE_VALUE )
			return false;

		DWORD      written{ };
		const bool ok = size == 0 ||
		                ( WriteFile( file, data, static_cast< DWORD >( size ), &written, nullptr ) && written == size );
		CloseHandle( file );

		return ok;
	}

	std::string environment_variable( const char* name ) {
		const std::wstring wide_name = to_wide( name );
		const DWORD        length    = GetEnvironmentVariableW( wide_name.c_str( ), nullptr, 0 );
		if( length == 0 )
			return { };

		std::wstring value( length, L'\0' );
		value.resize( GetEnvironmentVariableW( wide_name.c_str( ), value.data( ), length ) );

		return to_utf8( value );
	}

	void set_environment_default( const char* name, const std::string& value ) {
		const std::wstring wide_name = to_wide( name );
		if( GetEnvironmentVariableW( wide_name.c_str( ), nullptr, 0 ) == 0 )
			SetEnvironmentVariableW( wide_name.c_str( ), to_wide( value ).c_str( ) );
	}

	void set_environment_variable( const char* name, const std::string& value ) {
		SetEnvironmentVariableW( to_wide( name ).c_str( ), value.empty( ) ? nullptr : to_wide( value ).c_str( ) );
	}

	void add_environment_list( const char* name, const std::string& value ) {
		const std::wstring wide_name = to_wide( name );
		const std::string  current   = environment_variable( name );

		const std::string joined = join_environment_list( current, value, ';' );
		if( joined != current )
			SetEnvironmentVariableW( wide_name.c_str( ), to_wide( joined ).c_str( ) );
	}

	bool loader_ignores_environment( ) noexcept {
		HANDLE token{ };
		if( !OpenProcessToken( GetCurrentProcess( ), TOKEN_QUERY, &token ) )
			return false;

		// a TOKEN_MANDATORY_LABEL: the label's SID, whose last sub-authority
		// is the integrity level.
		alignas(
		    TOKEN_MANDATORY_LABEL ) unsigned char label[ sizeof( TOKEN_MANDATORY_LABEL ) + SECURITY_MAX_SID_SIZE ]{ };

		DWORD      size{ };
		const bool read = GetTokenInformation( token, TokenIntegrityLevel, label, sizeof( label ), &size ) != 0;
		CloseHandle( token );

		if( !read )
			return false;

		const PSID sid = reinterpret_cast< const TOKEN_MANDATORY_LABEL* >( label )->Label.Sid;
		return *GetSidSubAuthority( sid, *GetSidSubAuthorityCount( sid ) - 1u ) > SECURITY_MANDATORY_MEDIUM_RID;
	}
}
