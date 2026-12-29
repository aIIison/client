#include "pause_screen.h"

#include "callback.h"
#include "challenge_mode/cm_bind.h"
#include "challenge_mode/cm_screen.h"
#include "cm_maps.h"
#include "demos/demos_screen.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "text.h"
#include "workshop/map_files.h"
#include "workshop_map.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace p2sr::pause {
	namespace {
		// the entries as the menu shows them, top to bottom.
		constexpr entry_t shown[]{ entry_t::resume, entry_t::restart, entry_t::select_chamber,
		                           entry_t::go_to_hub, entry_t::swap_host, entry_t::settings,
		                           entry_t::session_settings, entry_t::hud_layout, entry_t::exit_to_menu,
		                           entry_t::quit };
		static_assert( std::size( shown ) == static_cast< std::size_t >( entry_t::count ),
		               "every entry is shown once" );

		constexpr std::int32_t last_entry = static_cast< std::int32_t >( entry_t::count ) - 1;

		// the bottom line of an entry that needs no explaining, and the reasons more than one place gives.
		constexpr const char* paused_note{ "The game is paused" };
		constexpr const char* demo_note{ "Not while a demo plays" };
		constexpr const char* unavailable_note{ "Not available here" };

		// an entry's place in the menu; the end for an unknown one.
		std::size_t shown_at( std::int32_t entry ) noexcept {
			std::size_t place{ };
			while( place < std::size( shown ) && static_cast< std::int32_t >( shown[ place ] ) != entry )
				++place;

			return place;
		}

		// what Restart does or why it can't act, going by the map alone.
		const char* restart_note( const game_state_t& state ) noexcept {
			if( state.m_demo_playback )
				return demo_note;

			if( !state.m_map[ 0 ] || !state.m_challenge_mode )
				return "Only in a challenge mode chamber";

			return state.m_coop_role == coop_role_t::guest ? "The host restarts the chamber"
			                                               : "A new attempt, like the restart key";
		}

		// what Select chamber does in this session, or why it can't act.
		const char* select_note( const game_state_t& state ) noexcept {
			if( !state.m_map[ 0 ] )
				return unavailable_note;

			switch( chamber_select( state ) ) {
			case chamber_select_t::single_player:
				return state.m_challenge_mode ? "Another chamber, still in challenge mode"
				                              : "Another chamber, outside challenge mode";
			case chamber_select_t::coop_host:
				return "You both move there, no new invite";
			case chamber_select_t::coop_guest:
				return "The host picks the chamber";
			default:
				return demo_note;
			}
		}

		// whether a run would end; only asked when an entry would end it.
		bool run_going( const pause_actions_t& actions ) {
			return actions.m_run_going && actions.m_run_going( actions.m_context );
		}

		// what the player is in: "Demo", "Challenge mode", "Coop" or "Single player".
		const char* session_name( const game_state_t& state ) noexcept {
			if( state.m_demo_playback )
				return "Demo";

			if( state.m_challenge_mode )
				return "Challenge mode";

			return state.m_coop_role != coop_role_t::none ? "Coop" : "Single player";
		}

		// why a restart can't go on, for the player. the plan's reason is a console line:
		// "[p2sr] restart: why".
		void write_reason( const char* why, char* text, std::size_t size ) {
			constexpr const char prefix[]{ "[p2sr] restart: " };

			if( !why )
				why = "";

			if( std::strncmp( why, prefix, sizeof( prefix ) - 1 ) == 0 )
				why += sizeof( prefix ) - 1;

			copy_text( text, size, why );

			text[ 0 ] = uppercase( text[ 0 ] );
		}
	}

	// -- where the player is --

	chamber_select_t chamber_select( const game_state_t& state ) noexcept {
		if( state.m_demo_playback )
			return chamber_select_t::demo;

		if( state.m_coop_role == coop_role_t::guest )
			return chamber_select_t::coop_guest;

		return state.m_coop_role == coop_role_t::host ? chamber_select_t::coop_host : chamber_select_t::single_player;
	}

	bool chamber_fits( chamber_select_t select, const char* map ) noexcept {
		if( !find_cm_map( map ) )
			return false;

		if( select == chamber_select_t::coop_host )
			return cm::coop_map( map );

		return select == chamber_select_t::single_player && !cm::coop_map( map );
	}

	picker_t picker_for( const game_state_t& state, bool partner ) noexcept {
		if( workshop::map_number( state.m_map ) != 0 )
			return picker_t::workshop;

		// with a real partner here, none is recorded.
		const bool alone = state.m_coop_role == coop_role_t::host && state.m_splitscreen;

		return partner && alone ? picker_t::practice : picker_t::list;
	}

	bool hub_offered( const game_state_t& state ) noexcept {
		// is this a coop session that is played, out of challenge mode?
		const bool coop = state.m_coop_role != coop_role_t::none && !state.m_demo_playback;
		if( !coop || !state.m_map[ 0 ] || state.m_challenge_mode )
			return false;

		// "mp_coop_lobby_3", and the one from before Art Therapy.
		const bool in_hub = starts_without_case( state.m_map, "mp_coop_lobby" );

		return !in_hub && !workshop_map( state.m_map );
	}

	bool hub_open( const game_state_t& state, coop_lobby::coop_progress_t progress ) noexcept {
		// split screen counts every map as finished.
		if( state.m_splitscreen || std::strcmp( state.m_map, "mp_coop_start" ) != 0 )
			return true;

		return progress == coop_lobby::coop_progress_t::kept;
	}

	void build_view( const game_state_t& state, pause_view_t& view ) {
		// the map, and what kind of session it is.
		view = { };
		copy_text( view.m_map, demos::map_display_name( state.m_map ) );
		copy_text( view.m_detail, session_name( state ) );

		// can the chamber restart? a demo and a host's guest can't.
		const bool in_control = !state.m_demo_playback && state.m_coop_role != coop_role_t::guest;
		view.m_can_restart    = state.m_map[ 0 ] && state.m_challenge_mode && in_control;
		copy_text( view.m_restart_note, restart_note( state ) );

		// can another chamber load in this session?
		view.m_select     = chamber_select( state );
		view.m_can_select = state.m_map[ 0 ] && in_control;
		copy_text( view.m_select_note, select_note( state ) );

		view.m_hub_shown = hub_offered( state );
	}

	void apply_restart_plan( const game_state_t& state, const restart::reset_plan_t& plan, pause_view_t& view,
	                         bool instant ) {
		// does it start the whole run again?
		view.m_restart_run = restart::resets_run( plan.m_kind );

		// in a demo it can't act, as build_view says.
		if( state.m_demo_playback )
			return;

		view.m_can_restart = plan.m_kind != restart::reset_kind_t::unavailable;

		if( view.m_restart_run ) {
			copy_text( view.m_restart_note, "The whole run again from its start" );
			return;
		}

		if( view.m_can_restart && instant ) {
			copy_text( view.m_restart_note, "Loads the level again; the restart key is instant" );
			return;
		}

		if( view.m_can_restart ) {
			copy_text( view.m_restart_note, state.m_challenge_mode ? "A new attempt, like the restart key"
			                                                       : "The level again from its start" );

			return;
		}

		write_reason( plan.m_why, view.m_restart_note, sizeof( view.m_restart_note ) );
	}

	// -- set-up --

	PauseScreen::PauseScreen( )
	    : Feature{ "pause_menu", "show the client's pause menu instead of the game's own when Esc pauses a level" } {
		goes_in( stage_t::menus );
		frontend( );

		// Select chamber's panel is the challenge mode browser's.
		after< cm::CmScreen >( );
	}

	PauseScreen::~PauseScreen( ) {
		remove( );
	}

	bool PauseScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;

		if( Config* config = m_sources.m_config ) {
			m_confirm_setting = find_or_add( *config,
			                                 { confirm_setting, "client", "Interface", "Ask before switching mode",
			                                   "In the pause menu, when you switch to Practice during a run.", setting_type_t::toggle, 1.0,
			                                   0.0, 1.0, nullptr } );
		}

		if( m_sources.m_events )
			m_sources.m_events->add_listener< mode_changed_event_t >( member_callback< &PauseScreen::mode_changed >,
			                                                          this );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	bool PauseScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };

		// the entries, the mode and the questions.
		bind.value( "focus", m_focus );
		bind.value( "mode", m_mode );
		bind.value( "confirm", m_confirm );
		bind.value( "confirm_switch", m_confirm_switch );
		bind.value( "beside_panel", m_beside_panel );
		bind.value( "bottom_line", m_bottom_line );
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( !m_sources.m_invite_card || m_sources.m_invite_card->bind( ui, m_model ) );

		// the header, and what Restart and Select chamber can do.
		bind.value( "map", m_view.m_map );
		bind.value( "detail", m_view.m_detail );
		bind.value( "can_restart", m_view.m_can_restart );
		bind.value( "restart_run", m_view.m_restart_run );
		bind.value( "can_select", m_view.m_can_select );
		bind.value( "select_note", m_view.m_select_note );
		bind.value( "hub_shown", m_view.m_hub_shown );
		bind.value( "hub_open", m_view.m_hub_open );

		// the chamber list.
		bind.value( "picking", m_picking );
		bind.value( "chapter", m_chapter );
		bind.value( "picked", m_picked );
		bind.value( "chapter_title", m_chapter_title );

		// the coop host swap.
		bind.value( "swap_shown", m_swap.m_shown );
		bind.value( "swap_can_act", m_swap.m_can_act );
		bind.value( "swap_waiting", m_swap.m_waiting );
		bind.value( "swap_title", m_swap.m_title );

		bind.list( "chapters", cm::chapter_tab_fields, m_tabs.data( ), m_tab_count );
		bind.list( "chambers", cm::chamber_row_fields, m_rows.data( ), m_row_count );

		// the picked chamber's panel, the CM browser's.
		cm::ChamberPanel::sources_t panel{ };
		panel.m_ui       = &ui;
		panel.m_store    = m_sources.m_store;
		panel.m_config   = m_sources.m_config;
		panel.m_attempts = m_sources.m_attempts;
		panel.m_actions  = m_sources.m_chamber_actions;
		bind.also( m_panel.bind( panel, m_model ) );

		bind_events( bind );
		return bind.m_bound;
	}

	void PauseScreen::bind_events( model_binder_t& bind ) {
		// a click anywhere on the menu (its body's), after the element's own.
		bind.event< &PauseScreen::clicked >( "clicked" );
		bind.event< &PauseScreen::show_chapter >( "chapter" );
		bind.event< &PauseScreen::pick_chamber >( "pick" );
		bind.event< &PauseScreen::load_chamber >( "load" );
		bind.event< &PauseScreen::close_picker >( "back" );
		bind.event< &PauseScreen::set_focus >( "focus" );
		bind.event< &PauseScreen::entry_pressed >( "select" );
		bind.event< &PauseScreen::mode_pressed >( "mode" );
		bind.event< &PauseScreen::key >( "key" );
	}

	void PauseScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_invite_card )
			m_sources.m_invite_card->unbind( m_model );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_panel.unbind( );
		m_model           = invalid_model;
		m_open            = false;
		m_installed       = false;
		m_sources         = { };
		m_confirm_setting = invalid_setting;
	}

	// -- opening and closing --

	bool PauseScreen::open( ) {
		if( !m_installed || !on( ) )
			return false;

		// it starts on Resume, with no list and no question.
		m_focus          = static_cast< std::int32_t >( entry_t::resume );
		m_picking        = false;
		m_confirm        = -1;
		m_confirm_switch = false;

		read_session( );
		read_swap( );
		read_panel( );
		publish( );

		if( m_open )
			return true;

		// the game resuming or the map ending closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, member_callback< &PauseScreen::frame >,
		                      this );

		return m_open;
	}

	// the header, and what Restart, Select chamber and Go to hub can do in this session.
	void PauseScreen::read_session( ) {
		const pause_actions_t& actions = m_sources.m_actions;
		m_view                         = { };

		if( const game_state_t* state = m_sources.m_state ) {
			build_view( *state, m_view );
			copy_text( m_view.m_map, actions.m_names.shown( state->m_map ) );

			const bool instant = actions.m_instant && actions.m_instant( actions.m_context );
			if( actions.m_restart_plan )
				apply_restart_plan( *state, actions.m_restart_plan( actions.m_context ), m_view, instant );

			auto progress = coop_lobby::coop_progress_t::unknown;
			if( actions.m_progress )
				progress = actions.m_progress( actions.m_context );

			m_view.m_hub_open = hub_open( *state, progress );
		}

		// without the store or the client's load there is nothing to pick from.
		if( m_view.m_can_select && ( !m_sources.m_store || !actions.m_load_chamber ) ) {
			m_view.m_can_select = false;
			copy_text( m_view.m_select_note, unavailable_note );
		}

		// some sessions pick on a screen of its own. a list that is open stays.
		const bool may_open = !picking( ) && m_view.m_can_select && actions.m_open_picker && actions.m_picker;
		m_picker            = may_open ? actions.m_picker( actions.m_context ) : nullptr;

		if( m_picker )
			std::snprintf( m_view.m_select_note, sizeof( m_view.m_select_note ), "Another map from the %s", m_picker );
	}

	void PauseScreen::close( ) {
		m_panel.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &PauseScreen::frame >, this );
		m_open = false;
	}

	void PauseScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void PauseScreen::publish( ) {
		// the bottom line: the question, or the focused entry's note, which the chamber list shows itself.
		if( m_confirm == static_cast< std::int32_t >( entry_t::go_to_hub ) )
			copy_text( m_bottom_line, "Both go to the hub? What you did here is lost. Press it again to confirm" );
		else if( m_confirm >= 0 )
			copy_text( m_bottom_line, "Leave the run? Press it again to confirm" );
		else
			copy_text( m_bottom_line, m_picking ? paused_note : entry_note( focus( ) ) );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PauseScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void PauseScreen::clicked( ) {
		if( m_sources.m_actions.m_clicked )
			m_sources.m_actions.m_clicked( m_sources.m_actions.m_context );
	}

	// -- the focus --

	void PauseScreen::set_focus( std::int32_t focus ) {
		if( focus < 0 || focus > last_entry )
			return;

		// a greyed entry takes it too: the bottom line says why it can't act.
		if( !shows( static_cast< entry_t >( focus ) ) )
			return;

		// another entry drops the question.
		if( focus != m_focus )
			drop_question( );

		// Session settings may have ended a recorded partner's session since.
		read_session( );
		m_focus = focus;
		publish( );
	}

	void PauseScreen::move_focus( std::int32_t step ) {
		const auto count = static_cast< std::int32_t >( std::size( shown ) );
		const auto start = static_cast< std::int32_t >( shown_at( m_focus ) );

		// the next entry that shows.
		for( std::int32_t place = start + step; place >= 0 && place < count; place += step ) {
			const auto focus = static_cast< std::int32_t >( shown[ place ] );
			set_focus( focus );

			if( m_focus == focus )
				return;
		}
	}

	// -- buttons and keys --

	void PauseScreen::entry_pressed( std::int32_t entry ) {
		if( entry >= 0 && entry <= last_entry )
			activate( static_cast< entry_t >( entry ) );
	}

	void PauseScreen::mode_pressed( std::int32_t mode ) {
		switch_mode( mode == 0 ? run_mode_t::run : run_mode_t::practice );
	}

	void PauseScreen::key( std::int32_t key, bool shift ) {
		if( !picking( ) ) {
			entry_key( key );
			return;
		}

		// the panel's keys first, as the CM browser passes them.
		if( !m_panel.key( key, shift ) )
			picker_key( key );
	}

	void PauseScreen::entry_key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move_focus( -1 );
			break;
		case ui_key::down:
			move_focus( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			activate( static_cast< entry_t >( m_focus ) );
			break;
		case ui_key::escape:
			if( drop_question( ) )
				publish( );
			else
				activate( entry_t::resume );

			break;
		case ui_key::tab:
			switch_mode( m_mode == 0 ? run_mode_t::practice : run_mode_t::run );
			break;
		case ui_key::c:
			m_badge.open_check( );
			break;
		case ui_key::f1:
			activate( entry_t::settings );
			break;
		default:
			break;
		}
	}

	// -- the entries --

	void PauseScreen::activate( entry_t entry ) {
		const pause_actions_t& actions = m_sources.m_actions;
		void* const            context = actions.m_context;

		// leaving a going run, or for the hub, takes a second press.
		if( ask_first( entry ) )
			return;

		// a greyed entry only says why it can't act.
		if( !can_act( entry ) ) {
			set_focus( static_cast< std::int32_t >( entry ) );
			notice( entry_note( entry ) );

			return;
		}

		switch( entry ) {
		case entry_t::resume:
			close( );

			if( actions.m_resume )
				actions.m_resume( context );

			break;
		case entry_t::restart:
			restart( );
			break;
		case entry_t::select_chamber:
			select_chamber( );
			break;
		case entry_t::settings:
			set_focus( static_cast< std::int32_t >( entry ) );

			if( !actions.m_settings || !actions.m_settings( context ) )
				notice( "Settings isn't available yet" );

			break;
		case entry_t::exit_to_menu:
			close( );

			if( !actions.m_exit || !actions.m_exit( context ) )
				notice( "Couldn't leave the map" );

			break;
		case entry_t::quit:
			if( actions.m_quit )
				actions.m_quit( context );

			break;
		case entry_t::hud_layout:
			set_focus( static_cast< std::int32_t >( entry ) );

			if( !actions.m_hud_layout || !actions.m_hud_layout( context ) )
				notice( "The HUD layout editor isn't available" );

			break;
		case entry_t::session_settings:
			set_focus( static_cast< std::int32_t >( entry ) );

			if( !actions.m_session_settings || !actions.m_session_settings( context ) )
				notice( "Session settings aren't available" );

			break;
		case entry_t::swap_host:
			press_swap( );
			break;
		case entry_t::go_to_hub:
			close( );

			if( !actions.m_go_to_hub || !actions.m_go_to_hub( context ) )
				notice( "Couldn't go to the hub" );

			break;
		default:
			break;
		}
	}

	bool PauseScreen::shows( entry_t entry ) const noexcept {
		switch( entry ) {
		case entry_t::swap_host:
			return m_swap.m_shown;
		case entry_t::go_to_hub:
			return m_view.m_hub_shown;
		default:
			return true;
		}
	}

	bool PauseScreen::can_act( entry_t entry ) const noexcept {
		switch( entry ) {
		case entry_t::restart:
			return m_view.m_can_restart;
		case entry_t::select_chamber:
			return m_view.m_can_select;
		case entry_t::swap_host:
			return m_swap.m_shown && m_swap.m_can_act;
		case entry_t::go_to_hub:
			return m_view.m_hub_shown && m_view.m_hub_open;
		default:
			return true;
		}
	}

	const char* PauseScreen::entry_note( entry_t entry ) const noexcept {
		const char* note = paused_note;

		if( entry == entry_t::restart )
			note = m_view.m_restart_note;
		else if( entry == entry_t::select_chamber )
			note = m_view.m_select_note;
		else if( entry == entry_t::swap_host )
			note = m_swap.m_note;
		else if( entry == entry_t::go_to_hub )
			note = m_view.m_hub_open ? "You both leave for the hub" : "Finish the Calibration Course first";
		else if( entry == entry_t::session_settings )
			note = "Run options and in-play tools";

		// it can't act, and nobody said why.
		return note[ 0 ] ? note : unavailable_note;
	}

	void PauseScreen::restart( ) {
		close( );

		const pause_actions_t& actions = m_sources.m_actions;
		if( !actions.m_restart || !actions.m_restart( actions.m_context ) )
			notice( m_view.m_restart_run ? "The run couldn't restart" : "The chamber couldn't restart" );
	}

	void PauseScreen::select_chamber( ) {
		set_focus( static_cast< std::int32_t >( entry_t::select_chamber ) );

		if( !m_picker ) {
			open_picker( );
			return;
		}

		const pause_actions_t& actions = m_sources.m_actions;
		if( actions.m_open_picker( actions.m_context ) )
			return;

		char text[ 64 ];
		std::snprintf( text, sizeof( text ), "The %s couldn't open", m_picker );
		notice( text );
	}

	void PauseScreen::press_swap( ) {
		set_focus( static_cast< std::int32_t >( entry_t::swap_host ) );

		const pause_actions_t& actions = m_sources.m_actions;
		if( !actions.m_swap || !actions.m_swap( actions.m_context ) )
			notice( "The host swap couldn't go on" );

		// the entry says what comes next.
		if( read_swap( ) )
			publish( );
	}

	// -- "Leave the run?" and "Both go to the hub?" --

	bool PauseScreen::ask_first( entry_t entry ) {
		const pause_actions_t& actions  = m_sources.m_actions;
		const auto             index    = static_cast< std::int32_t >( entry );
		const bool             exits    = entry == entry_t::exit_to_menu || entry == entry_t::quit;
		const bool             restarts = entry == entry_t::restart && m_view.m_can_restart;
		const bool             to_hub   = entry == entry_t::go_to_hub && can_act( entry );

		// the second press, or nothing to lose: the entry acts.
		const bool loses = to_hub || ( ( exits || restarts ) && run_going( actions ) );
		if( !loses || m_confirm == index ) {
			drop_question( );
			return false;
		}

		// the first press asks.
		set_focus( index );
		m_confirm_switch = false;
		m_confirm        = index;
		publish( );

		return true;
	}

	bool PauseScreen::drop_question( ) {
		const bool asked = m_confirm >= 0 || m_confirm_switch;
		m_confirm        = -1;
		m_confirm_switch = false;

		return asked;
	}

	void PauseScreen::switch_mode( run_mode_t mode, bool ask ) {
		const pause_actions_t& actions = m_sources.m_actions;
		if( ( mode == run_mode_t::practice ) == ( m_mode != 0 ) || !actions.m_set_mode )
			return;

		// Run to Practice ends a going run: the first press asks, while the
		// setting asks for it.
		const bool confirms = m_confirm_setting == invalid_setting || m_sources.m_config->toggle( m_confirm_setting );
		const bool asks     = ask && confirms && mode == run_mode_t::practice;
		const bool ends_run = asks && run_going( actions );

		if( ends_run && !m_confirm_switch ) {
			m_confirm        = -1;
			m_confirm_switch = true;
			publish( );

			return;
		}

		if( drop_question( ) )
			publish( );

		actions.m_set_mode( actions.m_context, mode );
	}

	// -- events --

	void PauseScreen::mode_changed( const mode_changed_event_t& event ) {
		m_mode = event.m_mode == run_mode_t::run ? 0 : 1;
		m_panel.set_practice( event.m_mode == run_mode_t::practice );
		drop_question( );

		if( picking( ) )
			m_panel.select( m_picked );

		// what Restart and Select chamber do follows the mode; a closed menu reads it when it opens.
		if( m_open )
			read_session( );

		publish( );
	}

	// called only while the menu is open.
	void PauseScreen::frame( const frame_event_t& event ) {
		// the game's UI hiding (a second Esc or start press the engine took, gameui_hide from the
		// console), the map ending or the feature going off closes it.
		const pause_actions_t& actions = m_sources.m_actions;
		const bool             in_map  = event.m_state && map_started( event );
		const bool             paused  = !actions.m_paused || actions.m_paused( actions.m_context );

		if( !on( ) || !in_map || !paused ) {
			close( );
			return;
		}

		// the host swap's entry follows the partner's answer, and the page makes room for the panel.
		bool changed = read_swap( );
		changed      = read_panel( ) || changed;

		// the boards answering fill the chamber table's WR and gap columns, and the picked one's panel.
		if( picking( ) ) {
			if( m_panel.board_revision( ) != m_built_board_revision )
				show_chapter( m_chapter );

			changed = m_panel.update( ) || changed;
			m_panel.tick( event.m_frame_time );
		}

		if( changed )
			publish( );
	}

	bool PauseScreen::read_swap( ) {
		const pause_actions_t& actions = m_sources.m_actions;
		coop::swap_view_t      view{ };

		if( actions.m_swap_view )
			actions.m_swap_view( actions.m_context, view );

		// an entry that goes keeps its words while it fades out.
		if( !view.m_shown ) {
			view         = m_swap;
			view.m_shown = false;
		}

		if( std::memcmp( &view, &m_swap, sizeof( view ) ) == 0 )
			return false;

		m_swap = view;

		// an entry that goes gives the focus back to Resume.
		if( m_focus == static_cast< std::int32_t >( entry_t::swap_host ) && !m_swap.m_shown )
			m_focus = static_cast< std::int32_t >( entry_t::resume );

		return true;
	}

	bool PauseScreen::read_panel( ) {
		const pause_actions_t& actions = m_sources.m_actions;
		const bool             beside  = actions.m_panel_showing && actions.m_panel_showing( actions.m_context );

		if( beside == m_beside_panel )
			return false;

		m_beside_panel = beside;

		return true;
	}
}
