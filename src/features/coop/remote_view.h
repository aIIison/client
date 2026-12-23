#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"

#include <cstddef>
#include <cstdint>

// co-op's partner view kept open: the client holds +remote_view itself while a coop map is played,
// with a key place of its own (-1), so the player's own Remote view key still works and no bind has
// to leave it stuck (docs/re/coop.md, "+remote_view").
namespace p2sr::coop {
	// the IN_* bit a user command carries while the remote view is held.
	inline constexpr std::uint32_t button_remote_view{ 1u << 28 };

	// what it uses of the game.
	struct remote_view_sources_t {
		Events*          m_events;
		Config*          m_config;
		run_command_fn_t m_run;  // a console command
		void*            m_context;

		// a demo plays back.
		bool ( *m_demo )( void* context );
	};

	class RemoteView {
	public:
		static constexpr const char* setting{ "coop_remote_view" };
		static constexpr const char* hold_command{ "+remote_view -1" };
		static constexpr const char* release_command{ "-remote_view -1" };

		RemoteView( ) = default;
		~RemoteView( );
		RemoteView( const RemoteView& )            = delete;
		RemoteView& operator=( const RemoteView& ) = delete;

		// adds the setting and the listeners; false, with nothing added, when one couldn't be.
		bool install( const remote_view_sources_t& sources );
		void remove( );

		// something let go of every held button ("-remote_view" without a key number): hold the view again
		// if it should be.
		void reapply( );

		// an instant savestate finished: a load that worked lets go of every held button, so the view is
		// held again.
		void savestate_done( bool load, bool ok );

		// the client holds +remote_view now.
		bool held( ) const noexcept {
			return m_held;
		}

		// the row is on.
		bool wanted( ) const noexcept;

		// one line for p2sr_status: the row, the hold, and whether each player's last command carries the
		// remote view.
		void status( std::uint32_t player_buttons, std::uint32_t partner_buttons, char* out, std::size_t size ) const;

	private:
		bool listen( );

		// the row, and every moment that may have let go of the buttons.
		void on_setting( setting_id_t changed );
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_spawn( const player_spawn_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_level_end( const level_end_event_t& event );

		// holds or lets go to match the row and the map; again: sends the hold even when the client holds
		// it already (the engine ignores a second press of the same key place).
		void update( bool again );

		remote_view_sources_t m_sources{ };
		setting_id_t          m_setting{ invalid_setting };
		bool                  m_installed{ };
		bool                  m_coop_map{ };
		bool                  m_held{ };
	};
}
