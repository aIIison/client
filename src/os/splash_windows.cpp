#include "splash.h"

#include "process_windows.h"
#include "splash_messages_windows.h"
#include "text_windows.h"

#include <Windows.h>

#include <cwchar>
#include <string>

namespace p2sr::os {
	namespace {
		// the film's process, for this one and for the game that a restart starts. process environment only.
		constexpr const wchar_t* process_variable = L"P2SR_SPLASH";

		// how long the film may take to answer: it does between two pictures. that the game is ready is said only once,
		// so there it may be late.
		constexpr UINT answer_ms       = 200;
		constexpr UINT ready_answer_ms = 2000;

		DWORD film_process( ) {
			wchar_t value[ 16 ]{ };
			GetEnvironmentVariableW( process_variable, value, 16 );

			return std::wcstoul( value, nullptr, 10 );
		}

		// the film's window; null before it has one, and once it is over.
		HWND film_window( ) {
			const DWORD film = film_process( );

			HWND window{ };
			while( film && ( window = FindWindowExW( nullptr, window, splash_message::window_class, nullptr ) ) != nullptr ) {
				DWORD process{ };
				GetWindowThreadProcessId( window, &process );

				if( process == film )
					return window;
			}

			return nullptr;
		}

		// what the film answers; 0 without one.
		DWORD_PTR ask( UINT message, WPARAM wparam = 0, UINT wait_ms = answer_ms, LPARAM lparam = 0 ) {
			DWORD_PTR  answer{ };
			const HWND window = film_window( );
			if( window )
				SendMessageTimeoutW( window, message, wparam, lparam, SMTO_ABORTIFHUNG, wait_ms, &answer );

			return answer;
		}
	}

	bool splash_installed( const std::string& client_folder ) {
		for( const wchar_t* const file : { L"\\p2sr_splash.exe", L"\\splash\\film.mp4" } )
			if( GetFileAttributesW( ( to_wide( client_folder ) + file ).c_str( ) ) == INVALID_FILE_ATTRIBUTES )
				return false;

		return true;
	}

	bool start_splash( const std::string& client_folder, const std::string& user_data, std::int32_t volume,
	                   const std::string& caption, const splash_question_t* question ) {
		if( !splash_installed( client_folder ) )
			return false;

		const std::wstring program = to_wide( client_folder ) + L"\\p2sr_splash.exe";
		const std::wstring film    = to_wide( client_folder ) + L"\\splash";

		std::wstring command_line = L"\"" + program + L"\" \"" + film + L"\" \"" + to_wide( user_data ) + L"\" " +
		                            std::to_wstring( volume ) + L" " + std::to_wstring( GetCurrentProcessId( ) ) + L" \"" +
		                            to_wide( caption ) + L"\"";
		if( question )
			command_line += L" \"" + to_wide( question->m_game_folder ) + L"\" " + std::to_wstring( question->m_menu_volume );

		// Steam's overlay is the game's: its messages would show in the film.
		SetEnvironmentVariableW( L"SteamNoOverlayUIDrawing", L"1" );

		// a Windows without a part of what plays it (an N edition has no Media Foundation) would say so in a box.
		const UINT error_mode = SetErrorMode( SEM_FAILCRITICALERRORS );

		DWORD       process{ };
		const DWORD error = start_process( program, command_line, process );

		SetErrorMode( error_mode );
		SetEnvironmentVariableW( L"SteamNoOverlayUIDrawing", nullptr );

		if( error != ERROR_SUCCESS )
			return false;

		// the film may take the keyboard from this game, to hand it to the next one.
		AllowSetForegroundWindow( process );
		SetEnvironmentVariableW( process_variable, std::to_wstring( process ).c_str( ) );
		return true;
	}

	bool splash_plays( ) {
		if( const HWND window = film_window( ) )
			return !GetPropW( window, splash_message::over_mark );

		// it has just started, or it is over.
		const DWORD  film    = film_process( );
		const HANDLE process = film ? OpenProcess( SYNCHRONIZE, FALSE, film ) : nullptr;
		if( !process )
			return false;

		const bool runs = WaitForSingleObject( process, 0 ) == WAIT_TIMEOUT;
		CloseHandle( process );
		return runs;
	}

	bool splash_covers( ) {
		return ask( splash_message::covers ) != 0;
	}

	choice_t wait_for_splash_answer( ) {
		constexpr DWORD look_ms = 15;

		while( splash_plays( ) ) {
			if( const DWORD_PTR answer = ask( splash_message::choice ) )
				return static_cast< choice_t >( answer - 1 );

			Sleep( look_ms );
		}

		return choice_t::unavailable;
	}

	void hand_over_splash( std::uint32_t process ) {
		ask( splash_message::game, process );
	}

	bool say_on_splash( const std::string& text ) {
		COPYDATASTRUCT said{ };
		said.dwData = splash_message::text;
		said.cbData = static_cast< DWORD >( text.size( ) );
		said.lpData = const_cast< char* >( text.data( ) );

		return ask( WM_COPYDATA, 0, answer_ms, reinterpret_cast< LPARAM >( &said ) ) != 0;
	}

	bool prepare_splash_end( ) {
		return ask( splash_message::nearly ) != 0;
	}

	float end_splash( ) {
		return static_cast< float >( ask( splash_message::ready, 0, ready_answer_ms ) ) / 1000.0f;
	}

	void close_splash( ) {
		ask( splash_message::close );
	}
}
