#pragma once

#include "engine/cmd.h"
#include "engine/demo.h"
#include "typed_hook.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// the console's commands as they run, each with where it came from (docs/re/console.md, "Running a command").
namespace p2sr {
	namespace sdk {
		class ICvar;
		class IVEngineClient;
	}

	// what asked the console for a command.
	enum class command_origin_t : std::uint8_t {
		unknown,  // the game's own console, a script, a config or the game itself: they all look the same
		key,      // a key's bind
		client,   // the client by itself
		console,  // a line typed into the client's console
		action,   // a custom action
		release,  // the client lets go of what a key's bind holds and the game leaves held
		place,    // a value by place
	};

	struct command_asker_t {
		command_origin_t m_origin{ command_origin_t::unknown };
		std::int32_t     m_number{ };  // the key's code, or the custom action's id
	};

	// a command that ran, or that the game refused. borrowed for the call.
	struct seen_command_t {
		std::string_view m_text;  // all of it
		std::string_view m_name;
		std::string_view m_arguments;
		int              m_flags{ };  // FCVAR_*
		bool             m_ran{ };
		const char*      m_value{ };  // what the variable of that name is after it; null for a command
		command_asker_t  m_source;
	};

	// tells one listener of every command the console runs. game thread only.
	class CommandWatch {
	public:
		using seen_fn_t = void ( * )( void* context, const seen_command_t& command );

		// while it lives, what the client asks the console for comes from this source.
		class SourceScope {
		public:
			SourceScope( CommandWatch& watch, const command_asker_t& source ) noexcept
			    : m_watch{ watch }, m_before{ watch.m_source } {
				watch.m_source = source;
			}

			~SourceScope( ) {
				m_watch.m_source = m_before;
			}

			SourceScope( const SourceScope& )            = delete;
			SourceScope& operator=( const SourceScope& ) = delete;

		private:
			CommandWatch&   m_watch;
			command_asker_t m_before;
		};

		// recorder is the engine's: it hears of each command that ran. false when that couldn't be hooked.
		bool install( sdk::CDemoRecorder* recorder, sdk::ICvar* cvar, const Module& engine );
		void remove( );

		// alias tells what one of the game's aliases runs, null for none.
		void set_alias_value( const char* ( *alias )( void* context, std::string_view name ), void* context ) noexcept {
			m_alias         = alias;
			m_alias_context = context;
		}

		// null: nobody listens.
		void listen( seen_fn_t seen, void* context ) noexcept {
			m_seen         = seen;
			m_seen_context = context;
		}

		// why the listener hears nothing at all, and why nothing of the commands the game refused; null while it does.
		const char* problem( ) const noexcept;
		const char* refusals_problem( ) const noexcept;

		// the client gives the console this line next.
		static void asked( const char* line ) noexcept;

		// gives it one that runs at once, as the fixes do.
		static void run_now( sdk::IVEngineClient* engine, const char* line );

		void next_frame( ) noexcept {
			++m_frame;
		}

		// the console was done with this command.
		void tell( const char* command, bool ran );

	private:
		static void RecordCommand( sdk::CDemoRecorder* recorder, const char* command );

		static const sdk::ConCommandBase* Cmd_ExecuteCommand( int slot, const sdk::CCommand& command,
		                                                      sdk::cmd_source_t source, int client_slot );

		// a line the client asked for, and how many of its commands ran.
		struct line_t {
			std::array< char, 256 > m_text{ };
			std::uint32_t           m_frame{ };
			std::size_t             m_ran{ };
			command_asker_t         m_source;
		};

		void            remember( const char* line ) noexcept;
		command_asker_t source_of( std::string_view command ) noexcept;
		bool            runs( line_t& line, std::string_view command ) const noexcept;

		static inline CommandWatch* m_instance{ };

		static inline Hook< void( sdk::CDemoRecorder*, const char* ) > m_RecordCommand;

		static inline FunctionHook< const sdk::ConCommandBase*( int, const sdk::CCommand&, sdk::cmd_source_t, int ) >
		    m_Cmd_ExecuteCommand;

		sdk::ICvar* m_cvar{ };

		seen_fn_t m_seen{ };
		void*     m_seen_context{ };

		const char* ( *m_alias )(void* context, std::string_view name){ };
		void* m_alias_context{ };

		// what the client asks for now is from this.
		command_asker_t m_source{ command_origin_t::client };

		// the lines that haven't run yet, as far as the client knows: the oldest one is overwritten.
		std::array< line_t, 32 > m_lines{ };
		std::size_t              m_next{ };
		std::uint32_t            m_frame{ };
	};
}
