#pragma once

#include "module.h"
#include "tier1/convar.h"
#include "vstdlib/cvar.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace p2sr {
	class Report;

	// writes the lines of a command's completion callback: the command's name with each word offered that starts with
	// what is typed after it.
	class CompletionLines {
	public:
		using lines_t = char ( * )[ sdk::COMMAND_COMPLETION_ITEM_LENGTH ];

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

	// the console commands the client adds, and the engine's whose flags it takes off. disconnect( ) undoes both.
	class ConsoleCommandRegistry {
	public:
		using callback_fn_t   = sdk::ConCommand::FnCommandCallback_t;
		using completion_fn_t = sdk::ConCommand::FnCommandCompletionCallback;

		// false, and nothing can be added, without the interface or an engine command to borrow the VMT from.
		bool connect( sdk::ICvar* cvar );

		// flags are FCVAR_* values; none by default.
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
		sdk::ConVar* find_variable( const char* name ) const {
			return m_cvar && name ? static_cast< sdk::ConVar* >( m_cvar->FindCommandBase( name ) ) : nullptr;
		}

		void disconnect( );

		// the commands and variables whose restrictions are off, for the demos. each registry has a state of its own.
		void report( Report& report, const char* state ) const;

		~ConsoleCommandRegistry( ) {
			disconnect( );
		}

	private:
		struct restored_flags_t {
			sdk::ConCommandBase* m_command{ };
			int                  m_original{ };
			int                  m_removed{ };  // of those asked for, the ones it had
			ModuleWatch          m_owner;

			// what is still off because of us.
			int off( ) const noexcept {
				return m_removed & ~m_command->m_nFlags;
			}
		};

		// the words of the commands that have some; the strings are literals.
		struct command_words_t {
			const char* m_name;
			const char* m_words;
		};

		sdk::ICvar*                                       m_cvar        = nullptr;
		void*                                             m_command_vmt = nullptr;
		std::vector< std::unique_ptr< sdk::ConCommand > > m_commands;
		std::vector< command_words_t >                    m_words;
		std::vector< restored_flags_t >                   m_restored_flags;
		const char*                                       m_unchanged = "unavailable";  // report's word without any
	};

	// a command's one argument, 0 or 1; false for anything else.
	bool parse_toggle( const sdk::CCommand& command, bool& enabled ) noexcept;

	// the command's callback is code, not a callback interface. a ConVar has a VMT where a command has its callback,
	// and that is in read-only data.
	bool callback_is_code( const sdk::ConCommand& command ) noexcept;

	// the engine's console command of that name when its callback is code taking a CCommand. null for none, a ConVar or
	// a command with a callback interface.
	sdk::ConCommand* code_command( sdk::ICvar* cvar, const char* name ) noexcept;

	// one engine-owned console command whose callback is swapped for ours. the original stays callable, so the wrapper
	// decides per call whether the command goes through. game thread only.
	class CommandWrap {
	public:
		using callback_fn_t = sdk::ConCommand::FnCommandCallback_t;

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
		sdk::ConCommand* m_command{ };
		ModuleWatch      m_owner;
		callback_fn_t    m_original{ };
		callback_fn_t    m_callback{ };
	};

}
