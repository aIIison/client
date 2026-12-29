#include "script_compiler.h"

#include "console.h"
#include "game_modules.h"

#include <cstring>

namespace p2sr {
	namespace {
		// the one language Portal 2 has a machine for.
		constexpr const char* squirrel{ "Squirrel" };

		// who made a machine, by where its call returns to.
		const char* owner_of( const void* caller ) noexcept {
			if( sdk::server( ).contains( Address{ caller } ) )
				return "server";

			return sdk::client( ).contains( Address{ caller } ) ? "client" : "other";
		}
	}

	bool ScriptCompiler::install( sdk::IScriptManager* manager, const Module& module ) {
		remove( );

		if( !manager ) {
			m_problem = "the game's script manager wasn't found";
			return false;
		}

		m_instance = this;
		m_module   = module;

		// both or none.
		if( !m_CreateVM.install_with_caller< &CreateVM >( &manager->CreateVM, module ) ||
		    !m_DestroyVM.install< &DestroyVM >( &manager->DestroyVM, module ) ) {
			remove( );
			m_problem = "the game's script manager couldn't be hooked";
			return false;
		}

		// until the first one is hooked.
		m_problem = "the game made no script machine since the client came in";

		return true;
	}

	void ScriptCompiler::remove( ) {
		m_CompileScript.remove( );
		m_Run.remove( );
		m_DestroyVM.remove( );
		m_CreateVM.remove( );

		m_instance = nullptr;
		m_problem  = "the client was taken out of the game";
	}

	// -- what the game calls --

	sdk::IScriptVM* ScriptCompiler::CreateVM( const void* caller, sdk::IScriptManager* manager,
	                                          sdk::ScriptLanguage_t language ) {
		sdk::IScriptVM* const machine = m_CreateVM.original( manager, language );
		ScriptCompiler* const self    = m_instance;

		if( !machine || !self )
			return machine;

		// every machine has the same method table: the first one's is changed.
		if( !m_CompileScript.installed( ) )
			self->hook_machine( machine );

		if( self->m_listener.m_made )
			self->m_listener.m_made( self->m_listener.m_context, machine, owner_of( caller ) );

		return machine;
	}

	void ScriptCompiler::hook_machine( sdk::IScriptVM* machine ) {
		m_problem = machine_problem( machine );

		if( m_problem )
			console_print( "[p2sr] demos: %s, so they don't say which scripts were compiled\n", m_problem );
	}

	const char* ScriptCompiler::machine_problem( sdk::IScriptVM* machine ) const {
		// another language's machine may be another class.
		const bool        whole    = m_module.contains( ( &machine->GetLanguageName ).function( ) );
		const char* const language = whole ? machine->GetLanguageName( ) : nullptr;

		if( !language || std::strcmp( language, squirrel ) != 0 )
			return "the game's script machine isn't the one the client knows";

		// both or none.
		if( m_CompileScript.install< &CompileScript >( &machine->CompileScript, m_module ) &&
		    m_Run.install< &Run >( &machine->Run, m_module ) )
			return nullptr;

		m_CompileScript.remove( );

		return "the game's script compiler couldn't be hooked";
	}

	void ScriptCompiler::DestroyVM( sdk::IScriptManager* manager, sdk::IScriptVM* machine ) {
		const ScriptCompiler* const self = m_instance;

		if( machine && self && self->m_listener.m_gone )
			self->m_listener.m_gone( self->m_listener.m_context, machine );

		m_DestroyVM.original( manager, machine );
	}

	sdk::ScriptStatus_t ScriptCompiler::Run( sdk::IScriptVM* machine, const char* script, bool wait ) {
		if( const ScriptCompiler* const self = m_instance )
			self->tell( machine, "", script );

		return m_Run.original( machine, script, wait );
	}

	sdk::HSCRIPT ScriptCompiler::CompileScript( sdk::IScriptVM* machine, const char* script, const char* id ) {
		if( const ScriptCompiler* const self = m_instance )
			self->tell( machine, id ? id : "", script );

		return m_CompileScript.original( machine, script, id );
	}

	void ScriptCompiler::tell( const sdk::IScriptVM* machine, const char* name, const char* text ) const {
		if( m_listener.m_input )
			m_listener.m_input( m_listener.m_context, machine, name, text ? text : "" );
	}
}
