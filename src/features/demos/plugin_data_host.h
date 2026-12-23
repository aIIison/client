#pragma once

#include <cstddef>
#include <cstdint>

// what native mods write their demo data through (sdk/p2sr_mod.h, 1.2), implemented by the demo stamps
// (demo_stamps.h). A mod's library gets the name the moderators assigned it with register_name( ) first; its
// messages then go in under that name. Game thread.
namespace p2sr::demos {
	class PluginDataHost {
	public:
		using start_fn_t = void ( * )( void* context );

		virtual ~PluginDataHost( ) = default;

		// binds name to the library at path, with the format version of its data; the demo's loaded-plugin record lists
		// it. false for a name the format doesn't allow, a reserved one, one another library has (in any case), or a
		// library that has a name already.
		virtual bool register_name( const char* library, const char* name, std::uint8_t version ) = 0;

		// one PLUGIN_DATA message under the library's name; it waits while the demo doesn't take data. false without a
		// name, a recording, or when too long.
		virtual bool write( const char* library, const void* data, std::size_t size ) = 0;
		virtual bool recording( ) const                                               = 0;

		// called when each demo file starts taking data, after the client's own: one listener (the mod loader's); null
		// removes it.
		virtual void set_start_listener( start_fn_t listener, void* context ) = 0;

		// a library loaded or unloaded: a recording lists what's loaded now.
		virtual void libraries_changed( ) = 0;
	};
}
