#pragma once

#include "abi.h"
#include "module.h"

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class ICvar;
	}

	// the engine's reload of every loaded studio model (docs/re/modpacks.md "Models"): what r_flushlod and the model detail
	// setting run. it drops the client's and the server's per-entity model data, flushes the model cache but for collision
	// and reads every loaded model again through the file system, so a model a modpack mount changed shows in the running
	// map. nothing is hooked: the command's own callback is found by name and called, in the frame the mounts changed.
	// game thread only, never per frame.
	class ModelReload {
	public:
		// the command for it is known on this OS.
		static bool supported( const game::engine_signatures_t& signatures ) noexcept;

		// false, with nothing kept, when the command is missing or isn't the engine command without arguments it should
		// be.
		bool install( sdk::ICvar* cvar, const game::engine_signatures_t& signatures );
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_reload != nullptr;
		}

		// reloads every loaded model now. false when it isn't installed or the engine module that has it is gone.
		bool reload( );

	private:
		using reload_fn_t = void( P2SR_CDECL* )( );

		reload_fn_t m_reload{ };
		ModuleWatch m_owner;
	};

}
