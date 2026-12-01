#pragma once

#include "config.h"
#include "game_state.h"
#include "triggers/triggers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

// the practice tools' pure logic (task 3.6): bookmark slots, the segment
// loop's state machine, the split zones a loop can pick (#309) and what
// leaving practice mode puts back. No engine, and no allocation after
// construction: the tests drive it directly.
namespace p2sr::practice {

	// ---- bookmarks ---------------------------------------------------------------

	inline constexpr std::size_t bookmark_slots{ 9 };

	// one saved spot: where, looking where, moving how fast, on which map.
	struct bookmark_t {
		bool     m_set;
		char     m_map[ max_map_name ];
		vector_t m_position;
		vector_t m_angles;
		vector_t m_velocity;
	};

	// slots 1 to bookmark_slots, as the player numbers them.
	class Bookmarks {
	public:
		// false for a slot out of range or no map.
		bool save( std::size_t slot, const char* map, const player_state_t& player ) noexcept;

		// the slot's bookmark when it was saved on map; null otherwise.
		const bookmark_t* find( std::size_t slot, const char* map ) const noexcept;

		void clear( ) noexcept {
			m_slots = { };
		}

	private:
		std::array< bookmark_t, bookmark_slots > m_slots{ };
	};

	// ---- segment loops -------------------------------------------------------------

	// how close to an end bookmark counts as reaching it, in units.
	inline constexpr float segment_end_radius{ 48.0f };

	// a segment: where it starts, and where it ends (a bookmark's spot or a
	// split trigger's zone).
	struct segment_t {
		vector_t         m_start;
		vector_t         m_angles;
		bool             m_end_is_zone;
		vector_t         m_end;  // m_end_is_zone false: the spot to reach
		triggers::zone_t m_zone;
	};

	// whether point counts as the segment's end.
	bool reached_end( const segment_t& segment, const vector_t& point ) noexcept;

	// where a player can stand in a zone: its centre, on its floor.
	vector_t zone_floor( const triggers::zone_t& zone ) noexcept;

	// the loop: the tool teleports to the start, then each frame the loop
	// says whether the end was reached and how long the pass took.
	class SegmentLoop {
	public:
		void start( const segment_t& segment, std::int32_t tick ) noexcept;
		void stop( ) noexcept {
			m_running = false;
		}

		// back at the start (a teleport or the segment key): timing restarts.
		void restart( std::int32_t tick ) noexcept {
			m_start_tick = tick;
		}

		bool running( ) const noexcept {
			return m_running;
		}

		const segment_t& segment( ) const noexcept {
			return m_segment;
		}

		// one frame: true when the player reached the end, with the pass's
		// ticks; the caller teleports back and calls restart.
		bool frame( const vector_t& position, std::int32_t tick, std::int32_t& ticks ) noexcept;

	private:
		segment_t    m_segment{ };
		std::int32_t m_start_tick{ };
		bool         m_running{ };
	};

	// ---- loops between split zones (#309) ------------------------------------------

	// the zone rules the choice lists hold; a set rarely has more than a few.
	inline constexpr std::size_t max_split_zones{ 32 };
	inline constexpr std::size_t split_zone_name_length{ 64 };
	// the choices that name no zone: the set's first zone rule, and the zone
	// rule after the start in the set's order. they are the defaults, so the
	// key loops between a map's first two zones until the player picks others.
	inline constexpr const char* first_zone_choice{ "first" };
	inline constexpr const char* next_zone_choice{ "next" };

	// the start and end zone rules of a loop between splits. start and end
	// are rule names (any case) or the choices above; false when either isn't
	// a zone rule of set, or both are the same zone.
	bool pick_split_zones( const triggers::trigger_set_t& set, const char* start, const char* end, const triggers::rule_t*& first, const triggers::rule_t*& second ) noexcept;

	// the current map's split zones as the two choice lists the settings
	// show. the config reads the lists live, so they stay where they are and
	// change in place: a list ends at the first null id.
	class SplitZones {
	public:
		static constexpr std::size_t choice_count{ max_split_zones + 1 };

		SplitZones( );
		SplitZones( const SplitZones& )            = delete;
		SplitZones& operator=( const SplitZones& ) = delete;

		// the set's zone rules, in its order; a name too long for the list is
		// left out.
		void set( const triggers::trigger_set_t& set ) noexcept;
		// no map, no zones: only the first entries.
		void clear( ) noexcept;

		std::size_t count( ) const noexcept {
			return m_count;
		}

		const setting_choice_t* start_choices( ) const noexcept {
			return m_lists->m_start.data( );
		}

		const setting_choice_t* end_choices( ) const noexcept {
			return m_lists->m_end.data( );
		}

	private:
		// on the heap: the client lives on the stack in tests, and the lists
		// must not move.
		struct lists_t {
			char                                         m_names[ max_split_zones ][ split_zone_name_length ];
			std::array< setting_choice_t, choice_count > m_start;
			std::array< setting_choice_t, choice_count > m_end;
		};

		std::unique_ptr< lists_t > m_lists;
		std::size_t                m_count{ };
	};

	// ---- what leaving practice puts back ----------------------------------------

	// the game's settings the tools change, as they were before the first change.
	class Restore {
	public:
		// called before a tool changes sv_cheats or host_timescale: keeps the
		// values from before the first change only.
		void remember( std::int32_t cheats, float timescale ) noexcept;

		// noclip was switched on or off by the tools.
		void set_noclip( bool on ) noexcept {
			m_noclip = on;
		}

		bool noclip( ) const noexcept {
			return m_noclip;
		}

		bool changed( ) const noexcept {
			return m_saved || m_noclip;
		}

		// the console commands that put everything back, in order (noclip
		// first: it needs cheats); returns their count and forgets.
		static constexpr std::size_t max_commands{ 3 };
		static constexpr std::size_t command_length{ 48 };
		std::size_t                  take_commands( char ( &out )[ max_commands ][ command_length ] ) noexcept;

	private:
		bool         m_saved{ };
		std::int32_t m_cheats{ };
		float        m_timescale{ 1.0f };
		bool         m_noclip{ };
	};

	// ---- savestates -----------------------------------------------------------------

	// a savestate's name for the game's save and load: savestate_prefix and
	// the slot, 1 to bookmark_slots like a bookmark's ("p2sr_savestate_3").
	// the engine keeps the files under that name in <user data>/savestates
	// (#208). false for a slot out of range.
	bool savestate_name( std::size_t slot, char* out, std::size_t size ) noexcept;

	// a bookmark or savestate slot from text: "1" to "9"; false for anything else.
	bool parse_slot( const char* text, std::size_t& slot ) noexcept;

	// a timescale from text: 0.1 to 10; false for anything else.
	bool parse_timescale( const char* text, float& value ) noexcept;
}
