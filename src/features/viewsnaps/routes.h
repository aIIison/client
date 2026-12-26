#pragma once

#include "files.h"
#include "settings/row_places.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// viewsnap routes (docs/viewsnaps-plan.md): per map, the steps a runner arms one after another. A
// step says where the view starts and where its counts take it; snap_math.h turns it into settings.
// Routes live in one <map>.viewsnaps.json per map, the shipped base set's and the player's own.
namespace p2sr::viewsnaps {
	inline constexpr const char* degree{ "\xC2\xB0" };

	// what a step does. A snap and a mini-snap go from a view to a view and
	// take an axis lock; turn and set sensitivity steps come from srconfigs
	// with values of their own.
	enum class snap_kind_t : std::uint8_t {
		snap,   // from (pitch, yaw) to (pitch, yaw) in one count each way: srconfigs' viewsnap
		turn,   // m_turn degrees of yaw per count, pitch held: sens_horiz_only(_snap)
		fixed,  // sensitivity m_to_pitch, m_yaw m_to_yaw as given: srconfigs' set_sens

		// from and to in many small counts, the hand at the player's own speed so they keep moving:
		// srconfigs' minisnap. m_turn is the most degrees of pitch a count turns.
		mini,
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
		// a view the player can reach the same way every time, like the pitch clamp.
		float m_from_pitch{ };
		float m_from_yaw{ };

		// the view it lands on; for a fixed step the sensitivity and m_yaw.
		float m_to_pitch{ };
		float m_to_yaw{ };

		snap_kind_t m_kind{ snap_kind_t::snap };
		axis_lock_t m_lock{ axis_lock_t::both };  // snap and mini only

		// turn: yaw per count, 0 for the player's own. mini: srconfigs' size, 0 for 2.
		float       m_turn{ };
		std::string m_hint;  // shown while armed, e.g. "1 up 1 right"
	};

	struct snap_route_t {
		std::string m_name;  // "Crazy Box"

		// where it is for: the map, and CM, not CM, a colour... m_category is a srconfigs category it
		// needs ("solocoop"), or with m_not_category must not be; empty for any.
		settings::place_t m_places;
		std::string       m_category;
		bool              m_not_category{ };

		// the srconfigs svar that picked the route ("viewsnap_crazy_box") and its value for this one
		// ("easy"), in its pick key; empty for none.
		std::string m_choice;
		std::string m_variant;

		// shown at the load before the first step, e.g. "do start, viewsnap_next". srconfigs doesn't
		// arm the first step at a CM load where it shows one.
		std::string m_intro;
		bool        m_auto_arm{ true };

		std::vector< snap_step_t > m_steps;
		bool                       m_builtin{ };  // from the base set, not the player's own file
	};

	// whether a route is for where the player is: its place holds there (row_places.h), and so does its
	// category for the player's srconfigs category. Which choice is picked is the caller's.
	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept;

	// the most routes a player keeps, and steps in one.
	inline constexpr std::size_t max_player_routes{ 64 };
	inline constexpr std::size_t max_steps{ 16 };

	// routes as a JSON array, one a line, as the config kept the player's before their files. parse_routes
	// skips what it can't read and keeps at most the maxima above.
	std::string                 routes_text( const std::vector< snap_route_t >& routes );
	std::vector< snap_route_t > parse_routes( const char* text );

	// a route's name in the picks a map keeps (picks_setting): "srconfigs:viewsnap_crazy_box=easy" for a
	// route with a choice, else "yours:" (the player's file) or "srconfigs:" and its name. pick_matches
	// ignores the prefix, so a pick holds when the player's own set takes over the base set's route.
	std::string pick_key( const snap_route_t& route );
	bool        pick_matches( const snap_route_t& route, const std::string& key );

	// what follows a pick key's prefix: the id of its route's choice in the
	// map's route row ("viewsnap_crazy_box=hard"), which the SAR import
	// sets from srconfigs' svar and value.
	std::string route_choice_id( const std::string& key );

	// a route's own name where it is listed under its map: its variant ("Pancake"; a short one in
	// capitals, "CM"), else its name, else "Route".
	std::string route_label( const snap_route_t& route );

	// a new route's name: "My route", or the first of "My route 2", "My route 3" and so on that no route of the set has.
	std::string free_route_name( const std::vector< snap_route_t >& set );

	// whether the route at index can't get this name: another one of the set that may hold in the same place goes by it,
	// and of two with one pick key only the first ever arms. a route with a choice is picked by that, not by its name.
	bool route_name_taken( const std::vector< snap_route_t >& set, std::size_t index, const std::string& name );

	// -- where routes live: as the trigger sets (triggers.h) --

	// the format version this build reads and writes. 2: a player's file replaces the base file as a
	// whole (version 1 sat beside it). 3: a step has a kind and a "lock"; version 2's pitch_only and
	// yaw_only kinds read as a locked snap. An older player file is written again once.
	inline constexpr int         file_version{ 3 };
	inline constexpr const char* route_extension{ ".viewsnaps.json" };

	// a <map>.viewsnaps.json file: { "version", "credit" (the base set's
	// source; empty for the player's), "routes" }. false for bad JSON or a
	// newer version.
	std::string route_file_text( const std::vector< snap_route_t >& routes, const std::string& credit );
	bool        parse_route_file( const std::string& text, std::vector< snap_route_t >& routes );

	// the name a map's routes and their file go by: the game's, or for a workshop map ("workshop/<number>/<file>") the
	// file's alone, since a new version of the map gets another number. one with the file name of a map of the game's
	// gets "workshop_" before it, so that it doesn't have that chamber's routes.
	std::string route_map( const std::string& map );

	// one <map>.viewsnaps.json as read: its map (the file name), version and routes.
	struct route_file_t {
		std::string                 m_map;
		std::int64_t                m_version{ };
		std::vector< snap_route_t > m_routes;
		bool                        m_whole{ true };  // no route or snap in it had to be left out
		std::string                 m_text{ };        // what is on the disk, as last read or written; empty for nothing
	};

	// one that can't be read, and why.
	struct broken_file_t {
		std::string m_map;
		std::string m_reason;  // "made by a newer client (version 4)"
	};

	// a map's file in a list of either, whatever the case of its name; null for none.
	template < typename files_t >
	auto find_file( files_t& files, const std::string& map ) noexcept {
		const auto found = std::find_if( files.begin( ), files.end( ), [ & ]( const auto& file ) {
			return equal_without_case( file.m_map, map.c_str( ) );
		} );

		return found == files.end( ) ? nullptr : &*found;
	}

	// as the player reads it: "sp_a3_crazy_box.viewsnaps.json can't be read, so it isn't used: " and the reason.
	std::string broken_text( const broken_file_t& file );

	// the maps with a *.viewsnaps.json in folder, sorted; none for a missing folder.
	std::vector< std::string > route_maps( const std::string& folder );

	// a map's file (file.m_map) in folder. error says why one that is there can't be used: another program holds it
	// (locked), a typo, a newer version. waits tries a held one again for a moment.
	own_file_t read_route_file( const std::string& folder, route_file_t& file, std::string& error, bool waits );

	// every file in folder that can be read, m_builtin set as given.
	std::vector< route_file_t > read_route_files( const std::string& folder, bool builtin );

	// the map a route's file is named after: its first map. set_file_map makes map the first, or the only one of a route
	// that didn't name it.
	const std::string& file_map( const snap_route_t& route ) noexcept;
	void               set_file_map( snap_route_t& route, const std::string& map );

	// a map's own file in folder, over any that is there: no routes are a set too, which still replaces the base one.
	// false when it couldn't be written. remove_route_file deletes it (true when gone).
	bool write_route_file( const std::string& folder, route_file_t& file );
	bool remove_route_file( const std::string& folder, const std::string& map );

	// routes into folder (made when missing): a file for each map, with credit, and the files of maps
	// with none left removed. false when a file couldn't be written or removed.
	bool write_route_folder( const std::string& folder, const std::vector< snap_route_t >& routes,
	                         const std::string& credit = { } );

	// Record snap from this view: the snap from the first view to the second, its hint the movement it
	// takes.
	snap_step_t recorded_step( float from_pitch, float from_yaw, float to_pitch, float to_yaw ) noexcept;

	// the mouse movement a step takes, as srconfigs' hints say it ("1 up 1 left"); a mini-snap's
	// mini_hint; "Move the mouse" for a turn or set sensitivity step, whose way the route's hint says.
	std::string direction_hint( const snap_step_t& step );

	// the axis a step holds still while armed, for its hint: "Pitch locked"
	// (a yaw-only lock, or a turn step), "Yaw locked"; empty for none.
	const char* lock_hint( const snap_step_t& step ) noexcept;

	// a mini-snap's hint, its turn in whole degrees: "Mini-snap, about 20 deg up 95 deg right, keep
	// moving" with middle dots and degree signs. mini_aim is the part after "Mini-snap", for the HUD
	// hint's Aim row.
	std::string mini_hint( const snap_step_t& step );
	std::string mini_aim( const snap_step_t& step );

	// every kind as the route editor names it, in the enum's order, and whether its kind choice lists it.
	// turn and set sensitivity steps come from srconfigs with values of their own: shown, never picked.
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
