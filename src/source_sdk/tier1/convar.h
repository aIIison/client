#pragma once

#include "game_modules.h"
#include "signature.h"

#include <cstddef>
#include <cstdint>

// console commands and variables (the public SDK's convar.h and iconvar.h).
namespace p2sr::sdk {

	// -- m_nFlags --

	inline constexpr int FCVAR_DEVELOPMENTONLY{ 1 << 1 };

	// a command the server runs when a client sends it: the engine dispatches a connected client's string command of
	// such a name itself (docs/re/coop.md, "A guest's requests to its host").
	inline constexpr int FCVAR_GAMEDLL{ 1 << 2 };

	// left out of the console's completion; the engine still runs it (docs/re/console.md).
	inline constexpr int FCVAR_HIDDEN{ 1 << 4 };

	inline constexpr int FCVAR_PROTECTED{ 1 << 5 };  // a secret of the server's, such as sv_password
	inline constexpr int FCVAR_ARCHIVE{ 1 << 7 };    // the config has it
	inline constexpr int FCVAR_CHEAT{ 1 << 14 };

	// a variable that demos leave out, and so does the record of them.
	inline constexpr int FCVAR_DONTRECORD{ 1 << 17 };

	// the config of a game console has it. it does nothing on a PC, but the detail levels leave such a variable alone.
	inline constexpr int FCVAR_ARCHIVE_GAMECONSOLE{ 1 << 24 };

	// a command a remote server may run on this client; without it the engine refuses the server's command with a
	// warning (docs/re/coop.md).
	inline constexpr int FCVAR_SERVER_CAN_EXECUTE{ 1 << 28 };

	// -- a command's completion --

	inline constexpr int         COMMAND_COMPLETION_MAXITEMS{ 64 };
	inline constexpr std::size_t COMMAND_COMPLETION_ITEM_LENGTH{ 64 };

	// -- the types --

	// a console command as it was typed: Arg( 0 ) is its name. the engine makes it and passes it to the callback.
	class CCommand {
	public:
		static constexpr int COMMAND_MAX_ARGC{ 64 };
		static constexpr int COMMAND_MAX_LENGTH{ 512 };

		int ArgC( ) const noexcept {
			return m_nArgc;
		}

		const char* Arg( int index ) const noexcept {
			return index >= 0 && index < m_nArgc && m_ppArgv[ index ] ? m_ppArgv[ index ] : "";
		}

		// all of it, its name and what follows.
		const char* GetCommandString( ) const noexcept {
			return m_nArgc > 0 ? m_pArgSBuffer : "";
		}

	private:
		// the engine's layout. the fields only the engine reads are marked, because Clang warns about unused private
		// ones.
		int                   m_nArgc;
		[[maybe_unused]] int  m_nArgv0Size;
		char                  m_pArgSBuffer[ COMMAND_MAX_LENGTH ];
		[[maybe_unused]] char m_pArgvBuffer[ COMMAND_MAX_LENGTH ];
		const char*           m_ppArgv[ COMMAND_MAX_ARGC ];
	};

	static_assert( sizeof( CCommand ) == 1288, "Portal 2 CCommand ABI changed" );

	// Portal 2's ConCommand layout, which is older than the public Source SDK 2013's. it is checked against the shipped
	// build and SAR's public Portal 2 implementation. a command of ours borrows its VMT from one of the engine's before
	// it is registered.
	struct ConCommandBase {
		ConCommandBase( const char* name, const char* help, int flags )
		    : m_pszName{ name }, m_pszHelpString{ help }, m_nFlags{ flags } {
		}

		void*           m_vmt{ };
		ConCommandBase* m_pNext{ };
		bool            m_bRegistered{ };
		std::uint8_t    m_padding[ 3 ]{ };
		const char*     m_pszName{ };
		const char*     m_pszHelpString{ };
		int             m_nFlags{ };
	};

	struct ConCommand final : ConCommandBase {
		using FnCommandCallback_t = void ( * )( const CCommand& );

		// the console's tab completion: it gets the line typed so far, writes up to COMMAND_COMPLETION_MAXITEMS whole
		// command lines and returns how many.
		using FnCommandCompletionCallback = int ( * )( const char*, char ( * )[ COMMAND_COMPLETION_ITEM_LENGTH ] );

		ConCommand( const char* name, const char* help, FnCommandCallback_t callback, int flags = 0 )
		    : ConCommandBase{ name, help, flags }, m_fnCommandCallback{ callback }, m_bHasCompletionCallback{ false },
		      m_bUsingNewCommandCallback{ true }, m_bUsingCommandCallbackInterface{ false } {
		}

		FnCommandCallback_t         m_fnCommandCallback{ };
		FnCommandCompletionCallback m_fnCompletionCallback{ };
		bool                        m_bHasCompletionCallback   : 1;
		bool                        m_bUsingNewCommandCallback : 1;  // it takes the CCommand

		// the callbacks are interfaces, not functions. ConCommand's function constructor clears it
		// (docs/re/console.md).
		bool m_bUsingCommandCallbackInterface : 1;

		std::uint8_t m_padding_after_flags[ 3 ]{ };
	};

	// an engine-owned ConVar, only read. Portal 2 places a second VMT pointer between ConCommandBase and the public
	// value fields.
	struct ConVar final : ConCommandBase {
		void*       m_variable_vmt;
		ConVar*     m_pParent;
		const char* m_pszDefaultValue;
		char*       m_pszString;
		int         m_StringLength;
		float       m_fValue;
		int         m_nValue;

		// the variable the engine's IConVar is part of: its second VMT.
		static const ConVar* of( const void* iconvar ) noexcept {
			return reinterpret_cast< const ConVar* >( static_cast< const std::uint8_t* >( iconvar ) -
			                                          sizeof( ConCommandBase ) );
		}

		// the variable that holds the value: the parent, or this one without a parent. the name is ours.
		ConVar& holder( ) noexcept {
			return m_pParent ? *m_pParent : *this;
		}

		const ConVar& holder( ) const noexcept {
			return m_pParent ? *m_pParent : *this;
		}

		float GetFloat( ) const noexcept {
			return holder( ).m_fValue;
		}

		int GetInt( ) const noexcept {
			return holder( ).m_nValue;
		}

		// the value as text; never null.
		const char* GetString( ) const noexcept {
			const char* text = holder( ).m_pszString;
			return text ? text : "";
		}

		// the value it starts with, as text; never null.
		const char* GetDefault( ) const noexcept {
			const char* text = holder( ).m_pszDefaultValue;
			return text ? text : "";
		}
	};

	static_assert( sizeof( ConCommandBase ) == 24, "Portal 2 ConCommandBase ABI changed" );
	static_assert( sizeof( ConCommand ) == 36, "Portal 2 ConCommand ABI changed" );
	static_assert( sizeof( ConVar ) == 52, "Portal 2 ConVar ABI changed" );

	// -- the help texts --

	// the format of ConVar_PrintDescription, "%-80s - %.80s\n". two modules have that function: the engine for help and for
	// a variable typed without a value, and vstdlib for find. 1 is the part for the help text (docs/re/console.md).
	inline constexpr Signature help_formats[]{
	    { engine, "25 2D 38 30 73 20 2D 20 [1: 25 2E 38 30 73 0A 00]" },
	    { vstdlib, "25 2D 38 30 73 20 2D 20 [1: 25 2E 38 30 73 0A 00]" },
	};

}
