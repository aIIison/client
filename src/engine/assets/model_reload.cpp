#include "model_reload.h"

#include "console_commands.h"
#include "engine_signatures.h"
#include "interfaces/cvar.h"
#include "os.h"

namespace p2sr {

	bool ModelReload::supported( const game::engine_signatures_t& signatures ) noexcept {
		return signatures.model_reload_command != nullptr;
	}

	bool ModelReload::install( sdk::ICvar* cvar, const game::engine_signatures_t& signatures ) {
		if( installed( ) )
			return true;

		if( !cvar || !supported( signatures ) )
			return false;

		auto* command = static_cast< ConCommand* >( cvar->FindCommandBase( signatures.model_reload_command ) );
		if( !command )
			return false;

		// r_flushlod takes no arguments: its callback flags have neither the
		// CCommand bit nor the callback interface bit, and the callback is in
		// executable memory (a ConVar of that name would have its VMT there).
		constexpr std::uint8_t callback_interface{ 0x04 };
		if( ( command->m_callback_flags & ( ConCommand::new_callback | callback_interface ) ) ||
		    !command->m_fnCommandCallback )
			return false;

		os::region_t region{ };
		if( !os::query( reinterpret_cast< const void* >( command->m_fnCommandCallback ), region ) ||
		    !os::executable( region.m_protection ) )
			return false;

		m_reload = reinterpret_cast< reload_fn_t >( command->m_fnCommandCallback );
		m_owner  = ModuleWatch{ reinterpret_cast< const void* >( m_reload ) };

		return true;
	}

	void ModelReload::remove( ) noexcept {
		m_reload = nullptr;
		m_owner  = { };
	}

	bool ModelReload::reload( ) {
		if( !m_reload || !m_owner.mapped( ) )
			return false;

		m_reload( );
		return true;
	}

}
