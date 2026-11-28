#pragma once

#include "game_state.h"
#include "interfaces/server.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the engine bridge's decisions, kept apart from the hooks so the tests
	// can drive them without the game. nothing here allocates.

	// the whole ticks a timer value counts, rounded to the nearest tick: the
	// game adds one interval per tick, so float error never reaches half a tick.
	std::int32_t ticks_from_seconds( float seconds, float interval ) noexcept;

	// copy a map name the way game_state_t keeps it: without a leading
	// "maps/" and a trailing ".bsp", with '/' separators, cut to fit.
	void copy_map_name( const char* name, char* out, std::size_t size ) noexcept;

	// an input's parameter as text: strings as they are, numbers in the
	// shortest form, vectors and colours as space-separated parts, and
	// empty for no value or one that has no text form.
	void format_variant( const sdk::variant_t& value, char* out, std::size_t size ) noexcept;

	// what one call to CmTimerTracker changed; a stop and then a start can
	// both happen in one call when the timer was reset.
	struct cm_timer_change_t {
		bool         m_stopped;
		std::int32_t m_stop_tick;
		std::int32_t m_ticks;  // the time the game's timer counted, in ticks
		bool         m_finished;
		bool         m_started;
		std::int32_t m_start_tick;
	};

	// follows the game's challenge mode timer. Portal 2 keeps it as the
	// player's seconds-taken statistic, which the server adds the frame time
	// to every tick and which is what it submits when the chamber is done
	// (docs/re/engine_events.md), so the bridge samples it once per server
	// tick and reports where it started and stopped.
	class CmTimerTracker {
	public:
		// one server tick. the timer starts once the value counts in a
		// challenge mode map, and a value that drops was reset (the attempt
		// ended without finishing and a new one began).
		cm_timer_change_t sample( bool challenge_mode, float seconds, std::int32_t tick, float interval ) noexcept;

		// the player reached the end flags with this value: the chamber is done.
		cm_timer_change_t finish( float seconds, std::int32_t tick, float interval ) noexcept;

		// the level ends; a running attempt stops unfinished.
		cm_timer_change_t level_end( std::int32_t tick ) noexcept;

		bool running( ) const noexcept {
			return m_running;
		}

	private:
		cm_timer_change_t stop( std::int32_t tick, bool finished ) noexcept;

		bool         m_running{ };
		bool         m_finished{ };  // stopped at the flags; waits for a reset or a new level
		float        m_seconds{ };   // the last value seen
		std::int32_t m_ticks{ };     // the last value seen, in ticks
	};

	// the level lifecycle from the client's level hooks and a look at the
	// engine every frame: map_loaded once a map's entities are in,
	// level_start once the game runs it, level_end when it shuts down, and
	// restart when the same map comes back without a trip to the menu.
	class LevelTracker {
	public:
		// the client loaded the map's entities. true: fire map_loaded.
		bool map_loaded( const char* map ) noexcept;

		// once per frame. true: fire level_start, with restart first when set.
		bool frame( bool connected, bool in_game, bool loading, bool& restart ) noexcept;

		// the client shuts the level down. true: fire level_end.
		bool level_shutdown( ) noexcept;

		// the current map; empty in the menu.
		const char* map( ) const noexcept {
			return m_map;
		}

		// between map_loaded and level_shutdown.
		bool loaded( ) const noexcept {
			return m_loaded;
		}

		// between level_start and level_shutdown.
		bool running( ) const noexcept {
			return m_running;
		}

	private:
		char m_map[ max_map_name ]{ };
		char m_previous[ max_map_name ]{ };  // the map that last shut down
		bool m_loaded{ };
		bool m_running{ };
		bool m_menu{ true };  // the client was disconnected since the last level
	};

	// what the client reads from its command line.
	struct launch_options_t {
		const char* m_data;  // -p2sr_data <path>: the user data folder; null when absent
		bool        m_safe;  // -p2sr_safe: start with every mod disabled
	};

	// the arguments are borrowed; m_data points into them.
	launch_options_t parse_launch_options( int count, const char* const* arguments ) noexcept;

}
