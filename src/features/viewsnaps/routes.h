#pragma once

#include "settings/row_places.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// viewsnap routes (docs/viewsnaps-plan.md): per map, the steps a runner arms
// one after another. A step says where the view starts (a view the player
// can reach the same way every time, like the pitch clamp) and where one
// count on each axis takes it; snap_math.h turns a step into the settings
// that do it. Built-in routes come from srconfigs (srconfigs_routes.h), the
// player's own from the config. Plain data, portable; never per frame.
namespace p2sr::viewsnaps {
	enum class snap_kind_t : std::uint8_t {
		full,        // from (pitch, yaw) to (pitch, yaw): srconfigs' viewsnap
		pitch_only,  // from and to pitch; horizontal counts don't turn
		yaw_only,    // from and to yaw; vertical counts barely turn
		turn,        // m_turn degrees of yaw per count, pitch held: sens_horiz_only(_snap)
		fixed,       // sensitivity m_to_pitch, m_yaw m_to_yaw as given: srconfigs' set_sens
	};

	struct snap_step_t {
		float         m_from_pitch{ };
		float         m_from_yaw{ };
		float         m_to_pitch{ };  // fixed: the sensitivity
		float         m_to_yaw{ };    // fixed: m_yaw
		snap_kind_t   m_kind{ snap_kind_t::full };
		float         m_mini{ };     // a minisnap: at most this many degrees of pitch per count; 0 for none
		float         m_turn{ };     // turn: yaw per count; 0 for the player's own
		std::uint32_t m_divider{ };  // fixed: the count divider; 0 = the Settings row's value
		std::string   m_hint;        // shown while armed, e.g. "1 up 1 right"
	};

	struct snap_route_t {
		settings::place_t          m_places;    // the map, and CM, not CM, a colour...
		std::string                m_category;  // a srconfigs category the route needs ("solocoop"); empty for any
		bool                       m_not_category{ };
		std::string                m_choice;            // the srconfigs svar a player picks the route with ("viewsnap_crazy_box"); empty for none
		std::string                m_variant;           // the choice's value for this route ("easy")
		std::string                m_name;              // "Crazy Box"
		std::string                m_intro;             // shown at the load before the first step, e.g. "do start, viewsnap_next"
		bool                       m_auto_arm{ true };  // srconfigs arms the first step at a CM load; false where it shows m_intro instead
		std::vector< snap_step_t > m_steps;
		bool                       m_builtin{ };  // from srconfigs; the player's copies are editable
	};

	// whether a route is for where the player is: its place holds there
	// (row_places.h) and, when it names a category, the player's srconfigs
	// category (sp_cm, fullgame, solocoop...) is or isn't that one. the
	// choice is the caller's.
	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept;

	// the most routes a player keeps, and steps in one.
	inline constexpr std::size_t max_player_routes{ 64 };
	inline constexpr std::size_t max_steps{ 16 };

	// the player's routes as the config keeps them: a JSON array, numbers
	// with 9 significant digits so a float comes back exactly. parse skips
	// what it can't read and keeps at most the maxima above; m_builtin is
	// false for each.
	std::string                 routes_text( const std::vector< snap_route_t >& routes );
	std::vector< snap_route_t > parse_routes( const char* text );

	// a route's name in the picks a map keeps (picks_setting): "yours:" and
	// its name for the player's, "srconfigs:" and its choice and variant
	// ("viewsnap_crazy_box=easy"), or its name, for srconfigs'.
	std::string pick_key( const snap_route_t& route );
	// the picks as the config keeps them: one "map key" a line. parse
	// returns the key for a map; empty for none.
	std::string picks_set( const std::string& text, const std::string& map, const std::string& key );
	std::string picks_get( const std::string& text, const std::string& map );

	// Record snap from this view: the step from the first view to the
	// second, pitch held to the clamp and yaw wrapped, a full snap, its hint
	// the movement it takes.
	snap_step_t recorded_step( float from_pitch, float from_yaw, float to_pitch, float to_yaw ) noexcept;

	// the mouse movement a step takes, as srconfigs' hints say it: "1 up 1
	// left", "3 down 2 right", "1 right"; "Move the mouse" for a turn or set
	// sensitivity step, whose way the route's hint says.
	std::string direction_hint( const snap_step_t& step );

	// every kind as the route editor names it, in the enum's order, and
	// whether the player picks it for a snap (the editor's kind choice
	// lists those). turn and set sensitivity steps come from srconfigs with
	// values of their own, so they are shown, never picked. A new kind
	// gets its row here.
	struct kind_info_t {
		snap_kind_t m_kind;
		const char* m_label;
		bool        m_pickable;
	};
	inline constexpr kind_info_t kind_infos[]{
	    { snap_kind_t::full, "Full", true },
	    { snap_kind_t::pitch_only, "Pitch only", true },
	    { snap_kind_t::yaw_only, "Yaw only", true },
	    { snap_kind_t::turn, "Turn", false },
	    { snap_kind_t::fixed, "Set sensitivity", false },
	};

	// a kind's label: "Full", "Pitch only"...
	const char* kind_label( snap_kind_t kind ) noexcept;
	// whether the player may pick it for a snap (kind_infos).
	bool kind_pickable( snap_kind_t kind ) noexcept;
}
