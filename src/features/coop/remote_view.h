#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"

#include <cstddef>
#include <cstdint>

// co-op's partner view kept open (#935): with the Always show partner's view
// row on, the client holds the game's +remote_view itself for as long as a
// coop map is played, as a key held down the whole time would, so no bind
// has to leave it stuck. A '+' command run with the key number -1 takes one
// of the button's two key places for itself, and the player's own Remote view
// key, pressed and let go, takes and frees the other, so it never closes the
// view; "-remote_view -1" frees only the client's place, so turning the row
// off leaves the view open while the player's key is still down
// (docs/re/coop.md, "+remote_view"). Held again at every map load, respawn
// and restart, and after anything that let go of every held button (the
// Switch robot key, a savestate load); let go
// when the level ends and during demo playback. The stock view, changing
// nothing in play, so Run mode allows it. Nothing runs per frame.
namespace p2sr::coop {
	// the IN_* bit a user command carries while the remote view is held
	// (docs/re/coop.md, "+remote_view").
	inline constexpr std::uint32_t button_remote_view{ 1u << 28 };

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

		// adds the setting and the listeners; false, with nothing added,
		// when one couldn't be.
		bool install( const remote_view_sources_t& sources );
		void remove( );

		// something let go of every held button ("-remote_view" without a
		// key number): hold the view again if it should be.
		void reapply( );

		// an instant savestate finished: a load lets go of every held
		// button (the game's memory holds them as at the save, #801), so a
		// load that worked is followed by reapply( ).
		void savestate_done( bool load, bool ok );

		// the client holds +remote_view now.
		bool held( ) const noexcept {
			return m_held;
		}

		// the row is on.
		bool wanted( ) const noexcept;

		// one line for p2sr_status: the row, the hold, and whether each
		// player's last command carries the remote view.
		void status( std::uint32_t player_buttons, std::uint32_t partner_buttons, char* out, std::size_t size ) const;

	private:
		static void on_setting( void* context, setting_id_t changed );
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_spawn( void* context, const player_spawn_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );

		// hold or let go to match the row and the map; again sends the hold
		// even when the client holds it already (the engine ignores a second
		// press from the same key place).
		void update( bool again );

		remote_view_sources_t m_sources{ };
		setting_id_t          m_setting{ invalid_setting };
		bool                  m_installed{ };
		bool                  m_coop_map{ };
		bool                  m_held{ };
	};
}
