#pragma once

#include "abi.h"
#include "interfaces.h"
#include "module.h"
#include "sdk.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace p2sr {

	// Portal 2's ConCommand ABI predates the public Source SDK 2013 ICvar layout.
	// these fields are validated against the shipped build and SAR's public
	// Portal 2 implementation. the engine-owned VMT is copied from an
	// existing command before registration.
	struct ConCommandBase {
		ConCommandBase( const char* name, const char* help, int flags );

		void*           m_vmt{ };
		ConCommandBase* m_next{ };
		bool            m_registered{ };
		std::uint8_t    m_padding[ 3 ]{ };
		const char*     m_name{ };
		const char*     m_help{ };
		int             m_flags{ };
	};

	struct ConCommand final : ConCommandBase {
		using callback_fn_t = void( P2SR_CDECL* )( const sdk::CCommand& );

		// the console's tab completion: the line typed so far in, up to
		// completion_max_items whole command lines out, the count returned.
		using completion_callback_fn_t = int( P2SR_CDECL* )( const char*, char ( * )[ 64 ] );
		static constexpr int         completion_max_items{ 64 };
		static constexpr std::size_t completion_item_length{ 64 };

		// m_callback_flags: the completion callback is set; the callback takes
		// the CCommand.
		static constexpr std::uint8_t has_completion{ 0x01 };
		static constexpr std::uint8_t new_callback{ 0x02 };

		// the callbacks are interfaces, not functions; ConCommand's function
		// constructor clears it (docs/re/console.md).
		static constexpr std::uint8_t callback_interface{ 0x04 };

		ConCommand( const char* name, const char* help, callback_fn_t callback, int flags = 0 );

		callback_fn_t            m_callback{ };
		completion_callback_fn_t m_completion_callback{ };
		std::uint8_t             m_callback_flags{ };
		std::uint8_t             m_callback_padding[ 3 ]{ };
	};

	// read-only view of an engine-owned ConVar. Portal 2 places a second VMT
	// pointer between ConCommandBase and the public value fields.
	struct ConVar final : ConCommandBase {
		void*       m_variable_vmt;
		ConVar*     m_parent;
		const char* m_default;
		char*       m_string;
		int         m_string_length;
		float       m_float;
		int         m_integer;

		// the variable the engine's IConVar is part of: its second VMT.
		static const ConVar* of( const void* iconvar ) noexcept {
			return reinterpret_cast< const ConVar* >( static_cast< const std::uint8_t* >( iconvar ) -
			                                          sizeof( ConCommandBase ) );
		}

		float value_float( ) const noexcept {
			return m_parent ? m_parent->m_float : m_float;
		}

		int value_integer( ) const noexcept {
			return m_parent ? m_parent->m_integer : m_integer;
		}

		// the value as text; never null.
		const char* value_text( ) const noexcept {
			const char* text = m_parent ? m_parent->m_string : m_string;
			return text ? text : "";
		}
	};

	static_assert( sizeof( ConCommandBase ) == 24, "Portal 2 ConCommandBase ABI changed" );
	static_assert( sizeof( ConCommand ) == 36, "Portal 2 ConCommand ABI changed" );
	static_assert( sizeof( ConVar ) == 52, "Portal 2 ConVar ABI changed" );

	// Source's public flag values are stable across the Portal 2 branch.
	constexpr int cvar_flag_development_only{ 1 << 1 };

	// a command the server runs when a client sends it (FCVAR_GAMEDLL): the
	// engine dispatches a connected client's string command of such a name
	// itself (docs/re/coop.md, "A guest's requests to its host").
	constexpr int cvar_flag_game_dll{ 1 << 2 };
	constexpr int cvar_flag_hidden{ 1 << 4 };
	constexpr int cvar_flag_cheat{ 1 << 14 };

	// a ConVar the engine sends to the server with the player's settings
	// (docs/re/coop.md, "Userinfo settings").
	constexpr int cvar_flag_userinfo{ 1 << 9 };

	// a command a remote server may run on this client; without it the
	// engine refuses the server's command with a warning (docs/re/coop.md).
	constexpr int cvar_flag_server_can_execute{ 1 << 28 };

	class ConsoleCommandRegistry {
	public:
		using callback_fn_t   = ConCommand::callback_fn_t;
		using completion_fn_t = ConCommand::completion_callback_fn_t;
		bool connect( sdk::ICvar* cvar );

		// flags are cvar_flag_* values; none by default.
		bool add( const char* name, const char* help, callback_fn_t callback, completion_fn_t completion = nullptr,
		          int flags = 0 );
		bool remove_flags( const char* name, int flags );

		// unregisters and frees one command this registry added; false when it
		// added none of that name.
		bool    remove( const char* name );
		ConVar* find_variable( const char* name ) const {
			return m_cvar && name ? static_cast< ConVar* >( m_cvar->FindCommand( name ) ) : nullptr;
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

		sdk::ICvar*                                  m_cvar        = nullptr;
		void*                                        m_command_vmt = nullptr;
		std::vector< std::unique_ptr< ConCommand > > m_commands;
		std::vector< restored_flags_t >              m_restored_flags;
	};

	// the engine's console command of that name when it is one whose
	// callback is code taking a CCommand; null for none, a ConVar or a
	// command with a callback interface.
	ConCommand* code_command( sdk::ICvar* cvar, const char* name ) noexcept;

	// one engine-owned console command whose callback is swapped for ours:
	// the original stays callable, so the wrapper decides per call
	// whether the command goes through. remove( ) puts the original back
	// while ours is still the one in place and the command's module is
	// still loaded. Game thread only.
	class CommandWrap {
	public:
		using callback_fn_t = ConCommand::callback_fn_t;

		CommandWrap( ) = default;
		~CommandWrap( ) {
			remove( );
		}

		CommandWrap( const CommandWrap& )            = delete;
		CommandWrap& operator=( const CommandWrap& ) = delete;

		// false when there is no command of that name, or it isn't a command
		// taking a CCommand whose callback is code (a ConVar has a VMT where
		// a command has its callback): then nothing changes.
		bool install( sdk::ICvar* cvar, const char* name, callback_fn_t callback ) noexcept;
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_command != nullptr;
		}

		// let the command through: the engine's own callback.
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
