#pragma once

#include "events.h"
#include "game_state.h"
#include "run/ghost.h"
#include "run/route.h"
#include "ticks.h"
#include "world/world_draw.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// the route line: a soft line near the floor shows where the run you compare against goes next, from where you are on
// its way. the ghost has the run; the line starts at the player, not at the run's clock.
namespace p2sr::route_line {
	// ---- following the player ---------------------------------------------------

	// where on the way the line starts. it glides after the player; when they are somewhere else at once (a restart,
	// a savestate, a shortcut) the line fades out and comes back there.
	class Follower {
	public:
		// looks for the player around this point of the path from now on: the pass they are on, where the run
		// comes by twice.
		void start_at( std::size_t point ) noexcept {
			m_match = point;
		}

		// the line fades out before it comes back: it leads along another run.
		void leave( ) noexcept;

		// where on the way is the player? once a tick.
		void find( const route_t& route, const vector_t& player ) noexcept;

		// moves the start on, seconds after the last time. false while the line is on its way to another place.
		bool glide( float seconds ) noexcept;

		// the path's point the player is at, or was at before they left the route.
		std::size_t match( ) const noexcept {
			return m_match;
		}

		// the line's tick it starts from.
		float tick( ) const noexcept {
			return m_tick;
		}

	private:
		std::size_t m_match{ };
		float       m_target{ };  // the line's tick at the match
		float       m_tick{ };
		float       m_away{ };  // seconds until the line comes back
	};

	// ---- the line ------------------------------------------------------------------

	// over how many ticks the line fades out at its end.
	inline constexpr float fade_ticks{ 3.0f * ticks_per_second };

	// the line from one of its ticks on, into the route layer, for the view of one split-screen slot or every_slot.
	// returns the shapes it took.
	std::size_t draw_route( WorldDraw& draw, const route_t& route, float tick, std::uint32_t colour,
	                        std::uint8_t slot = WorldDraw::every_slot ) noexcept;

	// the player's place on the route, as a savestate keeps it.
	struct place_t {
		std::uint32_t m_run;  // which of the ghost's runs (Ghost::run_revision)
		std::size_t   m_match;
	};

	// ---- the feature --------------------------------------------------------------

	class RouteLine {
	public:
		RouteLine( ) = default;
		~RouteLine( );
		RouteLine( const RouteLine& )            = delete;
		RouteLine& operator=( const RouteLine& ) = delete;

		// draw is null without the UI: nothing is drawn then. false when there is no room for a listener.
		bool install( Events& events, const ghost::Ghost& ghost, WorldDraw* draw );
		void remove( );

		// off: one branch a frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the place a savestate keeps, and back to it when one is loaded, after the timer. with another run by now, it
		// is where that run was at the attempt's time.
		place_t save_place( ) const noexcept;
		void    restore_place( const place_t& place ) noexcept;

		// what p2sr_status says: how much is drawn, or why nothing is.
		void status( char* buffer, std::size_t size ) const noexcept;

		// the shapes drawn in the last frame.
		std::size_t shapes( ) const noexcept {
			return m_shapes;
		}

	private:
		// no tick of the game.
		static constexpr std::int32_t no_tick{ -1 };

		void on_start( const cm_timer_start_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_frame( const frame_event_t& event );
		void follow( const route_t& route, const game_state_t& state ) noexcept;
		void hide( ) noexcept;

		// whether there is a player to lead now; m_hidden says why not.
		bool wanted( const game_state_t& state ) noexcept;

		std::atomic_bool    m_enabled{ };
		Events*             m_events{ };
		const ghost::Ghost* m_ghost{ };
		WorldDraw*          m_draw{ };

		// which of the ghost's runs the line leads along, and the game's tick the player was last looked for at.
		std::uint32_t m_run{ };
		std::int32_t  m_found_tick{ no_tick };

		// nobody followed the player: their place is where the run was at the attempt's time.
		bool m_place_lost{ true };

		Follower    m_follower;
		std::size_t m_shapes{ };
		const char* m_hidden{ };  // why nobody is led; null while someone is
	};
}
