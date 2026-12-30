#pragma once

#include "events.h"
#include "feature.h"
#include "tier1/convar.h"

#include <string>

namespace p2sr {
	namespace sdk {
		class IVEngineClient;
	}

	// multicore: mat_queue_mode 2 moves the drawing onto the render thread. the video options save 0 for "Multicore
	// rendering: Disabled", and Portal Stories: Mel's maps force 0 at every spawn, after LevelInit, so every frame checks
	// it. the engine's own command path sets it, so its change callback always runs. game thread only.
	class Multicore : public Feature< Multicore > {
	public:
		Multicore( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		void on_frame( const frame_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );

		// while a savestate is on its way, mat_queue_mode is left alone, and QueuedFrames keeps nothing of the engine's
		// threads.
		void hold( bool held ) noexcept {
			m_held = held;
		}

		bool held( ) const noexcept {
			return m_held;
		}

	private:
		// sets it to 2, and puts back the one the game had.
		void enforce( );
		void restore( );

		sdk::ConVar*         m_queue_mode{ };
		sdk::IVEngineClient* m_engine_client{ };

		bool m_held{ };
		bool m_forced{ };
		int  m_original{ };      // the game's own, while it is forced
		int  m_last_seen{ -1 };  // the last value after it was set, so each change is told once
	};

}
