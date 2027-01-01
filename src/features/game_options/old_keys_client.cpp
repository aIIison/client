#include "old_keys.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "ui.h"

#include <cstddef>

namespace p2sr::game_options {
	// the client's old key settings become game binds, and a first start gives Restart its key. at the first frame it
	// would be too early: the game's config runs a second time a little later and starts with unbindall.
	class OldKeys : public SelfAdding< OldKeys, Component > {
	public:
		OldKeys( ) : SelfAdding{ "old_keys", stage_t::settings } {
		}

		void install( ) override {
			listen< &OldKeys::on_level_start >( );
		}

	private:
		void on_level_start( const level_start_event_t& ) {
			// once per session.
			if( m_moved )
				return;

			m_moved = true;

			// how to read a bind and set one.
			sources_t binds{ };
			binds.m_context = &client( );
			binds.m_binding = engine_callback< &EngineBridge::key_binding >;
			binds.m_command = member_callback< &Client::run_command >;

			// move them.
			const bool restarted = game_restart_bound( binds );
			move_old_commands( binds );
			const std::size_t moved = move_old_keys( config( ), binds );

			// tell the player how many keys changed.
			if( moved > 0 )
				console_detail( "[p2sr] binds: %u key%s got the client's commands (the Keys & mouse page lists them)\n",
				                static_cast< unsigned >( moved ), moved == 1 ? "" : "s" );

			// a key that restarted only the level starts a whole run again from now on.
			if( moved > 0 && restarted )
				ui( ).toast( restart_moved_text, toast_t::warning );
		}

		bool m_moved{ };
	};
}
