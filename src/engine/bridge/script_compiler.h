#pragma once

#include "module.h"
#include "typed_hook.h"
#include "vscript/ivscript.h"

namespace p2sr {
	// tells a listener of every text the game gives a script machine to compile (docs/re/vscript.md). game thread only.
	class ScriptCompiler {
	public:
		struct listener_t {
			// a machine was made, for "server", "client" or "other"; and it is gone.
			void ( *m_made )( void* context, const void* machine, const char* owner ){ };
			void ( *m_gone )( void* context, const void* machine ){ };

			// a text on its way to the compiler, which may still refuse it. name: what the game calls it, empty for none.
			void ( *m_input )( void* context, const void* machine, const char* name, const char* text ){ };
			void* m_context{ };
		};

		// one at a time.
		bool install( sdk::IScriptManager* manager, const Module& module );
		void remove( );

		void listen( const listener_t& listener ) noexcept {
			m_listener = listener;
		}

		// why the listener isn't told of the texts; null while it is.
		const char* problem( ) const noexcept {
			return m_problem;
		}

	private:
		static sdk::IScriptVM*     CreateVM( const void* caller, sdk::IScriptManager* manager, sdk::ScriptLanguage_t language );
		static void                DestroyVM( sdk::IScriptManager* manager, sdk::IScriptVM* machine );
		static sdk::ScriptStatus_t Run( sdk::IScriptVM* machine, const char* script, bool wait );
		static sdk::HSCRIPT        CompileScript( sdk::IScriptVM* machine, const char* script, const char* id );

		// machine_problem( ) hooks it, or says why it can't.
		void        hook_machine( sdk::IScriptVM* machine );
		const char* machine_problem( sdk::IScriptVM* machine ) const;
		void        tell( const sdk::IScriptVM* machine, const char* name, const char* text ) const;

		static inline ScriptCompiler* m_instance{ };

		static inline Hook< sdk::IScriptVM*( sdk::IScriptManager*, sdk::ScriptLanguage_t ) >  m_CreateVM;
		static inline Hook< void( sdk::IScriptManager*, sdk::IScriptVM* ) >                   m_DestroyVM;
		static inline Hook< sdk::ScriptStatus_t( sdk::IScriptVM*, const char*, bool ) >       m_Run;
		static inline Hook< sdk::HSCRIPT( sdk::IScriptVM*, const char*, const char* ) >       m_CompileScript;

		Module      m_module;
		listener_t  m_listener{ };
		const char* m_problem{ "the client hasn't reached the game's script manager" };
	};
}
