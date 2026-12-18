#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "routes.h"
#include "snap_math.h"
#include "snap_progress.h"
#include "settings/row_places.h"
#include "viewsnap_logic.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// viewsnaps (docs/viewsnaps-plan.md, V5): per map, a route of steps that
// each turn one mouse count up and one right into an exact view change.
// Arm next snap saves the player's sensitivity, m_yaw and m_customaccel
// (into the config too, so a crash while armed puts them back at the next
// start), sets them for the step and sets the raw mouse read's count
// divider, so the game sees one count only after the mouse moved that many.
// Previous snap arms the step before, Reset mouse puts everything back. The
// client never moves the view: the player's own mouse does.
// With the Auto count divider row on, the divider is picked per axis for
// each snap instead, so it fires after the same hand movement the player's
// own sensitivity needs to turn that far; aiming between snaps is never
// divided.
// A map's routes are its set, as a trigger set is (triggers.h): the
// player's own file for the map when there is one, else the base file; never
// both. An edit in the route editor panel or Record snap from this view
// writes the whole set as the player's file; resetting to base deletes it. A mini-snap always divides each axis so the hand turns at the
// player's own speed.
// Turning the feature on (or arming) with m_rawinput 0 sets it to 1 and
// says so (the divider acts on the raw read only); mouse filtering and zoom
// are named on the hint, never changed. While a snap is armed, once a frame,
// the hint's bars follow the divider's counts toward the snap; when it lands
// the hint says so and the next snap arms (after the last, the mouse comes
// back). Nothing runs per frame while nothing is armed. A load arms the
// route's first step only with its row on, and in Run mode only in challenge
// mode.
namespace p2sr::viewsnaps {
	inline constexpr const char* on_load_setting{ "viewsnap_on_load" };
	inline constexpr const char* divider_setting{ "viewsnap_divider" };
	inline constexpr const char* auto_divider_setting{ "viewsnap_auto_divider" };
	inline constexpr const char* hint_setting{ "viewsnap_hint" };
	// srconfigs' route choices (SAR's svars, which the SAR import sets):
	// the route a map arms until the player picks one in the route editor.
	inline constexpr const char* crazy_box_setting{ "viewsnap_crazy_box" };
	inline constexpr const char* secret_panel_setting{ "viewsnap_secret_panel" };
	// the binds' rows under the Viewsnaps switch in Session settings (#1309):
	// buttons only, never read; Set key takes the key as Controls does.
	inline constexpr const char* bind_next_setting{ "viewsnap_bind_next" };
	inline constexpr const char* bind_prev_setting{ "viewsnap_bind_prev" };
	inline constexpr const char* bind_reset_setting{ "viewsnap_bind_reset" };
	inline constexpr const char* bind_record_setting{ "viewsnap_bind_record" };
	// kept, never listed (a '.' in the name): the saved values while armed.
	inline constexpr const char* saved_setting{ "viewsnaps.saved" };
	// where the player's routes were kept before their files (routes_text):
	// a value there moves into the files and the setting empties.
	inline constexpr const char* routes_setting{ "viewsnaps.routes" };
	// the route picked for each map in the route editor (picks_text).
	inline constexpr const char* picks_setting{ "viewsnaps.picks" };

	inline constexpr std::uint32_t default_divider{ 500 };

	// the feature's settings, in the Viewsnaps section, as install adds
	// them (ui_sandbox shows the same).
	inline constexpr const char* section{ "Viewsnaps" };
	inline constexpr std::size_t row_count{ 13 };
	const setting_info_t*        rows( ) noexcept;

	// what the HUD hint shows; m_shown false holds it hidden.
	struct hint_view_t {
		bool        m_shown{ };
		std::string m_route;
		std::string m_step;  // "Snap 2 of 3"; empty before the first
		std::string m_hint;
		std::string m_note;    // one short line: mouse smoothing or zoom; empty for none
		std::string m_landed;  // "Snap 1 landed", shown a moment after a snap lands; empty for none
		std::string m_axis_x;  // the bars' labels ("Right", "Up"): empty for an axis the snap doesn't turn
		std::string m_axis_y;
	};

	struct sources_t {
		Events* m_events{ };
		Config* m_config{ };
		void*   m_context{ };
		// the shipped base set (<core folder>/viewsnaps/base) and the
		// player's own files (<user data>/viewsnaps/user), as routes.h reads
		// them; null or missing: none.
		const char* m_base_folder{ };
		const char* m_user_folder{ };

		bool ( *m_run )( void* context, const char* command ){ };
		bool ( *m_cvar )( void* context, const char* name, float& value ){ };
		void ( *m_toast )( void* context, const char* text, bool warning ){ };
		run_mode_t ( *m_mode )( void* context ){ };
		// where the player is: the place and srconfigs' category for it.
		void ( *m_where )( void* context, settings::here_t& here, bool& challenge_mode, std::string& category ){ };
		// the player holds zoom (+zoom).
		bool ( *m_zoomed )( void* context ){ };
		// the raw mouse read's count divider on each axis, the carry
		// dropped. null: no divider here.
		void ( *m_set_divider )( void* context, std::uint32_t x, std::uint32_t y ){ };
		// raw counts through a copy of the live divider, carry and all: the
		// game counts it would hand out. null: none (p2sr_viewsnap divide).
		bool ( *m_divide )( void* context, std::int32_t raw_x, std::int32_t raw_y, std::int32_t& game_x, std::int32_t& game_y ){ };
		// the hint changed; may be null.
		void ( *m_hint )( void* context, const hint_view_t& view ){ };
		// the count divider's counts since the snap was armed; null: no
		// progress bars and no landing.
		bool ( *m_progress )( void* context, divider_state_t& state ){ };
		// the armed snap's progress changed (the hint's bars); may be null.
		void ( *m_meter )( void* context, const snap_meter_t& meter ){ };
		// the player's view, pitch and yaw in degrees: false at the menu.
		// null: Record snap from this view can't record.
		bool ( *m_view )( void* context, float& pitch, float& yaw ){ };
	};

	class Viewsnaps {
	public:
		Viewsnaps( ) = default;
		~Viewsnaps( );
		Viewsnaps( const Viewsnaps& )            = delete;
		Viewsnaps& operator=( const Viewsnaps& ) = delete;

		// reads the routes, adds the rows and listens to loads and the
		// rows; the values saved before a crash come back at the first
		// frame. false when a setting or listener couldn't be added.
		bool install( const sources_t& sources );
		void remove( );

		// the row is active. off puts the player's values back.
		void set_enabled( bool enabled );

		// the binds: next, prev, reset or record. false for an unknown action.
		bool action( const char* name );

		// p2sr_viewsnap: status, arm <step>, divide <raw x> <raw y> (the
		// live divider's answer to raw counts, and the view after them from
		// the armed step's start). for the game test.
		void command( int count, const char* const* arguments, print_fn_t print, void* context );

		// puts every value back before the game closes.
		void shutdown( );

		std::size_t route_count( ) const noexcept {
			return m_routes.size( );
		}

		// every map's routes in use: the player's set for a map that has
		// one, else the base set's.
		const std::vector< snap_route_t >& routes( ) const noexcept {
			return m_routes;
		}
		// the route that arms where the player is; null for none.
		const snap_route_t* route( ) const noexcept {
			return m_route;
		}
		// where the player is, and srconfigs' category there when asked.
		settings::here_t here( std::string* category = nullptr ) const;
		// a route holds where the player is (its choice aside).
		bool holds_here( const snap_route_t& route ) const;

		// the route the map loaded arms, picked in the route editor and
		// kept per map (the player's routes and srconfigs' that hold here).
		// false when it doesn't hold here.
		bool pick( const snap_route_t& route );

		// Try snap: arms a step of a route that holds here at once (the
		// route is picked for the map too), to test it. false, saying why,
		// when viewsnaps are off or it couldn't arm.
		bool try_step( const snap_route_t& route, std::size_t step );

		// ---- the map loaded now's set, as the route editor edits it ----

		// where the map's set is read from, as the trigger editor's set_origin_t.
		enum class set_origin_t : std::uint8_t {
			none,  // no routes for the map: a new set
			base,  // the base set; an edit makes it the player's own
			user,  // the player's own file
		};
		set_origin_t origin( ) const;
		// the map has a base set to reset to.
		bool has_base( ) const;
		// the map's routes in the set's order (pointers into routes( ), valid
		// until the next change); empty at the menu.
		std::vector< const snap_route_t* > map_set( ) const;
		// the map's whole set replaced and saved as the player's own file
		// (the base set is never written): false at the menu, for a route
		// with no name or past max_steps, or past max_player_routes routes.
		// each route's first map becomes the map's.
		bool save_set( std::vector< snap_route_t > routes );
		// deletes the player's file for the map: the base set is used again
		// (or none, without one). false when there was none or it stayed.
		bool reset_to_base( );

		// the route Record snap from this view adds to, by its place in
		// map_set( ): the panel's open one while it holds here, else the
		// first of the player's own set that does, else a new one. -1 for none.
		void set_editing( std::int32_t index ) noexcept {
			m_editing = index;
		}
		std::int32_t editing( ) const noexcept {
			return m_editing;
		}

		// Record snap from this view, in Run mode as in Practice (it only
		// reads the view): the first press keeps the view as the snap's
		// start, the second adds the step from it to the view now. false
		// when it refused (the menu), saying why.
		bool record( );
		bool may_record( ) const noexcept {
			return m_installed;
		}
		// a start is kept, waiting for the second press.
		bool recording( ) const noexcept {
			return m_from_on;
		}
		const view_t& recorded_from( ) const noexcept {
			return m_from;
		}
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
		bool armed( ) const noexcept {
			return m_armed >= 0;
		}
		const hint_view_t& hint( ) const noexcept {
			return m_view;
		}

	private:
		setting_id_t                find_or_add( const setting_info_t& info );
		bool                        run( const std::string& command ) const;
		float                       cvar( const char* name, float fallback ) const;
		void                        toast( const char* text, bool warning ) const;
		void                        find_route( );
		bool                        arm( std::size_t step, bool quiet );
		void                        restore( );
		std::uint32_t               row_divider( ) const;
		void                        show( );
		const char*                 picked( const std::string& choice ) const;
		void                        changed_routes( );
		void                        rebuild( );
		bool                        user_map( const std::string& map ) const;
		std::vector< snap_route_t > set_of( const std::string& map ) const;
		std::string                 pick_of( const std::string& map ) const;
		void                        move_config_routes( );
		void                        migrate( std::vector< route_file_t >& files );
		void                        raw_input_on( );
		const char*                 note( ) const;
		void                        tick( bool on );
		void                        landed( );

		static void on_frame( void* context, const frame_event_t& event );

		static void on_setting( void* context, setting_id_t setting );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_first_frame( void* context, const frame_event_t& event );

		sources_t                   m_sources{ };
		std::vector< snap_route_t > m_routes;  // in use: m_user, then m_base's for the maps without a set of the player's
		const snap_route_t*         m_route{ };
		std::int32_t                m_armed{ -1 };  // the step armed; -1 for none
		snap_step_t                 m_step{ };      // the armed step, and the values it set
		snap_values_t               m_values{ };
		axis_dividers_t             m_dividers{ };  // the divider the armed step set
		float                       m_pitch_turn{ default_turn };
		bool                        m_enabled{ };
		bool                        m_installed{ };
		bool                        m_ready{ };  // the first frame came: the console takes commands
		bool                        m_saved_on{ };
		bool                        m_ticking{ };      // the frame listener is on: armed, or the landing still shows
		snap_meter_t                m_meter{ };        // the bars as the hint shows them
		std::string                 m_landed;          // "Snap 1 landed" while it shows
		float                       m_landed_left{ };  // seconds it still shows
		std::int32_t                m_advance{ -1 };   // frames until the landed snap's next one arms; -1 for none
		saved_mouse_t               m_saved{ };
		bool                        m_applying{ };  // our own setting writes, which the listener ignores
		hint_view_t                 m_view;
		std::vector< snap_route_t > m_base;       // the base set, every map
		std::vector< snap_route_t > m_user;       // the player's sets, every map
		std::vector< std::string >  m_user_maps;  // the maps with a file of the player's (an empty set too)
		std::int32_t                m_editing{ -1 };
		std::int32_t                m_recorded{ -1 };
		bool                        m_from_on{ };
		view_t                      m_from{ };
		void ( *m_changed )( void* context ){ };
		void*        m_changed_context{ };
		setting_id_t m_on_load{ invalid_setting };
		setting_id_t m_divider{ invalid_setting };
		setting_id_t m_auto_divider{ invalid_setting };
		setting_id_t m_show_hint{ invalid_setting };
		setting_id_t m_crazy_box{ invalid_setting };
		setting_id_t m_secret_panel{ invalid_setting };
		setting_id_t m_saved_setting{ invalid_setting };
		setting_id_t m_routes_setting{ invalid_setting };
		setting_id_t m_picks_setting{ invalid_setting };
	};
}
