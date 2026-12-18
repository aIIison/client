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
// that do it. Routes live as the trigger sets do: one <map>.viewsnaps.json
// per map, the shipped base set (converted once from srconfigs,
// tools/viewsnaps_import) and the player's own files, which are also what a
// player shares. Plain data, portable; never per frame.
namespace p2sr::viewsnaps {
	// what a step does. A snap and a mini-snap go from a view to a view and
	// take an axis lock; turn and set sensitivity steps come from srconfigs
	// with values of their own.
	enum class snap_kind_t : std::uint8_t {
		snap,   // from (pitch, yaw) to (pitch, yaw) in one count each way: srconfigs' viewsnap
		turn,   // m_turn degrees of yaw per count, pitch held: sens_horiz_only(_snap)
		fixed,  // sensitivity m_to_pitch, m_yaw m_to_yaw as given: srconfigs' set_sens
		mini,   // from and to in many small counts (srconfigs' minisnap: m_turn degrees
		        // of pitch a count at most, 2 for 0, yaw counts in proportion), the
		        // hand at the player's own speed, so they keep moving
	};

	// which axes a snap or mini-snap turns while armed: a locked axis doesn't
	// turn at all, as srconfigs' sens_horiz_only (pitch held) and
	// sens_vert_only (m_yaw 0) do, and its from and to are left out.
	enum class axis_lock_t : std::uint8_t {
		both,
		yaw_only,    // pitch locked
		pitch_only,  // yaw locked
	};

	struct snap_step_t {
		float       m_from_pitch{ };
		float       m_from_yaw{ };
		float       m_to_pitch{ };  // fixed: the sensitivity
		float       m_to_yaw{ };    // fixed: m_yaw
		snap_kind_t m_kind{ snap_kind_t::snap };
		axis_lock_t m_lock{ axis_lock_t::both };  // snap and mini only
		float       m_turn{ };                    // turn: yaw per count, 0 for the player's own; mini: srconfigs' size, 0 for 2
		std::string m_hint;                       // shown while armed, e.g. "1 up 1 right"
	};

	struct snap_route_t {
		settings::place_t          m_places;    // the map, and CM, not CM, a colour...
		std::string                m_category;  // a srconfigs category the route needs ("solocoop"); empty for any
		bool                       m_not_category{ };
		std::string                m_choice;            // the srconfigs svar that picked the route ("viewsnap_crazy_box"), in its pick key; empty for none
		std::string                m_variant;           // the svar's value for this route ("easy")
		std::string                m_name;              // "Crazy Box"
		std::string                m_intro;             // shown at the load before the first step, e.g. "do start, viewsnap_next"
		bool                       m_auto_arm{ true };  // srconfigs arms the first step at a CM load; false where it shows m_intro instead
		std::vector< snap_step_t > m_steps;
		bool                       m_builtin{ };  // from the base set, not the player's own file
	};

	// whether a route is for where the player is: its place holds there
	// (row_places.h) and, when it names a category, the player's srconfigs
	// category (sp_cm, fullgame, solocoop...) is or isn't that one. the
	// choice is the caller's.
	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept;

	// the most routes a player keeps, and steps in one.
	inline constexpr std::size_t max_player_routes{ 64 };
	inline constexpr std::size_t max_steps{ 16 };

	// routes as a JSON array, numbers with 9 significant digits so a float
	// comes back exactly, one route per line. parse skips what it can't read
	// and keeps at most the maxima above; m_builtin is false for each. The
	// config kept the player's routes this way before their files (read now
	// only to move them there).
	std::string                 routes_text( const std::vector< snap_route_t >& routes );
	std::vector< snap_route_t > parse_routes( const char* text );

	// a route's name in the picks a map keeps (picks_setting): "srconfigs:"
	// and its choice and variant ("viewsnap_crazy_box=easy") for a route
	// with a choice, else "yours:" (the player's file) or "srconfigs:" (the
	// base set's) and its name. pick_matches compares what follows the
	// prefix, so a pick holds when the player's own set takes over the
	// base set's route it was made from.
	std::string pick_key( const snap_route_t& route );
	bool        pick_matches( const snap_route_t& route, const std::string& key );
	// what follows a pick key's prefix: the id of its route's choice in the
	// map's route row ("viewsnap_crazy_box=hard"), which the SAR import
	// sets from srconfigs' svar and value.
	std::string route_choice_id( const std::string& key );
	// the picks as the config keeps them: one "map key" a line. parse
	// returns the key for a map; empty for none.
	std::string picks_set( const std::string& text, const std::string& map, const std::string& key );
	std::string picks_get( const std::string& text, const std::string& map );
	// the key in use for a map with these routes (its file's): the map's
	// pick while a route answers to it, else the first route's, which is
	// the route that arms there without a pick (the base sets put the one
	// for anywhere first). Empty for no routes. Every route whose key
	// matches it is in use, each in its own place (a colour, CM).
	std::string used_pick( const std::vector< snap_route_t >& routes, const std::string& pick );
	// a route's own name where it is listed under its map: its variant
	// ("Pancake"; a short one like "cm" in capitals, "CM") when it has one,
	// else its name; "Route" for neither. The base sets name a route
	// without a variant after its map, so a list beside the map's name
	// leaves those out (viewsnaps_page.h).
	std::string route_label( const snap_route_t& route );

	// ---- where routes live: as the trigger sets (triggers.h) ----------------

	// the format version this build reads and writes. 2: a player's file
	// replaces the base file for its map as a whole (version 1 files sat
	// beside the base routes, which Viewsnaps folds in once). 3: a step's
	// kind is snap, turn, fixed or mini with a "lock" (both, yaw, pitch);
	// version 2's pitch_only and yaw_only kinds read as a locked snap, and a
	// step's own "divider" is left out (snaps use the Settings rows').
	// Viewsnaps writes an older player file again once.
	inline constexpr int         file_version{ 3 };
	inline constexpr const char* route_extension{ ".viewsnaps.json" };

	// a <map>.viewsnaps.json file: { "version", "credit" (the base set's
	// source; empty for the player's), "routes" }. false for bad JSON or a
	// newer version.
	std::string route_file_text( const std::vector< snap_route_t >& routes, const std::string& credit );
	bool        parse_route_file( const std::string& text, std::vector< snap_route_t >& routes );

	// one <map>.viewsnaps.json as read: its map (the file name), version and routes.
	struct route_file_t {
		std::string                 m_map;
		std::int64_t                m_version{ };
		std::vector< snap_route_t > m_routes;
	};

	// every *.viewsnaps.json in folder, by file name, m_builtin set as given.
	// a missing folder or an unreadable file gives nothing for it.
	std::vector< route_file_t > read_route_files( const std::string& folder, bool builtin );
	std::vector< snap_route_t > read_route_folder( const std::string& folder, bool builtin );

	// the map a route's file is named after: its first map.
	const std::string& file_map( const snap_route_t& route ) noexcept;
	// a map's own file in folder, with routes (none is a set too: the
	// player's empty set still replaces the base one); false when it
	// couldn't be written. remove_route_file deletes it (true when gone).
	bool write_route_file( const std::string& folder, const std::string& map, const std::vector< snap_route_t >& routes );
	bool remove_route_file( const std::string& folder, const std::string& map );

	// routes into folder (created when missing): one file per route's first
	// map, each with credit, and the files of maps with none left removed.
	// false when a file couldn't be written or removed. The player's routes
	// on each edit, and tools/viewsnaps_import's base set.
	bool write_route_folder( const std::string& folder, const std::vector< snap_route_t >& routes, const std::string& credit = { } );

	// Record snap from this view: the step from the first view to the
	// second, pitch held to the clamp and yaw wrapped, a snap, its hint the
	// movement it takes.
	snap_step_t recorded_step( float from_pitch, float from_yaw, float to_pitch, float to_yaw ) noexcept;

	// the mouse movement a step takes, as srconfigs' hints say it: "1 up 1
	// left", "3 down 2 right", "1 right"; "Move the mouse" for a turn or set
	// sensitivity step, whose way the route's hint says; a mini-snap's
	// mini_hint.
	std::string direction_hint( const snap_step_t& step );

	// the axis a step holds still while armed, for its hint: "Pitch locked"
	// (a yaw-only lock, or a turn step), "Yaw locked"; empty for none.
	const char* lock_hint( const snap_step_t& step ) noexcept;

	// a mini-snap's hint, its turn rounded to whole degrees: "Mini-snap,
	// about 20 deg up 95 deg right, keep moving" with middle dots and degree
	// signs. The hand turns at the player's own speed and the view lands on
	// the target exactly. mini_aim is the part after "Mini-snap", for the
	// HUD hint's Aim row under the kind.
	std::string mini_hint( const snap_step_t& step );
	std::string mini_aim( const snap_step_t& step );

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
	    { snap_kind_t::snap, "Snap", true },
	    { snap_kind_t::turn, "Turn", false },
	    { snap_kind_t::fixed, "Set sensitivity", false },
	    { snap_kind_t::mini, "Mini-snap", true },
	};

	// every lock as the route editor's lock choice names it, in the enum's order.
	struct lock_info_t {
		axis_lock_t m_lock;
		const char* m_label;
	};
	inline constexpr lock_info_t lock_infos[]{
	    { axis_lock_t::both, "Both axes" },
	    { axis_lock_t::yaw_only, "Yaw only" },
	    { axis_lock_t::pitch_only, "Pitch only" },
	};

	// a kind's label: "Snap", "Mini-snap"...
	const char* kind_label( snap_kind_t kind ) noexcept;
	// whether the player may pick it for a snap (kind_infos).
	bool kind_pickable( snap_kind_t kind ) noexcept;
	// whether a kind takes an axis lock: snap and mini.
	constexpr bool kind_locks( snap_kind_t kind ) noexcept {
		return kind == snap_kind_t::snap || kind == snap_kind_t::mini;
	}
}
