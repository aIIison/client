#pragma once

#include "events.h"
#include "game_state.h"
#include "run/comparison.h"
#include "run/ghost.h"
#include "ticks.h"
#include "world/world_draw.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

// the route line: a soft line near the floor shows where the run you compare against goes next, from where you are on
// its way. the ghost has the run; the line starts at the player, not at the run's clock.
namespace p2sr::route_line {
	// ---- the run's way ---------------------------------------------------------

	// a corner of the line, at the feet.
	struct corner_t {
		float    m_tick;  // the run's ticks up to here, without those it stood still
		vector_t m_position;
		bool     m_after_portal;  // the run came out of a portal here: no line leads to it
	};

	// a run's way, made once when the run loads.
	struct route_t {
		// where the run was every few units: what the player's place is matched with (match_path).
		std::vector< timer::path_point_t > m_path;

		// the points of the path that come right after a portal trip.
		std::vector< std::size_t > m_portal_exits;

		// what is drawn: the path without the points that lie on a straight line.
		std::vector< corner_t > m_corners;

		// room for any run, so that building never allocates.
		void reserve( );
	};

	void build_route( const ghost::sample_t* samples, std::size_t count, route_t& route );

	// ---- following the player ---------------------------------------------------

	// where on the way the line starts. it glides after the player; when they are somewhere else at once (a restart,
	// a savestate, a shortcut) the line fades out and comes back there.
	class Follower {
	public:
		// a new attempt or another run: looks for the player from the run's start.
		void start_over( ) noexcept {
			m_match = 0;
		}

		// moves the start on, seconds after the last time. false while the line is on its way to another place.
		bool follow( const route_t& route, const vector_t& player, float seconds ) noexcept;

		// the run's ticks where the line starts.
		float tick( ) const noexcept {
			return m_tick;
		}

	private:
		std::size_t m_match{ };  // the path's point the player is at, or was at before they left the route
		float       m_tick{ };
		float       m_away{ };  // seconds until the line comes back
	};

	// ---- the line ------------------------------------------------------------------

	// the most of WorldDraw's shapes the line takes.
	inline constexpr std::size_t max_shapes{ 48 };

	// how far ahead the line goes, and over how much of that it fades out, in ticks.
	inline constexpr float ticks_ahead{ 8.0f * ticks_per_second };
	inline constexpr float fade_ticks{ 3.0f * ticks_per_second };

	// the line from a tick of the run on, into the route layer, for a player whose eyes are there. returns the shapes
	// it took.
	std::size_t draw_route( WorldDraw& draw, const route_t& route, float tick, const vector_t& eyes,
	                        std::uint32_t colour ) noexcept;

	// ---- the feature --------------------------------------------------------------

	class RouteLine {
	public:
		RouteLine( ) = default;
		~RouteLine( );
		RouteLine( const RouteLine& )            = delete;
		RouteLine& operator=( const RouteLine& ) = delete;

		// draw is null without the UI: nothing is drawn then. false when there is no memory for the route or no room
		// for a listener.
		bool install( Events& events, const ghost::Ghost& ghost, WorldDraw* draw );
		void remove( );

		// off: one branch a frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the shapes drawn in the last frame, for p2sr_status and the tests.
		std::size_t shapes( ) const noexcept {
			return m_shapes;
		}

		// the run's ticks where the line starts.
		float tick( ) const noexcept {
			return m_follower.tick( );
		}

	private:
		void on_start( const cm_timer_start_event_t& event );
		void on_restart( const restart_event_t& event );
		void on_frame( const frame_event_t& event );
		void hide( ) noexcept;

		std::atomic_bool    m_enabled{ };
		Events*             m_events{ };
		const ghost::Ghost* m_ghost{ };
		WorldDraw*          m_draw{ };

		// the run's way, and which of the ghost's runs it is.
		route_t       m_route;
		std::uint32_t m_run{ };

		Follower    m_follower;
		std::size_t m_shapes{ };
	};
}
