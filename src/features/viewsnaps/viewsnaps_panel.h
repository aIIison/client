#pragma once

#include "hud/share_panel.h"
#include "ui.h"
#include "ui_bind.h"
#include "viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the viewsnap route editor (docs/viewsnaps-plan.md, V7): an in-game panel
// like the trigger editor's (screens/viewsnaps/editor.rml), over the running
// game, in Run mode as in Practice: editing and recording only read the view
// and change no gameplay. It edits the map loaded now's set only, as the
// trigger editor does (Viewsnaps::map_set): the base set until the first
// edit makes it the player's own file, which Reset to base deletes (a
// second press confirms). Each route opens under its row with its name and
// steps, each step a row (from, to, kind, lock, hint) with its fields, Up,
// Down and Remove. Share exports the set, or imports one for this map
// (hud/share_panel.h). Which route a map arms isn't chosen here. Record snap from this view adds a step to the open
// route: the first press keeps the view as the start, the second adds the step to the view now. The panel moves to
// either side and folds to its title bar. It opens from Edit viewsnaps on Session settings' Run heading (where the
// viewsnap rows are) and on a chamber in Practice, and the key bound to p2sr_viewsnap edit
// (Client::open_viewsnap_editor).
// The "viewsnap_editor" data model. All calls on the game thread, when the
// panel opens or the player acts there; never per frame.
namespace p2sr::viewsnaps {
	// one route of the map's set as RML binds it.
	struct route_row_t {
		std::int32_t m_index;  // its place in the set, for the row's events
		bool         m_open;   // its steps show under it
		char         m_name[ 64 ];
		char         m_where[ 96 ];    // "Challenge mode · Hard"
		char         m_summary[ 96 ];  // "6 snaps · Arms here"
	};

	// one step of the open route.
	struct step_row_t {
		std::int32_t m_index;
		std::int32_t m_kind;      // snap_kind_t
		std::int32_t m_lock;      // axis_lock_t
		bool         m_pickable;  // editable, and its kind one the choice lists (kind_infos)
		bool         m_locks;     // editable, and its kind takes a lock: the lock choice shows
		bool         m_angles;    // a pickable kind: the angle fields show
		bool         m_first;
		bool         m_last;
		bool         m_fresh;        // Record snap just added it: marked and scrolled to
		char         m_label[ 24 ];  // "Snap 1"
		char         m_kind_label[ 24 ];
		char         m_move[ 96 ];    // "From 89°, 45° to -12.5°, 90°"
		char         m_detail[ 96 ];  // "Pitch locked · Count divider: the Settings rows'"
		char         m_hint[ 96 ];    // as the HUD shows it
		char         m_from_pitch[ 16 ];
		char         m_from_yaw[ 16 ];
		char         m_to_pitch[ 16 ];
		char         m_to_yaw[ 16 ];
		char         m_hint_text[ 96 ];
	};

	// one entry of a snap's kind choice (the pickable kinds of kind_infos)
	// or lock choice (lock_infos).
	struct kind_row_t {
		std::int32_t m_kind;  // snap_kind_t, or axis_lock_t in the lock choice
		char         m_label[ 24 ];
	};

	struct panel_sources_t {
		Ui*        m_ui;
		Viewsnaps* m_viewsnaps;

		// the command the game binds to an engine key code, so the keys bound
		// to p2sr_viewsnap edit and record work in the open panel; null: Escape only.
		const char* ( *m_binding )( void* context, std::int32_t code );
		void*       m_context;
		const char* m_user_data;  // the Share panel's files; null: none
	};

	class ViewsnapsPanel {
	public:
		static constexpr const char* screen_id  = "viewsnap_editor";
		static constexpr const char* model_name = "viewsnap_editor";
		static constexpr const char* document   = "screens/viewsnaps/editor.rml";
		static constexpr std::size_t max_rows{ max_player_routes };

		// a step's fields, as field( step, which, text ) names them.
		enum class field_t : std::int32_t {
			from_pitch,
			from_yaw,
			to_pitch,
			to_yaw,
			hint
		};

		ViewsnapsPanel( ) = default;
		~ViewsnapsPanel( );
		ViewsnapsPanel( const ViewsnapsPanel& )            = delete;
		ViewsnapsPanel& operator=( const ViewsnapsPanel& ) = delete;

		// registers the screen and its model; false when the UI refused any of it.
		bool install( const panel_sources_t& sources );
		void remove( );

		// the routes and where the player is, read again.
		void refresh( );

		// the list's buttons, by row (the route's place in the set).
		bool open_route( std::size_t row );  // again: closes it
		bool ask_delete( std::size_t row );  // a second press deletes
		void cancel_delete( );
		bool add( );  // a new route for the map loaded

		// Reset to base (Delete all, with no base set): a second press
		// deletes the player's file for the map.
		bool ask_reset( );

		// the open route's editor.
		bool rename( const char* name );
		bool field( std::size_t step, field_t which, const char* text );
		bool set_kind( std::size_t step, snap_kind_t kind );  // a pickable kind only
		bool set_lock( std::size_t step, axis_lock_t lock );  // a snap or mini-snap only
		bool move_step( std::size_t step, int places );
		bool remove_step( std::size_t step );
		bool record( );

		// Try snap: arms a step of the open route at once and hides the
		// panel, so the mouse is the player's to test it.
		bool try_snap( std::size_t step );

		// the panel, unfolded, on the routes as they are now.
		bool open( );
		void close( );
		bool showing( ) const noexcept {
			return m_showing;
		}

		// the panel on the screen's left instead of its right, and folded to
		// its title bar; both slide or fade.
		void set_panel_left( bool left );
		void set_collapsed( bool collapsed );

		// a key on the panel (ui_key): Escape closes a confirm, then the
		// open route, then the panel; a key bound to p2sr_viewsnap edit
		// closes it, and one bound to p2sr_viewsnap record records.
		void key( std::int32_t key );

		const route_row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		std::size_t row_count( ) const noexcept {
			return m_count;
		}

		const step_row_t* steps( ) const noexcept {
			return m_steps.data( );
		}

		std::size_t step_count( ) const noexcept {
			return m_step_count;
		}

		const char* note( ) const noexcept {
			return m_note;
		}

		const char* origin( ) const noexcept {
			return m_origin;
		}

		share::SharePanel& share_panel( ) noexcept {
			return m_share;
		}

	private:
		void list_choices( );
		bool bind_model( );
		void bind_events( model_binder_t& bind );

		void                        publish( );
		void                        set_open( std::int32_t index );  // the open route, which Record adds to
		void                        publish_steps( const snap_route_t& route );
		std::vector< snap_route_t > set( ) const;  // the set shown: an import's preview, else the map's
		const snap_route_t*         open_route_of( ) const noexcept;
		bool                        save( std::vector< snap_route_t > routes );
		bool                        edit( const snap_route_t& route );  // the open route replaced

		// the Share panel's actions (share::panel_actions_t).
		static void share_name( void* context, std::string& name );
		static bool share_export( void* context, const std::string& name, std::string& payload, std::string& error );
		static bool share_preview( void* context, const std::string& payload, std::string& name, std::string& summary,
		                           std::string& error );
		static bool share_keep( void* context, const std::string& name, std::string& error );
		static void share_drop( void* context );

		panel_sources_t   m_sources{ };
		ui_model_t        m_model{ invalid_model };
		std::int32_t      m_open_index{ -1 };  // the open route's place in the set; -1 for none
		share::SharePanel m_share;

		// an import previewed in the list until Import keeps it or Cancel drops it.
		std::vector< snap_route_t > m_preview;
		bool                        m_previewing{ };

		// fixed tables, made at install and never resized, so the UI's
		// pointers to them stay valid.
		std::vector< route_row_t > m_rows;
		std::size_t                m_count{ };
		std::vector< step_row_t >  m_steps;
		std::size_t                m_step_count{ };
		std::vector< kind_row_t >  m_kinds;
		std::size_t                m_kind_count{ };
		std::vector< kind_row_t >  m_locks;
		std::size_t                m_lock_count{ };

		// bound scalars.
		std::int32_t m_confirm{ -1 };  // the row asking to delete
		bool         m_confirm_reset{ };
		bool         m_user_set{ };      // the map's set is the player's file: Reset to base shows
		char         m_reset[ 24 ]{ };   // "Reset to base", or "Delete all" with no base set
		char         m_origin[ 96 ]{ };  // "Your own routes", "The base routes: an edit makes them your own"
		bool         m_editable{ };      // no import is previewed
		bool         m_open_here{ };     // the open route holds here: its snaps have Try snap
		bool         m_may_record{ };
		bool         m_recording{ };  // a start is kept
		bool         m_in_map{ };
		bool         m_panel_left{ };
		bool         m_collapsed{ };
		bool         m_showing{ };
		char         m_name[ 48 ]{ };
		char         m_map[ 160 ]{ };     // the one line a map with no route shows
		char         m_record[ 160 ]{ };  // what Record snap from this view does next
		char         m_note[ 160 ]{ };    // why an edit was refused
	};
}
