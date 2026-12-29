#pragma once

#include "component.h"
#include "hud/share_panel.h"
#include "ui.h"
#include "ui_bind.h"
#include "viewsnaps.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the viewsnap route editor: an in-game panel for the loaded map's set, the base set until the first edit makes it the
// player's own file. each route opens under its row with its snaps, and Share exports or imports the set. it only reads
// the view and changes no gameplay, so it works in both modes.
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
		// to p2sr_snap edit and record work in the open panel; null: Escape only.
		const char* ( *m_binding )( void* context, std::int32_t code );
		void*       m_context;
		const char* m_user_data;  // the Share panel's files; null: none
	};

	// "6 snaps", or "No snaps yet".
	std::string snaps_text( std::size_t count );

	class ViewsnapsPanel : public SelfAdding< ViewsnapsPanel, Component > {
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

		ViewsnapsPanel( );
		~ViewsnapsPanel( ) override;

		void install( ) override;
		void remove( ) override;

		// registers the screen and its model; false when the UI refused any of it.
		bool install( const panel_sources_t& sources );

		// shows the routes and where the player is, read again.
		void refresh( );

		// the list's buttons, by row (the route's place in the set).
		bool open_route( std::size_t row );  // again: closes it
		bool ask_delete( std::size_t row );  // a second press deletes
		void cancel_delete( );
		bool add( );  // a new route for the map loaded

		// Reset to community (Delete all, with no base set) asks; a second press deletes the player's file for the map.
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

		// open( ) over the running game, from a menu: what covers it closes and it resumes, so the player can try the
		// route.
		bool open_in_level( );
		void close( );
		bool showing( ) const noexcept {
			return m_showing;
		}

		// the panel on the screen's left instead of its right, and folded to
		// its title bar; both slide or fade.
		void set_panel_left( bool left );
		void set_collapsed( bool collapsed );

		// a key on the panel (ui_key): Escape closes a confirm, then the
		// open route, then the panel; a key bound to p2sr_snap edit
		// closes it, and one bound to p2sr_snap record records.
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
		// viewsnaps_panel_edit.cpp: changing the routes and their steps, and sharing them.

		// install( )'s steps.
		void list_choices( );
		bool bind_model( );
		void bind_events( model_binder_t& bind );
		bool bind_share( );

		// what the panel shows, a part at a time (refresh).
		void leave_map( const std::string& map );
		void list_routes( );
		void describe_set( );
		void describe_record( );
		void list_steps( const snap_route_t& route );
		void list_step( const snap_step_t& step, step_row_t& row ) const;

		// the set shown: an import's preview, else the map's.
		std::vector< snap_route_t > set( ) const;

		// the open route, which Record adds to; null for none. editable_route is null while an import is
		// previewed too, or when it has no such step.
		void                set_open( std::int32_t index );
		const snap_route_t* open_route_of( ) const;
		const snap_route_t* editable_route( std::size_t step ) const;

		// keep an edit: the whole set, or the open route in it.
		bool save( std::vector< snap_route_t > routes );
		bool edit( const snap_route_t& route );

		// why an edit was refused, shown in the panel. Always false, for the edit to return.
		bool refuse( const char* why );

		// what the buttons and fields send: a row, and for some a value.
		template < bool ( ViewsnapsPanel::*method )( std::size_t row ) >
		void row_pressed( const char* const* arguments, std::size_t count );
		bool move_up( std::size_t step );
		bool move_down( std::size_t step );
		void name_typed( const char* const* arguments, std::size_t count );
		void field_typed( const char* const* arguments, std::size_t count );
		void kind_picked( const char* const* arguments, std::size_t count );
		void lock_picked( const char* const* arguments, std::size_t count );
		void switch_side( );
		void switch_collapsed( );

		// the Share panel's actions (share::panel_actions_t).
		void share_name( std::string& name );
		bool share_export( const std::string& name, std::string& payload, std::string& error );
		bool share_preview( const std::string& payload, std::string& name, std::string& summary, std::string& error );
		bool share_keep( const std::string& name, std::string& error );
		void share_drop( );

		// what Import does to the player's own routes for the map now, as the preview says it.
		const char* import_says( ) const;

		panel_sources_t   m_sources{ };
		ui_model_t        m_model{ invalid_model };
		std::string       m_shown_map;         // the map whose set shows
		std::int32_t      m_open_index{ -1 };  // the open route's place in the set; -1 for none
		share::SharePanel m_share;

		// an import previewed in the list until Import keeps it or Cancel drops it, and what its preview said that does.
		std::vector< snap_route_t > m_preview;
		bool                        m_previewing{ };
		std::string                 m_preview_said;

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
		bool         m_user_set{ };              // the map's set is the player's file: Reset to community shows
		char         m_reset[ 24 ]{ };           // "Reset to community", or "Delete all" with no base set
		char         m_reset_question[ 96 ]{ };  // what the second press does
		char         m_origin[ 96 ]{ };          // "Your own routes", "The community routes: an edit makes them your own"
		bool         m_editable{ };              // no import is previewed
		bool         m_open_here{ };             // the open route holds here: its snaps have Try snap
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
