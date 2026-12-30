#pragma once

#include "component.h"
#include "config.h"
#include "events.h"

#include <cstdint>

namespace p2sr::startup_film {
	// the startup film (os/splash.h) over the game's start and over a restart: what lies under it stands still and silent
	// until it is seen. a level's own loads have nothing to do with it.
	class StartupFilm : public SelfAdding< StartupFilm, Component > {
	public:
		StartupFilm( );

		void install( ) override;

		// a restart's film starts in the game that ends. false when it can't play.
		bool start( const char* caption );

		// what it covers is there in a second or two: it begins to leave, and hangs in the air until that is there.
		void nearly_ready( );

		// a level's own soundfade command: the game stays silent under the film, and the film's end brings the sound
		// back.
		bool fade_sound( const char* command );

		// it leaves, and the level under it waits.
		bool holding( ) const noexcept {
			return m_paused && !m_seen;
		}

	private:
		void on_frame( const frame_event_t& event );
		bool ready( const game_state_t& state );
		void end( const game_state_t& state );
		void show_game( );
		void forget( );

		setting_id_t  m_volume{ invalid_setting };
		double        m_ends{ };            // when (steady_seconds), 0 until what it covers is ready
		std::uint32_t m_frames{ };          // since the start
		std::uint32_t m_settled_frames{ };  // since what it covers last changed
		bool          m_waits{ };           // it doesn't know yet that what it covers is nearly ready
		bool          m_paused{ };          // the level under it waits
		bool          m_seen{ };            // it is over, and the menu's parts come
	};
}
