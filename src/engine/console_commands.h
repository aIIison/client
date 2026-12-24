#pragma once

#include "module.h"
#include "sdk.h"
#include "vstdlib/cvar.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace p2sr {

	// Portal 2's ConCommand layout, which is older than the public Source SDK 2013's. it is checked against the shipped
	// build and SAR's public Portal 2 implementation. a command of ours borrows its VMT from one of the engine's before
	// it is registered.
	struct ConCommandBase {
		ConCommandBase( const char* name, const char* help, int flags );

		void*           m_vmt{ };
		ConCommandBase* m_pNext{ };
		bool            m_bRegistered{ };
		std::uint8_t    m_padding[ 3 ]{ };
		const char*     m_pszName{ };
		const char*     m_pszHelpString{ };
		int             m_nFlags{ };
	};

	struct ConCommand final : ConCommandBase {
		using FnCommandCallback_t = void ( * )( const sdk::CCommand& );

		// the console's tab completion: it gets the line typed so far, writes up to completion_max_items whole command
		// lines and returns how many.
		using FnCommandCompletionCallback = int ( * )( const char*, char ( * )[ 64 ] );
		static constexpr int         completion_max_items{ 64 };
		static constexpr std::size_t completion_item_length{ 64 };

		// m_callback_flags: the completion callback is set; the callback takes the CCommand.
		static constexpr std::uint8_t has_completion{ 0x01 };
		static constexpr std::uint8_t new_callback{ 0x02 };

		// and the callbacks are interfaces, not functions. ConCommand's function constructor clears it
		// (docs/re/console.md).
		static constexpr std::uint8_t callback_interface{ 0x04 };

		ConCommand( const char* name, const char* help, FnCommandCallback_t callback, int flags = 0 );

		FnCommandCallback_t         m_fnCommandCallback{ };
		FnCommandCompletionCallback m_fnCompletionCallback{ };
		std::uint8_t                m_callback_flags{ };
		std::uint8_t                m_callback_padding[ 3 ]{ };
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

		float GetFloat( ) const noexcept {
			return m_pParent ? m_pParent->m_fValue : m_fValue;
		}

		int GetInt( ) const noexcept {
			return m_pParent ? m_pParent->m_nValue : m_nValue;
		}

		// the value as text; never null.
		const char* GetString( ) const noexcept {
			const char* text = m_pParent ? m_pParent->m_pszString : m_pszString;
			return text ? text : "";
		}

		// the value it starts with, as text; never null.
		const char* GetDefault( ) const noexcept {
			const char* text = m_pParent ? m_pParent->m_pszDefaultValue : m_pszDefaultValue;
			return text ? text : "";
		}
	};

	// writes the lines of a command's completion callback: the command's name with each word offered that starts with
	// what is typed after it.
	class CompletionLines {
	public:
		using lines_t = char ( * )[ ConCommand::completion_item_length ];

		CompletionLines( const char* line, lines_t lines );

		// a word that doesn't match or no longer fits is left out.
		void offer( const std::string& word );

		// each choice of a command's words ("edit|zone [name]|pick <n>") by its first word; one the player makes up,
		// such as <n>, isn't offered.
		void offer_choices( const char* words );

		const std::string& command( ) const noexcept {
			return m_command;
		}

		int count( ) const noexcept {
			return m_count;
		}

	private:
		std::string m_command;
		std::string m_typed;
		lines_t     m_lines;
		int         m_count{ };
	};

	static_assert( sizeof( ConCommandBase ) == 24, "Portal 2 ConCommandBase ABI changed" );
	static_assert( sizeof( ConCommand ) == 36, "Portal 2 ConCommand ABI changed" );
	static_assert( sizeof( ConVar ) == 52, "Portal 2 ConVar ABI changed" );

	// Source's public flag values are stable across the Portal 2 branch.
	constexpr int cvar_flag_development_only{ 1 << 1 };  // FCVAR_DEVELOPMENTONLY

	// a command the server runs when a client sends it (FCVAR_GAMEDLL): the engine dispatches a connected
	// client's string command of such a name itself (docs/re/coop.md, "A guest's requests to its host").
	constexpr int cvar_flag_game_dll{ 1 << 2 };

	// left out of the console's completion; the engine still runs it (FCVAR_HIDDEN; docs/re/console.md).
	constexpr int cvar_flag_hidden{ 1 << 4 };
	constexpr int cvar_flag_cheat{ 1 << 14 };  // FCVAR_CHEAT

	// a command a remote server may run on this client; without it the engine refuses the server's command with
	// a warning (FCVAR_SERVER_CAN_EXECUTE; docs/re/coop.md).
	constexpr int cvar_flag_server_can_execute{ 1 << 28 };

	// the console commands the client adds, and the engine's whose flags it takes off. disconnect( ) undoes both.
	class ConsoleCommandRegistry {
	public:
		using callback_fn_t   = ConCommand::FnCommandCallback_t;
		using completion_fn_t = ConCommand::FnCommandCompletionCallback;

		// false, and nothing can be added, without the interface or an engine command to borrow the VMT from.
		bool connect( sdk::ICvar* cvar );

		// flags are cvar_flag_* values; none by default.
		bool add( const char* name, const char* help, callback_fn_t callback, completion_fn_t completion = nullptr,
		          int flags = 0 );

		// a command that one of words follows, "next|prev|reset": its help ends in them, and completion gives
		// complete_words' answer.
		bool add_with_words( const char* name, const char* help, const char* words, callback_fn_t callback,
		                     completion_fn_t completion );

		// the completion of a line that starts with one of those commands: how many lines it wrote.
		int complete_words( const char* line, CompletionLines::lines_t lines ) const;

		// takes flags off an engine command or variable until disconnect( ). a second call for the same name changes
		// nothing.
		bool remove_flags( const char* name, int flags );

		// unregisters and frees one command this registry added; false when it added none of that name.
		bool remove( const char* name );

		// null when there is none. a command of that name comes back too, so check first when it could be one.
		ConVar* find_variable( const char* name ) const {
			return m_cvar && name ? static_cast< ConVar* >( m_cvar->FindCommandBase( name ) ) : nullptr;
		}

		void disconnect( );

		~ConsoleCommandRegistry( ) {
			disconnect( );
		}

	private:
		struct restored_flags_t {
			ConCommandBase* m_command{ };
			int             m_original{ };
			ModuleWatch     m_owner;
		};

		// the words of the commands that have some; the strings are literals.
		struct command_words_t {
			const char* m_name;
			const char* m_words;
		};

		sdk::ICvar*                                  m_cvar        = nullptr;
		void*                                        m_command_vmt = nullptr;
		std::vector< std::unique_ptr< ConCommand > > m_commands;
		std::vector< command_words_t >               m_words;
		std::vector< restored_flags_t >              m_restored_flags;
	};

	// the command's callback is code, not a callback interface. a ConVar has a VMT where a command has its callback,
	// and that is in read-only data.
	bool callback_is_code( const ConCommand& command ) noexcept;

	// the engine's console command of that name when its callback is code taking a CCommand. null for none, a ConVar or
	// a command with a callback interface.
	ConCommand* code_command( sdk::ICvar* cvar, const char* name ) noexcept;

	// one engine-owned console command whose callback is swapped for ours. the original stays callable, so the wrapper
	// decides per call whether the command goes through. game thread only.
	class CommandWrap {
	public:
		using callback_fn_t = ConCommand::FnCommandCallback_t;

		CommandWrap( ) = default;

		~CommandWrap( ) {
			remove( );
		}

		CommandWrap( const CommandWrap& )            = delete;
		CommandWrap& operator=( const CommandWrap& ) = delete;

		// false, and nothing changes, when there is no command of that name that code_command( ) gives.
		bool install( sdk::ICvar* cvar, const char* name, callback_fn_t callback ) noexcept;

		// puts the original back while ours is still the one in place and the command's module is still loaded.
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_command != nullptr;
		}

		// lets the command through: runs the engine's own callback.
		void call_original( const sdk::CCommand& command ) const {
			if( m_original )
				m_original( command );
		}

	private:
		ConCommand*   m_command{ };
		ModuleWatch   m_owner;
		callback_fn_t m_original{ };
		callback_fn_t m_callback{ };
	};

}
