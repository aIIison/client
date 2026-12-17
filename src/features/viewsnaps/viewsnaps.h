#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "routes.h"
#include "snap_math.h"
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
// The Auto count divider row keeps a standing divider instead, with the
// player's sensitivity multiplied by it so a physical count turns the view
// as far as before on average; it applies when the row is turned on or the
// sensitivity changes on the Controls page, never at a map load, and off
// puts the player's sensitivity back. Snaps then keep that divider.
// The player's own routes (the Viewsnaps page, Record snap from this view)
// arm before a built-in one for the same place.
// Arming refuses with m_rawinput 0 (the divider acts on the raw read only)
// and warns about mouse filtering and zoom, never changing them. A load arms
// the route's first step only with its row on, and in Run mode only in
// challenge mode. Every action runs on the game thread when the player
// acts; nothing runs per frame.
namespace p2sr::viewsnaps {
	inline constexpr const char* on_load_setting{ "viewsnap_on_load" };
	inline constexpr const char* divider_setting{ "viewsnap_divider" };
	inline constexpr const char* auto_divider_setting{ "viewsnap_auto_divider" };
	inline constexpr const char* hint_setting{ "viewsnap_hint" };
	inline constexpr const char* crazy_box_setting{ "viewsnap_crazy_box" };
	inline constexpr const char* secret_panel_setting{ "viewsnap_secret_panel" };
	// kept, never listed (a '.' in the name): the saved values while armed,
	// and the auto divider's state while it stands.
	inline constexpr const char* saved_setting{ "viewsnaps.saved" };
	inline constexpr const char* auto_state_setting{ "viewsnaps.auto" };
	// the player's routes (routes_text), which the Viewsnaps page edits.
	inline constexpr const char* routes_setting{ "viewsnaps.routes" };

	inline constexpr std::uint32_t default_divider{ 500 };

	// the feature's settings, in the Viewsnaps section, as install adds
	// them (ui_sandbox shows the same).
	inline constexpr const char* section{ "Viewsnaps" };
	inline constexpr std::size_t row_count{ 9 };
	const setting_info_t*        rows( ) noexcept;

	// what the HUD hint shows; m_shown false holds it hidden.
	struct hint_view_t {
		bool        m_shown{ };
		std::string m_route;
		std::string m_step;  // "Snap 2 of 3"; empty before the first
		std::string m_hint;
	};

	struct sources_t {
		Events* m_events{ };
		Config* m_config{ };
		void*   m_context{ };
		// the routes file (srconfigs' viewsnap.cfg); null or unreadable: no built-in routes.
		const char* m_routes_file{ };

		bool ( *m_run )( void* context, const char* command ){ };
		bool ( *m_cvar )( void* context, const char* name, float& value ){ };
		void ( *m_toast )( void* context, const char* text, bool warning ){ };
		run_mode_t ( *m_mode )( void* context ){ };
		// where the player is: the place and srconfigs' category for it.
		void ( *m_where )( void* context, settings::here_t& here, bool& challenge_mode, std::string& category ){ };
		// the player holds zoom (+zoom).
		bool ( *m_zoomed )( void* context ){ };
		// the raw mouse read's count divider: a snap's (the carry dropped)
		// and the standing one (the carry kept). null: no divider here.
		void ( *m_set_divider )( void* context, std::uint32_t n ){ };
		void ( *m_set_standing )( void* context, std::uint32_t n ){ };
		// raw counts through a copy of the live divider, carry and all: the
		// game counts it would hand out. null: none (p2sr_viewsnap divide).
		bool ( *m_divide )( void* context, std::int32_t raw_x, std::int32_t raw_y, std::int32_t& game_x, std::int32_t& game_y ){ };
		// the hint changed; may be null.
		void ( *m_hint )( void* context, const hint_view_t& view ){ };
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

		// the player set the sensitivity on the Controls page: the auto
		// count divider compensates the new value.
		void sensitivity_changed( float value );

		// p2sr_viewsnap: status, arm <step>, divide <raw x> <raw y> (the
		// live divider's answer to raw counts, and the view after them from
		// the armed step's start). for the game test.
		void command( int count, const char* const* arguments, print_fn_t print, void* context );

		// puts every value back before the game closes.
		void shutdown( );

		std::size_t route_count( ) const noexcept {
			return m_routes.size( );
		}

		// the routes the Viewsnaps page lists: srconfigs' (read-only) and
		// the player's, which arm before a built-in one for the same place.
		const std::vector< snap_route_t >& builtin_routes( ) const noexcept {
			return m_routes;
		}
		const std::vector< snap_route_t >& player_routes( ) const noexcept {
			return m_player;
		}
		// the route that arms where the player is; null for none.
		const snap_route_t* route( ) const noexcept {
			return m_route;
		}
		// where the player is, and srconfigs' category there when asked.
		settings::here_t here( std::string* category = nullptr ) const;
		// a route holds where the player is (its choice aside).
		bool holds_here( const snap_route_t& route ) const;

		// the page's edits to the player's routes, each saved at once: a
		// copy of a built-in route, a new one for the map loaded (-1 at the
		// menu or with max_player_routes), one replaced (a name, its steps:
		// false for no name or past max_steps) or deleted.
		std::int32_t copy_route( std::size_t builtin );
		std::int32_t new_route( );
		bool         set_route( std::size_t index, const snap_route_t& route );
		bool         delete_route( std::size_t index );

		// the route Record snap from this view adds to: the page's open one
		// while it holds here, else the first of the player's that does,
		// else a new one. -1 for none.
		void set_editing( std::int32_t index ) noexcept {
			m_editing = index;
		}
		std::int32_t editing( ) const noexcept {
			return m_editing;
		}

		// Record snap from this view (practice only): the first press keeps
		// the view as the snap's start, the second adds the step from it to
		// the view now. false when it refused (Run mode, the menu), saying
		// why.
		bool record( );
		// Record snap from this view may record: Practice mode.
		bool may_record( ) const {
			return m_installed && m_sources.m_mode( m_sources.m_context ) == run_mode_t::practice;
		}
		// a start is kept, waiting for the second press.
		bool recording( ) const noexcept {
			return m_from_on;
		}
		const view_t& recorded_from( ) const noexcept {
			return m_from;
		}

		// called after the player's routes or the recorder changed (the
		// page shows them again); one listener, null for none.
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
		setting_id_t  find_or_add( const setting_info_t& info );
		bool          run( const std::string& command ) const;
		float         cvar( const char* name, float fallback ) const;
		void          toast( const char* text, bool warning ) const;
		void          find_route( );
		bool          arm( std::size_t step, bool quiet );
		void          restore( );
		void          apply_auto( bool on );
		std::uint32_t row_divider( ) const;
		void          show( );
		const char*   picked( const std::string& choice ) const;
		void          save_routes( );

		static void on_setting( void* context, setting_id_t setting );
		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_first_frame( void* context, const frame_event_t& event );

		sources_t                   m_sources{ };
		std::vector< snap_route_t > m_routes;
		const snap_route_t*         m_route{ };
		std::int32_t                m_armed{ -1 };  // the step armed; -1 for none
		snap_step_t                 m_step{ };      // the armed step, and the values it set
		snap_values_t               m_values{ };
		float                       m_pitch_turn{ default_turn };
		bool                        m_enabled{ };
		bool                        m_installed{ };
		bool                        m_ready{ };  // the first frame came: the console takes commands
		bool                        m_saved_on{ };
		saved_mouse_t               m_saved{ };
		bool                        m_auto_on{ };  // the standing divider is applied
		auto_divider_t              m_auto{ };
		bool                        m_applying{ };  // our own setting writes, which the listener ignores
		hint_view_t                 m_view;
		std::vector< snap_route_t > m_player;  // the player's routes, before the built-in ones
		std::int32_t                m_editing{ -1 };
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
		setting_id_t m_auto_setting{ invalid_setting };
		setting_id_t m_routes_setting{ invalid_setting };
	};
}
