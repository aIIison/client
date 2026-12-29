#pragma once

#include "function.h"
#include "module.h"

namespace p2sr {

	namespace sdk {
		class ICvar;
	}

	// the engine's reload of every loaded studio model (docs/re/modpacks.md "Models"), as r_flushlod runs it: every
	// model is read again through the file system, so one a modpack mount changed shows in the running map. nothing is
	// hooked: the command's own callback is found by name and called. game thread only, never per frame.
	class ModelReload {
	public:
		// false, with nothing kept, when the command is missing or isn't the engine command without arguments it should
		// be.
		bool install( sdk::ICvar* cvar );
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_reload != nullptr;
		}

		// reloads every loaded model now. false when it isn't installed or the engine module that has it is gone.
		bool reload( );

	private:
		using reload_fn_t = function_pointer_t< Free< void( ) > >;

		reload_fn_t m_reload{ };
		ModuleWatch m_owner;
	};

}
