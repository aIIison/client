#pragma once

#include "component.h"
#include "events.h"
#include "resume.h"

#include <cstdint>
#include <string>

namespace p2sr::game_restart {
	// the one-click restarts that switch instant savestates: out of this game, and back where the player was in the next.
	// instant savestates are no setting: the badge offers a restart that changes them for one game, which writes the
	// resume file, starts p2sr again and quits. the next start goes back where the player was.
	class GameRestart : public SelfAdding< GameRestart, Component > {
	public:
		GameRestart( );

		void install( ) override;
		void first_frame( ) override;

		// before the client starts: this start is a restart's, which goes back there.
		void came_from( const resume_t& resume );

		// the boot step can start the game again: the real game, on an OS that has the relaunch.
		bool can_restart( ) const;

		// closes this game and starts the next, with instant savestates or without. a game test's names the script the
		// next start runs.
		bool restart( bool instant );
		void set_test_script( const char* script ) {
			m_test_script = script;
		}

		// it has something to go back to, and hasn't yet.
		bool waiting( ) const noexcept {
			return m_waiting;
		}

		bool goes_to_map( ) const {
			return m_waiting && plan( m_resume ).m_action == action_t::start_map;
		}

		// the resumed map's players aren't at their spots yet.
		bool placing( ) const noexcept {
			return m_placing;
		}

		// what the boot screen of a restart's start says; null in any other.
		const char* start_caption( ) const noexcept {
			return m_waiting ? caption( m_resume.m_instant ) : nullptr;
		}

	private:
		// what the switching screen and the next boot screen say.
		static const char* caption( bool instant ) noexcept;

		// the way out, a frame at a time.
		void switch_frame( const frame_event_t& event );
		void wait_for_splash( );
		bool open_switching( );
		void save_switch_picture( );
		void start_cover( );
		void quit_under_cover( );
		void stop_switching( );
		bool launch_restart( bool instant, const std::string& picture );

		// the way back in the next start.
		void resume_frame( const frame_event_t& event );
		void resume( );
		bool start_resumed_map( bool place );
		bool open_resumed_screen( );
		void tell_resumed( const plan_t& plan, bool went );

		// Practice's players go back to their spots once the map runs.
		void resume_place( const level_start_event_t& event );
		void resume_place_frame( const frame_event_t& event );
		bool place_players( );

		// the way out: the switching screen fades in, its frame is saved for the cover, the boot step starts, and this
		// game quits once the cover shows. with the startup film none of that is seen: the boot step starts and this
		// game quits once the film covers it.
		enum class step_t : std::uint8_t {
			none,
			filming,
			fading,
			saving,
			covering
		};

		step_t        m_step{ step_t::none };
		bool          m_instant{ };
		std::uint32_t m_process{ };   // the boot step started again
		float         m_seconds{ };   // in this step
		std::string   m_picture;      // the switching screen's frame, for the cover
		std::string   m_test_script;  // p2sr_test_restart's script for the next start (test mode)

		// the restart this start came from.
		resume_t      m_resume;
		bool          m_waiting{ };     // m_resume holds one, not yet gone back to
		std::uint32_t m_frames{ };      // the main menu has been up, or the resumed map has run
		bool          m_cover_gone{ };  // the first frame closed any cover the boot screen didn't take
		bool          m_placing{ };
	};
}
