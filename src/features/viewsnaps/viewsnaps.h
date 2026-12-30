#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature.h"
#include "routes.h"
#include "snap_math.h"
#include "settings/held_values.h"
#include "settings/row_places.h"
#include "settings/session_rows.h"
#include "viewsnap_logic.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// viewsnaps: per map, a route of steps that each turn a mouse count or a few into an exact view change. arming a step
// sets the player's sensitivity, m_yaw and count divider for it, and Reset mouse puts their own back. the client never
// moves the view and doesn't notice a snap landing. nothing runs per frame but the few seconds of show_unarmed's card.
namespace p2sr::viewsnaps {
	inline constexpr const char* divider_setting{ "viewsnap_divider" };
	inline constexpr const char* auto_divider_setting{ "viewsnap_auto_divider" };
	inline constexpr const char* hint_setting{ "viewsnap_hint" };

	// a challenge mode load arms the route's first snap, once Arm next snap has a key (on by default).
	inline constexpr const char* auto_arm_setting{ "viewsnap_auto_arm" };

	// where srconfigs' route choices were kept before the picks. They are never listed; install moves a
	// value there into the picks once.
	inline constexpr const char* retired_choice_settings[]{ "viewsnap_crazy_box", "viewsnap_secret_panel" };

	// each map with more than one route has a choice row, "viewsnap_route_<map>", in Settings and, for
	// the map loaded, Session settings. It reads and writes picks_setting; a choice's id is its route's
	// pick key after the ':' (route_choice_id).
	inline constexpr const char* route_row_prefix{ settings::route_rows_name };

	// kept, never listed (a '.' in the name). where the player's routes were before their files (routes_text):
	// a value there moves into the files and the setting empties.
	inline constexpr const char* routes_setting{ "viewsnaps.routes" };

	// the route picked for each map (picks_text), through the map's route row.
	inline constexpr const char* picks_setting{ "viewsnaps.picks" };

	// what the Viewsnaps page and the route editor ask before the player's file for a map goes: with community routes to
	// go back to, and without.
	inline constexpr const char* revert_question{ "Go back to the community routes? Yours are deleted." };
	inline constexpr const char* delete_question{ "Delete your routes? This map has no community routes." };

	inline constexpr std::uint32_t default_divider{ 500 };

	// p2sr_snap divide's most reads (pairs of raw counts) in one command.
	inline constexpr std::size_t most_divide_reads{ 16 };

	// the feature's settings, in the Viewsnaps section, as install adds
	// them (ui_sandbox shows the same).
	inline constexpr const char* section{ "Viewsnaps" };
	inline constexpr std::size_t row_count{ 6 };
	const setting_info_t*        rows( ) noexcept;

	// what the HUD hint shows, a card of rows: the title, then one row per
	// instruction, each empty for none. m_shown false holds it hidden.
	struct hint_view_t {
		bool m_shown{ };

		// the armed snap's kind ("Snap", "Mini-snap"), "Armed", the route's name before its first snap, or that a load
		// armed none.
		std::string m_title;

		// the armed snap, from 1, of m_steps; 0 for none.
		std::size_t m_step{ };
		std::size_t m_steps{ };

		// the first row's label: "Move", "Setup" (the route's intro) or "Reset".
		std::string m_label;

		// what to do: which way ("1 up 1 right") or the route's own hint ("1 down, then Arm next snap").
		std::string m_move;
		std::string m_aim;   // a mini-snap's rough turn, aimed by eye (mini_aim)
		std::string m_lock;  // the axis held still: "Pitch locked" (lock_hint)
		std::string m_note;  // one short warning: mouse smoothing, zoom, or why none is armed
	};

	struct sources_t {
		Events* m_events{ };
		Config* m_config{ };
		void*   m_context{ };

		// the shipped base set (<core folder>/viewsnaps/base) and the
		// player's own files (<user data>/viewsnaps/user), as routes.h reads
		// them; null or missing: none. both names outlive the viewsnaps.
		const char* m_base_folder{ };
		const char* m_user_folder{ };

		bool ( *m_run )( void* context, const char* command ){ };
		bool ( *m_cvar )( void* context, const char* name, float& value ){ };

		// keeps the player's own mouse values while a snap is armed; Reset mouse puts them back.
		settings::HeldValues* m_held{ };
		void ( *m_toast )( void* context, const char* text, bool warning ){ };

		// where the player is: the place and srconfigs' category for it. challenge_mode: an attempt is played there, not
		// a demo of one.
		void ( *m_where )( void* context, settings::here_t& here, bool& challenge_mode, std::string& category ){ };

		// Run mode is on: the recorder shows the angles as the HUD's readouts do there. null: it isn't.
		bool ( *m_run_mode )( void* context ){ };

		// the player holds zoom (+zoom).
		bool ( *m_zoomed )( void* context ){ };

		// the raw mouse read's count divider on each axis, the carry
		// dropped. null: no divider here.
		void ( *m_set_divider )( void* context, std::uint32_t x, std::uint32_t y ){ };

		// reads of raw counts (x and y each) through one copy of the live
		// divider, carry and all, in order: the game counts it would hand out
		// at each. null: none (p2sr_snap divide).
		bool ( *m_divide )( void* context, const std::int32_t* raw, std::size_t reads, std::int32_t* game ){ };

		// the hint changed; may be null.
		void ( *m_hint )( void* context, const hint_view_t& view ){ };

		// whether Arm next snap has a key (arm_key_set), asked at a load and by Try snap. null: it has one.
		bool ( *m_arm_key_set )( void* context ){ };

		// the player's view, pitch and yaw in degrees: false at the menu.
		// null: Record snap from this view can't record.
		bool ( *m_view )( void* context, float& pitch, float& yaw ){ };
	};

	class Viewsnaps : public Feature< Viewsnaps > {
	public:
		Viewsnaps( );
		~Viewsnaps( ) override;

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		// reads the routes, adds the rows and listens to loads and the
		// rows. false when a setting or listener couldn't be added.
		bool install( const sources_t& sources );

		// off puts the player's values back.
		void set_enabled( bool enabled ) override;

		void report( Report& report ) const override;

		// the binds: next, prev, reset or record. false for an unknown action.
		bool action( const char* name );

		// p2sr_snap, for the game test: status, arm <step>, or divide <raw x> <raw y> [...], which
		// says what the live divider makes of these raw reads and where the armed step's view ends up.
		void command( int count, const char* const* arguments, print_fn_t print, void* context );

		// every map's routes in use: the player's set for a map that has
		// one, else the base set's.
		const std::vector< snap_route_t >& routes( ) const noexcept {
			return m_routes;
		}

		// one map's, in its file's order.
		std::vector< snap_route_t > set_of( const std::string& map ) const;

		// the base set's files, also those that the player's replace.
		const std::vector< route_file_t >& base_files( ) const noexcept {
			return m_base;
		}

		// the route that arms where the player is; null for none.
		const snap_route_t* route( ) const noexcept {
			return m_route;
		}

		// where the player is, the map by the name its routes go by (route_map), and srconfigs' category there when asked.
		settings::here_t here( std::string* category = nullptr ) const;

		// that map's name, as it was when the route was last looked for.
		const std::string& map( ) const noexcept {
			return m_map;
		}

		// a route holds where the player is (its choice aside).
		bool holds_here( const snap_route_t& route ) const;

		// the route the map loaded arms, picked in the route editor and
		// kept per map (the player's routes and srconfigs' that hold here).
		// false when it doesn't hold here.
		bool pick( const snap_route_t& route );

		// the Settings page's picks, for any map (not only the one loaded): the
		// route picked there, and the setting that keeps every map's pick.
		bool         pick_map( const std::string& map, const snap_route_t& route );
		setting_id_t picks_id( ) const noexcept {
			return m_picks_setting;
		}

		// the route that the pick of the map loaded stands for; null without a pick, or when no route answers to it.
		const snap_route_t* picked_route( ) const;

		// a pick that no route of the map loaded answers to goes. it is kept while the routes are reset or replaced, so
		// that the choice comes back with its route: call this once that route is deleted, or before another gets its name.
		void drop_lost_pick( );

		// Try snap: arms a step of a route that holds here at once (the
		// route is picked for the map too), to test it. false, saying why,
		// when viewsnaps are off, Arm next snap has no key or it couldn't arm.
		bool try_step( const snap_route_t& route, std::size_t step );

		// -- the map loaded now's set, as the route editor edits it --

		// where the map's set is read from, as the trigger editor's set_origin_t.
		enum class set_origin_t : std::uint8_t {
			none,    // no routes for the map: a new set
			base,    // the base set; an edit makes it the player's own
			user,    // the player's own file
			unread,  // the base set, as the player's own file can't be read: no edit is kept
		};

		set_origin_t origin( ) const;

		// the map has a base set to reset to.
		bool base_available( ) const;

		// the player's own files that couldn't be read: their maps use the base set's routes.
		const std::vector< broken_file_t >& broken_files( ) const noexcept {
			return m_broken;
		}

		// the player's own files, read again: they may have changed them while the client runs.
		void read_again( );

		// the map's routes in the set's order (pointers into routes( ), valid
		// until the next change); empty at the menu.
		std::vector< const snap_route_t* > map_set( ) const;

		// saves the map's whole set as the player's own file (never the base set). false at the menu, or for more routes
		// or steps than there is room for. also false, saying why, when the file isn't as the client read or wrote it
		// last: it is read again first. over_unread: the player said to replace one that can't be read.
		bool save_set( std::vector< snap_route_t > routes, bool over_unread = false );

		// deletes the player's file for the map: the base set is used again (or none, without one). false when there was
		// none or it stayed, which it does too when it isn't as the client read it.
		bool reset_to_base( );
		bool reset_to_base( const std::string& map );  // any map's, for the Settings page

		// Make it yours: the map's community routes in a file of the player's own, to edit. false when there are none,
		// the map has the player's own already, or the file couldn't be written; error says why.
		bool make_yours( const std::string& map, std::string& error );

		// the route Record snap from this view adds to, by its place in
		// map_set( ): the panel's open one while it holds here, else the
		// first of the player's own set that does, else a new one. -1 for none.
		void set_editing( std::int32_t index ) noexcept {
			m_editing = index;
		}

		std::int32_t editing( ) const noexcept {
			return m_editing;
		}

		// Record snap from this view, in Run mode as in Practice (it only reads the view): the first press keeps the
		// view as the snap's start, the second adds the step from it to the view now. false when it refused (the
		// menu), saying why.
		bool record( );
		bool may_record( ) const noexcept {
			return m_installed;
		}

		// a start is kept, waiting for the second press.
		bool recording( ) const noexcept {
			return m_from_on;
		}

		// the kept start as the player reads it, "12.35°, -98.77°": in Run mode with the decimals the speedrun rules
		// allow, else in full. the snap itself always keeps the full angles.
		std::string recorded_from_text( ) const;

		// the step the last Record snap added to the route being edited
		// (editing( )); -1 once any other edit came after it.
		std::int32_t recorded_index( ) const noexcept {
			return m_recorded;
		}

		// called after the player's routes or the recorder changed (the
		// panel shows them again); one listener, null for none.
		void set_changed( void ( *changed )( void* context ), void* context ) noexcept {
			m_changed         = changed;
			m_changed_context = context;
		}

		// a level is on its way, from the disk or from a savestate of its start: a challenge mode one arms its first
		// snap now, so the player's very first counts are divided.
		void level_loads( );

		bool armed( ) const noexcept {
			return m_armed >= 0;
		}

		const hint_view_t& hint( ) const noexcept {
			return m_view;
		}

	private:
		// viewsnaps_sets.cpp: the maps' routes: reading, merging and keeping them, and the one that is picked.
		// viewsnaps_old_files.cpp: what older versions kept of them.
		// viewsnaps_client.cpp: what they ask of the client.

		sources_t client_sources( );

		// install( )'s steps.
		void read_sets( );
		bool add_settings( );
		bool listen( );

		// the game's console, and our own setting writes.
		bool          run( const std::string& command ) const;
		float         cvar( const char* name, float fallback ) const;
		void          toast( const char* text, bool warning ) const;
		void          write_setting( setting_id_t setting, const std::string& text );
		std::uint32_t row_divider( ) const;

		// who armed the snap: the player, or a load by itself, at the map load or only at the level's start.
		enum class armed_by_t : std::uint8_t {
			player,
			map_load,
			level_start,
		};

		// arming: the player's values are saved before the first step and put back by restore. set_mouse sets the mouse
		// for a step, of whichever route.
		bool        arm( std::size_t step, bool quiet );
		bool        set_mouse( const snap_step_t& step );
		void        arm_next( );
		std::string own_text( const char* name, float fallback ) const;
		own_mouse_t own_mouse( ) const;
		void        hold( const char* name, const std::string& text );
		void        restore( );
		void        disarm( );
		bool        arm_key_set( ) const;

		// what the last load did with the route's first snap, for the demos: by the rules, the settings and the route, not
		// by what the hint shows. what the player arms or puts back later doesn't change it.
		enum class load_answer_t : std::uint8_t {
			none,                // no load yet, or viewsnaps were off
			not_challenge_mode,  // where no load may arm
			switched_off,        // Arm when the map loads is
			no_route,            // none here that a load arms
			no_key,              // Arm next snap has none
			failed,              // the mouse couldn't be set
			armed,
		};

		// may a load arm here, and what stands in its way? armed: nothing does.
		load_answer_t judge_load( ) const;

		// loads arm here, as far as the rules and the row go.
		bool load_allowed( ) const noexcept {
			return m_load_answer > load_answer_t::switched_off;
		}

		// arms the first snap for a load that may.
		bool arm_at_load( armed_by_t by );

		// the armed snap is one of the route in use. it isn't when that route is gone: another map or mode, or an edit.
		bool armed_in_route( ) const;

		// the card that says why a load armed nothing: for a while, once per chamber.
		void show_unarmed( const char* map );
		void hide_unarmed( );
		void count_down( const frame_event_t& event );

		// what they are doing now (viewsnaps_client.cpp).
		void report_route( Report& report ) const;
		void report_armed( Report& report ) const;
		void report_hint( Report& report ) const;

		// the hint.
		const char* note( ) const;
		hint_view_t make_hint( ) const;
		void        show( );

		// the sets: the player's for a map that has one, else the base set's.
		void rebuild( );
		void changed_routes( );
		void tell_changed( );

		// a file of the player's, read again: as the client read or wrote it last, or taken in now because it isn't. one
		// that doesn't open or can't be read is unread, but changed when the client had its routes.
		enum class file_state_t : std::uint8_t {
			same,
			changed,
			unread,
		};

		file_state_t read_user_file( const std::string& map, bool waits );
		void         read_user_files( bool waits );
		void         keep_file( route_file_t file );
		const char*  why_kept( const std::string& map, bool over_unread = false );

		// what older versions kept elsewhere.
		void migrate( route_file_t& file );
		void move_config_routes( );
		bool join_set( const std::string& map, std::vector< snap_route_t > routes );
		void migrate_choices( );

		// the route a map arms, and its row in Settings. update_route finds it again and shows it everywhere.
		void        update_route( );
		void        find_route( );
		std::string known_map( const std::string& map ) const;
		std::string pick_of( const std::string& map ) const;
		void        set_pick( const std::string& map, const std::string& key );
		void        update_route_rows( );
		void        update_route_row( const std::string& map );
		void        sync_route_rows( );
		void        pick_from_row( setting_id_t setting );

		// Record snap's two presses. record_target is the route in set the step goes to, a new one added
		// to it when there is none; -1 without room.
		void         keep_start( float pitch, float yaw );
		std::int32_t record_target( std::vector< snap_route_t >& set ) const;

		// p2sr_snap's answers.
		void divide_command( int count, const char* const* arguments, print_fn_t print, void* context ) const;
		void print_status( print_fn_t print, void* context ) const;

		void setting_changed( setting_id_t setting );
		void mode_changed( const mode_changed_event_t& event );
		void map_loaded( const map_loaded_event_t& event );
		void level_started( const level_start_event_t& event );
		void map_restarted( const restart_event_t& event );
		void run_reset( const timer_reset_event_t& event );
		void console_ready( const frame_event_t& event );

		// a map's route row, and each choice's pick key; none while there is nothing to choose, and the row is hidden.
		struct route_row_t {
			setting_id_t               m_setting;
			std::string                m_map;
			std::vector< std::string > m_keys;
		};

		sources_t m_sources{ };

		// where the client's base set and the player's own files are.
		std::string m_base_folder;
		std::string m_user_folder;

		bool m_enabled{ };
		bool m_installed{ };
		bool m_ready{ };     // the first frame came: the console takes commands
		bool m_applying{ };  // our own setting writes, which setting_changed ignores

		// the routes in use, and the files they come from, by map.
		std::vector< snap_route_t >  m_routes;
		std::vector< route_file_t >  m_base;
		std::vector< route_file_t >  m_user;    // the player's own (an empty set too)
		std::vector< broken_file_t > m_broken;  // the player's that can't be read
		std::vector< route_row_t >   m_route_rows;

		// the route that arms, and the map it was looked for on.
		const snap_route_t* m_route{ };
		std::string         m_route_digest;  // short_blake3
		std::string         m_map;

		// the armed step, and what it set.
		std::int32_t    m_armed{ -1 };  // its place in the route; -1 for none
		snap_step_t     m_step{ };
		snap_values_t   m_values{ };
		axis_dividers_t m_dividers{ };
		armed_by_t      m_armed_by{ };
		bool            m_load_armed{ };  // this load armed it, and its level start hasn't come
		load_answer_t   m_load_answer{ };
		hint_view_t     m_view;

		// the card that says why a load armed nothing: the chamber it was shown for, and the seconds it has left.
		std::string m_unarmed_map;
		float       m_unarmed_left{ };

		own_mouse_t m_own;  // the mouse as it was before the snap

		// the route editor's open route, and Record snap.
		std::int32_t m_editing{ -1 };
		std::int32_t m_recorded{ -1 };
		bool         m_from_on{ };
		view_t       m_from{ };
		void ( *m_changed )( void* context ){ };
		void* m_changed_context{ };

		// the settings, in the order of rows( ).
		setting_id_t m_auto_divider{ invalid_setting };
		setting_id_t m_divider{ invalid_setting };
		setting_id_t m_auto_arm{ invalid_setting };
		setting_id_t m_show_hint{ invalid_setting };
		setting_id_t m_routes_setting{ invalid_setting };
		setting_id_t m_picks_setting{ invalid_setting };
	};
}
