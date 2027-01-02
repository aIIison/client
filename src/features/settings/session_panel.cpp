#include "session_panel.h"

#include "callback.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "cm_maps.h"
#include "menus/pause_screen.h"
#include "menus/screen_shared.h"
#include "open_settings.h"
#include "run/run_mode.h"
#include "screen_input.h"
#include "session_tools.h"
#include "takeover/takeover.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "ui_bind.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstring>

// the Session settings panel: the screen, its keys, the line that says what a row does, and the sections that follow
// where the player is.
namespace p2sr::settings {
	namespace {
		// what a setting's row does. "" for an Advanced row, which says itself what is under it, and for no row.
		const char* sentence_of( const SettingsModel& page, setting_id_t row ) {
			for( std::size_t index = 0; index < *page.row_count( ); ++index ) {
				const row_t& shown = page.rows( )[ index ];
				if( shown.is( row_kind_t::setting ) && static_cast< setting_id_t >( shown.m_id ) == row )
					return shown.m_description;
			}

			return "";
		}
	}

	SessionPanel::SessionPanel( ) : SelfAdding{ screen_id, stage_t::menus } {
		needs< pause::PauseScreen >( );
	}

	void SessionPanel::install( ) {
		// without Settings there are no rows to show, and the menu works without the panel.
		if( !get< OpenSettings >( ).works( ) )
			return;

		// the panel, then its tools' rows.
		if( !add_panel( ) || !add_tool_rows( client( ) ) )
			fail( "the UI refused its document or data" );
	}

	bool SessionPanel::add_panel( ) {
		// the screen's own values.
		m_model = ui( ).create_model( model_name );

		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui( ), m_model, this };
		bind.event< &SessionPanel::key >( "key" );
		bind.value( "run_locked", m_run_locked );
		bind.value( "sentence", m_sentence );
		bind.value( "sentence_shown", m_sentence_shown );
		bind.event< &SessionPanel::switch_to_practice >( "practice" );
		bind.event< &SessionPanel::close >( "close" );

		// the Editors row: an editor closes the panel and the menu, and says why when it can't open.
		row_tool_t editors{ };
		editors.m_setting     = editors_row;
		editors.m_act         = member_callback< &SessionPanel::open_editor >;
		editors.m_context     = this;
		editors.m_labels[ 0 ] = "Viewsnaps";
		editors.m_labels[ 1 ] = "Triggers";
		bind.also( get< OpenSettings >( ).screen( ).set_row_tool( editors ) );

		return bind.m_bound && ui( ).add_screen( screen_id, document );
	}

	void SessionPanel::open_editor( std::int32_t which ) {
		close( );

		if( which == 0 )
			get< viewsnaps::ViewsnapsPanel >( ).open_in_level( );
		else
			get< triggers::TriggerTools >( ).open_in_level( );
	}

	void SessionPanel::remove( ) {
		if( m_model == invalid_model )
			return;

		close( );
		ui( ).destroy_model( m_model );

		// a tool without anything is a plain row.
		row_tool_t none{ };
		none.m_setting = editors_row;
		get< OpenSettings >( ).screen( ).set_row_tool( none );

		m_model          = invalid_model;
		m_run_locked     = false;
		m_where          = { };
		m_sentence_shown = false;
	}

	bool SessionPanel::open( ) {
		if( m_model == invalid_model )
			return false;

		if( m_open )
			return true;

		// the panel shows for where the player is now.
		SettingsScreen& settings = get< OpenSettings >( ).screen( );
		m_where                  = where_now( );
		m_run_locked             = !m_where.m_practice;
		ui( ).dirty( m_model, "run_locked" );
		settings.set_session_where( m_where );

		if( !settings.show_page_rows( session_page_id ) )
			return false;

		// with the focus on its first row.
		settings.page_focus_edge( -1 );
		describe( settings.page_model( ).focused( ) );
		m_open  = show_screen( ui( ), &events( ), screen_id, member_callback< &SessionPanel::on_frame >, this );
		m_fresh = m_open;

		// while it is open, the line follows the pointer too.
		if( m_open )
			settings.set_page_hover( member_callback< &SessionPanel::describe >, this );

		return m_open;
	}

	void SessionPanel::close( ) {
		if( !m_open )
			return;

		SettingsScreen& settings = get< OpenSettings >( ).screen( );
		settings.close_popups( );
		settings.set_page_hover( nullptr, nullptr );
		hide_screen( &ui( ), &events( ), screen_id, member_callback< &SessionPanel::on_frame >, this );
		m_open = false;
	}

	// which of the panel's sections apply where the player is.
	session_where_t SessionPanel::where_now( ) const {
		const game_state_t& state = client( ).game_state( );
		const cm_map_t*     map   = find_cm_map( state.m_map );
		session_where_t     where{ };

		// the mode, coop, a chamber a recorded partner can play, an online game of the player's own, and a takeover.
		where.m_practice     = !get< run_mode::RunMode >( ).in_run_mode( );
		where.m_coop         = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;
		where.m_coop_chamber = map && map->m_mode == cm_mode_t::coop;
		where.m_hosting      = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
		where.m_takeover     = get< takeover::Takeover >( ).running( );

		// the map as its viewsnap route row names it.
		if( state.m_map[ 0 ] )
			copy_text( where.m_map, get< viewsnaps::Viewsnaps >( ).map( ) );

		return where;
	}

	// the sections show where they apply; a change (the pause menu's switch, a partner joining) lays
	// the rows out again, and a section that comes fades in.
	void SessionPanel::refresh_where( ) {
		const session_where_t where = where_now( );

		// compared field by field, so nothing changes while still.
		const bool same_mode = where.m_practice == m_where.m_practice;
		const bool same_coop = where.m_coop == m_where.m_coop && where.m_coop_chamber == m_where.m_coop_chamber &&
		                       where.m_hosting == m_where.m_hosting;
		const bool same_takeover = where.m_takeover == m_where.m_takeover;
		if( same_mode && same_coop && same_takeover && std::strcmp( where.m_map, m_where.m_map ) == 0 )
			return;

		// the rows wait a frame unseen, then fade in where they are now.
		SettingsScreen& settings = get< OpenSettings >( ).screen( );
		m_where                  = where;
		m_run_locked             = !where.m_practice;
		ui( ).dirty( m_model, "run_locked" );
		settings.hold_page_rows( );
		settings.set_session_where( m_where );
		settings.show_page_rows( session_page_id );
		describe( settings.page_model( ).focused( ) );
	}

	// the line under the rows changes when the focus or the pointer goes to a row that does something else.
	void SessionPanel::describe( setting_id_t row ) {
		const char* const says = sentence_of( get< OpenSettings >( ).screen( ).page_model( ), row );
		if( std::strcmp( says, sentence( ) ) == 0 )
			return;

		// the last one stays in the line while it fades out.
		m_sentence_shown = says[ 0 ] != '\0';
		if( m_sentence_shown )
			copy_text( m_sentence, says );

		ui( ).dirty( m_model, "sentence" );
		ui( ).dirty( m_model, "sentence_shown" );
	}

	void SessionPanel::switch_to_practice( ) {
		get< pause::PauseScreen >( ).switch_mode( run_mode_t::practice, false );

		if( m_open )
			refresh_where( );
	}

	void SessionPanel::on_frame( const frame_event_t& event ) {
		SettingsScreen& settings = get< OpenSettings >( ).screen( );
		m_fresh                  = false;

		// before anything changes where: rows such a change brought, which waited unseen for a frame, fade in.
		if( m_open )
			settings.settle_page_rows( );

		refresh_where( );

		// a tool's bind ran while the panel shows: its row follows.
		settings.refresh_tools( );

		// the menu under it going away (the game resumed, the map ended) closes it.
		if( !map_started( event ) || !get< pause::PauseScreen >( ).showing( ) )
			close( );
	}

	void SessionPanel::key( std::int32_t key, bool shift ) {
		SettingsScreen& settings = get< OpenSettings >( ).screen( );

		switch( key ) {
		case ui_key::escape:
			// what is open over the panel first.
			if( settings.values( ).showing( ) )
				settings.values( ).close( );
			else if( settings.places( ).showing( ) )
				settings.places( ).close( );
			else
				close( );

			return;

		case ui_key::up:
		case ui_key::down:
			settings.move_page_focus( key == ui_key::up ? -1 : 1 );
			break;

		case ui_key::home:
		case ui_key::end:
			settings.page_focus_edge( key == ui_key::home ? -1 : 1 );
			break;

		default:
			settings.page_row_key( key, shift );
			return;
		}

		// the line follows the focus, also when the pointer moved to another row since.
		describe( settings.page_model( ).focused( ) );
	}
}
