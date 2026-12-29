#include "dialog.h"

#include "text_windows.h"

#include <Windows.h>

#include <CommCtrl.h>

namespace p2sr::os {
	namespace {
		constexpr int first_id{ 100 };
		constexpr int second_id{ 101 };

		// p2sr.rc: the Common Controls 6 manifest, which has the Task dialog,
		// and the client's icon.
		constexpr WORD controls_manifest{ 100 };
		constexpr WORD client_icon{ 1 };

		using task_dialog_fn_t = HRESULT( WINAPI* )( const TASKDIALOGCONFIG* config, int* button, int* radio,
		                                             BOOL* checked );

		// the dialog's texts, as the Task dialog takes them.
		struct texts_t {
			std::wstring m_title;
			std::wstring m_heading;
			std::wstring m_text;
			std::wstring m_first;
			std::wstring m_second;
		};

		// the two choices are command links: a choice's second line is the note
		// under it. cancelling (Escape, the close box) is the second choice.
		choice_t show( task_dialog_fn_t task_dialog, const texts_t& texts, std::string& problem ) {
			const TASKDIALOG_BUTTON buttons[]{ { first_id, texts.m_first.c_str( ) },
			                                   { second_id, texts.m_second.c_str( ) } };

			TASKDIALOGCONFIG config{ };
			config.cbSize             = sizeof( config );
			config.hInstance          = GetModuleHandleW( nullptr );
			config.dwFlags            = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
			config.pszWindowTitle     = texts.m_title.c_str( );
			config.pszMainIcon        = MAKEINTRESOURCEW( client_icon );
			config.pszMainInstruction = texts.m_heading.c_str( );
			config.pszContent         = texts.m_text.c_str( );
			config.cButtons           = 2;
			config.pButtons           = buttons;
			config.nDefaultButton     = second_id;

			int           pressed = 0;
			const HRESULT result  = task_dialog( &config, &pressed, nullptr, nullptr );
			if( FAILED( result ) ) {
				problem = "the Task dialog couldn't be shown: " +
				          system_error_text( static_cast< unsigned long >( result ) );

				return choice_t::unavailable;
			}

			return pressed == first_id ? choice_t::first : choice_t::second;
		}
	}

	choice_t ask_two( const char* title, const char* heading, const char* text, const char* first, const char* second,
	                  std::string& problem ) {
		// Common Controls 6 only around the dialog, so the game's process
		// keeps the controls it has always had.
		ACTCTXW context{ };
		context.cbSize         = sizeof( context );
		context.dwFlags        = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
		context.hModule        = GetModuleHandleW( nullptr );
		context.lpResourceName = MAKEINTRESOURCEW( controls_manifest );

		const HANDLE activation = CreateActCtxW( &context );
		if( activation == INVALID_HANDLE_VALUE ) {
			problem = "Common Controls 6 couldn't be activated: " + system_error_text( GetLastError( ) );
			return choice_t::unavailable;
		}

		ULONG_PTR  cookie{ };
		const bool active = ActivateActCtx( activation, &cookie ) != FALSE;

		// the dialog itself, from the library that manifest names.
		const HMODULE controls = active ? LoadLibraryW( L"comctl32.dll" ) : nullptr;
		const auto    task_dialog =
            controls ? reinterpret_cast< task_dialog_fn_t >( GetProcAddress( controls, "TaskDialogIndirect" ) )
		                : nullptr;

		choice_t choice = choice_t::unavailable;

		if( !task_dialog )
			problem = "the Task dialog isn't available: " + system_error_text( GetLastError( ) );
		else {
			texts_t texts;
			texts.m_title   = to_wide( title );
			texts.m_heading = to_wide( heading );
			texts.m_text    = to_wide( text );
			texts.m_first   = to_wide( first );
			texts.m_second  = to_wide( second );

			choice = show( task_dialog, texts, problem );
		}

		// the game gets its own controls back.
		if( controls )
			FreeLibrary( controls );

		if( active )
			DeactivateActCtx( 0, cookie );

		ReleaseActCtx( activation );

		return choice;
	}

	void show_error( const char* title, const std::string& text ) {
		MessageBoxW( nullptr, to_wide( text ).c_str( ), to_wide( title ).c_str( ), MB_OK | MB_ICONERROR );
	}
}
