#include "pause_screen.h"

#include "cm/cm_bind.h"
#include "cm_maps.h"
#include "demos_screen/demos_screen.h"
#include "screen_input.h"
#include "text.h"

#include <cstddef>
#include <cstring>

namespace p2sr::pause {
	namespace {
		// the entries as the menu shows them, top to bottom.
		constexpr entry_t shown[]{ entry_t::resume, entry_t::restart, entry_t::retry_meeting, entry_t::select_chamber, entry_t::swap_host, entry_t::settings,
		                           entry_t::session_settings, entry_t::hud_layout, entry_t::exit_to_menu, entry_t::quit };
		static_assert( sizeof( shown ) / sizeof( shown[ 0 ] ) == static_cast< std::size_t >( entry_t::count ), "every entry is shown once" );

		constexpr std::int32_t last_entry = static_cast< std::int32_t >( entry_t::count ) - 1;

		// an entry's place in the menu; the end for an unknown one.
		std::size_t shown_at( std::int32_t entry ) noexcept {
			std::size_t place{ };
			while( place < sizeof( shown ) / sizeof( shown[ 0 ] ) && static_cast< std::int32_t >( shown[ place ] ) != entry )
				++place;
			return place;
		}

		// what Select chamber's subtitle says for each session.
		const char* select_note( chamber_select_t select, bool challenge ) noexcept {
			switch( select ) {
			case chamber_select_t::single_player:
				return challenge ? "Another chamber, still in challenge mode" : "Another chamber, outside challenge mode";
			case chamber_select_t::coop_host:
				return "You both move there, no new invite";
			case chamber_select_t::coop_guest:
				return "The host picks the chamber";
			default:
				return "Not while a demo plays";
			}
		}

		// the session's chapters are the single player ones or the coop courses.
		cm_mode_t select_mode( chamber_select_t select ) noexcept {
			return select == chamber_select_t::coop_host ? cm_mode_t::coop : cm_mode_t::single_player;
		}
	}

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

	void build_view( const game_state_t& state, pause_view_t& view ) {
		view = { };
		copy_text( view.m_map, demos::map_display_name( state.m_map ) );
		const char* detail = state.m_demo_playback                    ? "Demo"
		                     : state.m_challenge_mode                 ? "Challenge mode"
		                     : state.m_coop_role != coop_role_t::none ? "Coop"
		                                                              : "Single player";
		copy_text( view.m_detail, detail );
		view.m_can_restart = state.m_map[ 0 ] && state.m_challenge_mode && !state.m_demo_playback && state.m_coop_role != coop_role_t::guest;
		copy_text( view.m_restart_note, view.m_can_restart ? "A new attempt, like the restart key" : "Only in a challenge mode chamber" );
		view.m_select     = chamber_select( state );
		view.m_can_select = state.m_map[ 0 ] && ( view.m_select == chamber_select_t::single_player || view.m_select == chamber_select_t::coop_host );
		copy_text( view.m_select_note, select_note( view.m_select, state.m_challenge_mode ) );
	}

	void apply_restart_plan( const game_state_t& state, const restart::reset_plan_t& plan, pause_view_t& view ) {
		using restart::reset_kind_t;
		view.m_restart_run = plan.m_kind == reset_kind_t::load_save || plan.m_kind == reset_kind_t::start_map || plan.m_kind == reset_kind_t::coop_map || plan.m_kind == reset_kind_t::host_run;
		if( state.m_demo_playback ) {
			view.m_can_restart = false;
			copy_text( view.m_restart_note, "Not while a demo plays" );
			return;
		}
		view.m_can_restart = plan.m_kind != reset_kind_t::unavailable;
		if( view.m_restart_run ) {
			copy_text( view.m_restart_note, "The whole run again from its start" );
			return;
		}
		if( view.m_can_restart ) {
			copy_text( view.m_restart_note, state.m_challenge_mode ? "A new attempt, like the restart key" : "The level again from its start" );
			return;
		}
		// the plan's reason is a console line: "[p2sr] restart: why".
		constexpr const char prefix[]{ "[p2sr] restart: " };
		const char*          why = plan.m_why ? plan.m_why : "";
		if( std::strncmp( why, prefix, sizeof( prefix ) - 1 ) == 0 )
			why += sizeof( prefix ) - 1;
		copy_text( view.m_restart_note, why );
		if( view.m_restart_note[ 0 ] >= 'a' && view.m_restart_note[ 0 ] <= 'z' )
			view.m_restart_note[ 0 ] = static_cast< char >( view.m_restart_note[ 0 ] - 'a' + 'A' );
	}

	void PauseScreen::clicked( ) {
		if( m_sources.m_actions.m_clicked )
			m_sources.m_actions.m_clicked( m_sources.m_actions.m_context );
	}

	PauseScreen::~PauseScreen( ) {
		remove( );
	}

	bool PauseScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		// the setting lives on with the config; a second install finds it.
		if( Config* config = m_sources.m_config ) {
			m_confirm_setting = config->find( confirm_setting );
			if( m_confirm_setting == invalid_setting )
				m_confirm_setting = config->add( { confirm_setting, "client", "Interface", "Confirm mode switches",
				                                   "Switching from Run to Practice while a run is going asks first. Off switches at once. Leaving a run "
				                                   "(Restart, Exit, Quit) always asks.",
				                                   setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr } );
		}
		if( m_sources.m_events )
			m_sources.m_events->add_listener< mode_changed_event_t >( &on_mode_changed, this );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_integer( m_model, "focus", &m_focus ) && ui.bind_integer( m_model, "mode", &m_mode ) && ui.bind_integer( m_model, "confirm", &m_confirm ) &&
		             ui.bind_toggle( m_model, "confirm_switch", &m_confirm_switch ) && ui.bind_toggle( m_model, "retry_shown", &m_retry_shown ) && m_badge.bind( ui, m_model ) &&
		             ( !m_sources.m_invite_card || m_sources.m_invite_card->bind( ui, m_model ) ) && ui.bind_text( m_model, "map", m_view.m_map, sizeof( m_view.m_map ) ) &&
		             ui.bind_text( m_model, "detail", m_view.m_detail, sizeof( m_view.m_detail ) ) && ui.bind_toggle( m_model, "can_restart", &m_view.m_can_restart ) &&
		             ui.bind_toggle( m_model, "restart_run", &m_view.m_restart_run ) &&
		             ui.bind_text( m_model, "restart_note", m_view.m_restart_note, sizeof( m_view.m_restart_note ) ) &&
		             ui.bind_toggle( m_model, "can_select", &m_view.m_can_select ) && ui.bind_text( m_model, "select_note", m_view.m_select_note, sizeof( m_view.m_select_note ) ) &&
		             ui.bind_toggle( m_model, "picking", &m_picking ) && ui.bind_integer( m_model, "chapter", &m_chapter ) && ui.bind_integer( m_model, "picked", &m_picked ) &&
		             ui.bind_text( m_model, "chapter_title", m_chapter_title, sizeof( m_chapter_title ) ) &&
		             ui.bind_toggle( m_model, "swap_shown", &m_swap.m_shown ) && ui.bind_toggle( m_model, "swap_can_act", &m_swap.m_can_act ) &&
		             ui.bind_toggle( m_model, "swap_waiting", &m_swap.m_waiting ) &&
		             ui.bind_text( m_model, "swap_title", m_swap.m_title, sizeof( m_swap.m_title ) ) &&
		             ui.bind_text( m_model, "swap_note", m_swap.m_note, sizeof( m_swap.m_note ) ) &&
		             ui.bind_list( m_model, "chapters", cm::chapter_tab_fields, cm::field_count( cm::chapter_tab_fields ), m_tabs.data( ), sizeof( cm::chapter_tab_t ), &m_tab_count ) &&
		             ui.bind_list( m_model, "chambers", cm::chamber_row_fields, cm::field_count( cm::chamber_row_fields ), m_rows.data( ), sizeof( cm::chamber_row_t ), &m_row_count );

		// the picked chamber's panel, the CM browser's (#491).
		cm::ChamberPanel::sources_t panel{ };
		panel.m_ui       = &ui;
		panel.m_store    = m_sources.m_store;
		panel.m_config   = m_sources.m_config;
		panel.m_attempts = m_sources.m_attempts;
		panel.m_actions  = m_sources.m_chamber_actions;
		bound            = bound && m_panel.bind( panel, m_model );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		// a click anywhere on the menu (its body's), after the element's own.
		event( "clicked", []( void* context, const char* const*, std::size_t ) {
			static_cast< PauseScreen* >( context )->clicked( );
		} );
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) )
				static_cast< PauseScreen* >( context )->show_chapter( chapter );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< PauseScreen* >( context )->pick_chamber( index );
		} );
		event( "load", []( void* context, const char* const*, std::size_t ) {
			static_cast< PauseScreen* >( context )->load_chamber( );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< PauseScreen* >( context )->close_picker( );
		} );
		event( "focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) )
				static_cast< PauseScreen* >( context )->set_focus( entry );
		} );
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) && entry >= 0 && entry < static_cast< std::int32_t >( entry_t::count ) )
				static_cast< PauseScreen* >( context )->activate( static_cast< entry_t >( entry ) );
		} );
		event( "mode", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t mode{ };
			if( argument_number( arguments, count, mode ) )
				static_cast< PauseScreen* >( context )->switch_mode( mode == 0 ? run_mode_t::run : run_mode_t::practice );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< PauseScreen* >( context )->key( key, shift != 0 );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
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

	bool PauseScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		if( m_sources.m_state ) {
			build_view( *m_sources.m_state, m_view );
			if( m_sources.m_actions.m_restart_plan )
				apply_restart_plan( *m_sources.m_state, m_sources.m_actions.m_restart_plan( m_sources.m_actions.m_context ), m_view );
		} else
			m_view = { };
		// without the store or the client's load there is nothing to pick from.
		if( m_view.m_can_select && ( !m_sources.m_store || !m_sources.m_actions.m_load_chamber ) ) {
			m_view.m_can_select = false;
			copy_text( m_view.m_select_note, "Not available here" );
		}
		// a session started from the Practice screen picks its next chamber there.
		const pause_actions_t& actions = m_sources.m_actions;
		m_to_practice                  = m_view.m_can_select && actions.m_back_to_practice && actions.m_practice_session && actions.m_practice_session( actions.m_context );
		if( m_to_practice )
			copy_text( m_view.m_select_note, "Back to the Practice screen" );
		read_swap( );
		read_retry( );
		m_focus          = static_cast< std::int32_t >( entry_t::resume );
		m_picking        = false;
		m_confirm        = -1;
		m_confirm_switch = false;
		publish( );
		if( m_open )
			return true;

		// the game resuming or the map ending closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void PauseScreen::close( ) {
		m_panel.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	void PauseScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void PauseScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PauseScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// Restart, Select chamber and the swap's entry can't be focused where
	// they can't act.
	void PauseScreen::set_focus( std::int32_t focus ) {
		const bool off = ( focus == static_cast< std::int32_t >( entry_t::restart ) && !m_view.m_can_restart ) ||
		                 ( focus == static_cast< std::int32_t >( entry_t::select_chamber ) && !m_view.m_can_select ) ||
		                 ( focus == static_cast< std::int32_t >( entry_t::swap_host ) && !m_swap.m_can_act ) ||
		                 ( focus == static_cast< std::int32_t >( entry_t::retry_meeting ) && !m_retry_shown );
		if( focus < 0 || focus > last_entry || off )
			return;

		// another entry drops the question.
		if( focus != m_focus )
			drop_question( );
		m_focus = focus;
		publish( );
	}

	void PauseScreen::move_focus( std::int32_t step ) {
		const auto count = static_cast< std::int32_t >( sizeof( shown ) / sizeof( shown[ 0 ] ) );
		for( std::int32_t place = static_cast< std::int32_t >( shown_at( m_focus ) ) + step; place >= 0 && place < count; place += step ) {
			const auto focus = static_cast< std::int32_t >( shown[ place ] );
			set_focus( focus );
			if( m_focus == focus )
				return;
		}
	}

	// the list opens on the chamber the player is in, or the session's
	// first chapter outside one.
	void PauseScreen::open_picker( ) {
		const cm_mode_t mode = select_mode( m_view.m_select );
		cm::build_tabs( m_tabs );
		m_tab_count = 0;
		for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
			if( cm_chapters[ chapter ].m_mode == mode )
				m_tabs[ m_tab_count++ ] = m_tabs[ chapter ];
		}

		const char* map = m_sources.m_state ? m_sources.m_state->m_map : "";
		const bool  in  = chamber_fits( m_view.m_select, map );
		m_picked        = in ? cm::map_index( map ) : -1;
		m_picking       = true;
		m_panel.read_settings( );
		show_chapter( in ? static_cast< std::int32_t >( cm::chapter_of( map ) ) : m_tabs[ 0 ].m_index );
	}

	void PauseScreen::close_picker( ) {
		if( !m_picking )
			return;

		m_panel.close( );
		m_picking = false;
		m_focus   = static_cast< std::int32_t >( entry_t::select_chamber );
		publish( );
	}

	// only the session's chapters; the pick stays when the chapter holds it,
	// else it moves to the chapter's first chamber.
	bool PauseScreen::show_chapter( std::int32_t chapter ) {
		bool known{ };
		for( std::size_t tab = 0; tab < m_tab_count; ++tab )
			known = known || m_tabs[ tab ].m_index == chapter;
		if( !picking( ) || !known || !m_sources.m_store )
			return false;

		const auto index       = static_cast< std::size_t >( chapter );
		m_chapter              = chapter;
		m_row_count            = cm::build_rows( *m_sources.m_store, index, "", m_panel.board( ), m_rows.data( ), m_rows.size( ) );
		m_built_board_revision = m_panel.board_revision( );
		cm::format_subtitle( index, "", m_row_count, m_chapter_title, sizeof( m_chapter_title ) );
		bool kept{ };
		for( std::size_t row = 0; row < m_row_count; ++row )
			kept = kept || m_rows[ row ].m_index == m_picked;
		if( !kept )
			m_picked = m_row_count ? m_rows[ 0 ].m_index : -1;
		m_panel.select( m_picked );
		publish( );

		return true;
	}

	bool PauseScreen::pick_chamber( std::int32_t index ) {
		for( std::size_t row = 0; picking( ) && row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index == index ) {
				m_picked = index;
				m_panel.select( index );
				publish( );
				return true;
			}
		}

		return false;
	}

	void PauseScreen::step_chamber( std::int32_t step ) {
		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index != m_picked )
				continue;

			const auto next = static_cast< std::int32_t >( row ) + step;
			if( next >= 0 && next < static_cast< std::int32_t >( m_row_count ) )
				pick_chamber( m_rows[ next ].m_index );
			return;
		}
	}

	void PauseScreen::step_chapter( std::int32_t step ) {
		for( std::size_t tab = 0; tab < m_tab_count; ++tab ) {
			if( m_tabs[ tab ].m_index != m_chapter )
				continue;

			const auto next = static_cast< std::int32_t >( tab ) + step;
			if( next >= 0 && next < static_cast< std::int32_t >( m_tab_count ) )
				show_chapter( m_tabs[ next ].m_index );
			return;
		}
	}

	// the menu closes first, as for Restart: the client resumes and loads.
	void PauseScreen::load_chamber( ) {
		if( !picking( ) || m_picked < 0 || m_picked >= static_cast< std::int32_t >( cm_map_count ) )
			return;

		const char* map = cm_maps[ m_picked ].m_file;
		if( !m_view.m_can_select || !chamber_fits( m_view.m_select, map ) ) {
			notice( "That chamber can't load in this session" );
			return;
		}
		close( );
		const pause_actions_t& actions = m_sources.m_actions;
		if( !actions.m_load_chamber || !actions.m_load_chamber( actions.m_context, map ) )
			notice( "The chamber couldn't load" );
	}

	void PauseScreen::key( std::int32_t key, bool shift ) {
		if( picking( ) ) {
			// the panel's keys first, as the CM browser passes them (#876, #893).
			if( m_panel.key( key, shift ) )
				return;

			switch( key ) {
			case ui_key::up:
				step_chamber( -1 );
				break;
			case ui_key::down:
				step_chamber( 1 );
				break;
			case ui_key::left:
				step_chapter( -1 );
				break;
			case ui_key::right:
				step_chapter( 1 );
				break;
			case ui_key::enter:
			case ui_key::numpad_enter:
				load_chamber( );
				break;
			case ui_key::escape:
				close_picker( );
				break;
			default:
				break;
			}
			return;
		}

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
			if( g_badge_click.m_open )
				g_badge_click.m_open( g_badge_click.m_context );
			break;
		case ui_key::f1:
			activate( entry_t::settings );
			break;
		default:
			break;
		}
	}

	void PauseScreen::activate( entry_t entry ) {
		const pause_actions_t& actions = m_sources.m_actions;
		void* const            context = actions.m_context;
		if( ask_first( entry ) )
			return;

		switch( entry ) {
		case entry_t::resume:
			close( );
			if( actions.m_resume )
				actions.m_resume( context );
			break;
		case entry_t::restart:
			if( !m_view.m_can_restart ) {
				notice( m_view.m_restart_note );
				break;
			}
			close( );
			if( !actions.m_restart || !actions.m_restart( context ) )
				notice( m_view.m_restart_run ? "The run couldn't restart" : "The chamber couldn't restart" );
			break;
		case entry_t::retry_meeting:
			if( !m_retry_shown )
				break;
			close( );
			if( !actions.m_retry_meeting || !actions.m_retry_meeting( context ) )
				notice( "Couldn't go back to the last meeting point" );
			break;
		case entry_t::select_chamber:
			if( !m_view.m_can_select ) {
				notice( m_view.m_select_note );
				break;
			}
			if( m_to_practice ) {
				close( );
				if( !actions.m_back_to_practice( context ) )
					notice( "The Practice screen couldn't open" );
				break;
			}
			set_focus( static_cast< std::int32_t >( entry ) );
			open_picker( );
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
			if( !m_swap.m_can_act ) {
				if( m_swap.m_shown )
					notice( m_swap.m_note );
				break;
			}
			set_focus( static_cast< std::int32_t >( entry ) );
			if( !actions.m_swap || !actions.m_swap( context ) )
				notice( "The host swap couldn't go on" );
			if( read_swap( ) )
				publish( );
			break;
		default:
			break;
		}
	}

	bool PauseScreen::ask_first( entry_t entry ) {
		const pause_actions_t& actions = m_sources.m_actions;
		const bool             leaves  = entry == entry_t::exit_to_menu || entry == entry_t::quit || ( entry == entry_t::restart && m_view.m_can_restart );
		const auto             index   = static_cast< std::int32_t >( entry );
		if( !leaves || m_confirm == index || !actions.m_run_going || !actions.m_run_going( actions.m_context ) ) {
			drop_question( );
			return false;
		}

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
		// setting asks for it (#1219).
		const bool confirms = m_confirm_setting == invalid_setting || m_sources.m_config->toggle( m_confirm_setting );
		const bool going    = ask && confirms && mode == run_mode_t::practice && actions.m_run_going && actions.m_run_going( actions.m_context );
		if( going && !m_confirm_switch ) {
			m_confirm        = -1;
			m_confirm_switch = true;
			publish( );
			return;
		}
		if( drop_question( ) )
			publish( );
		actions.m_set_mode( actions.m_context, mode );
	}

	void PauseScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen             = static_cast< PauseScreen* >( context );
		screen->m_mode           = event.m_mode == run_mode_t::run ? 0 : 1;
		screen->m_confirm_switch = false;
		screen->m_panel.set_practice( event.m_mode == run_mode_t::practice );
		screen->read_retry( );
		if( screen->picking( ) )
			screen->m_panel.select( screen->m_picked );
		screen->publish( );
	}

	// only while open: the game's UI hiding (a second Esc or start press the
	// engine took, gameui_hide from the console), the map ending or the
	// switch going off closes it.
	void PauseScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*                  screen  = static_cast< PauseScreen* >( context );
		const pause_actions_t& actions = screen->m_sources.m_actions;
		const bool             in_map  = event.m_state && event.m_state->m_map[ 0 ] != '\0' && !event.m_state->m_loading;
		const bool             paused  = !actions.m_paused || actions.m_paused( actions.m_context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || !in_map || !paused ) {
			screen->close( );
			return;
		}

		// the boards answering fill the picked chamber's panel; the host
		// swap's entry follows the partner's answer.
		const bool swap = screen->read_swap( );
		if( screen->picking( ) && screen->m_panel.board_revision( ) != screen->m_built_board_revision )
			screen->show_chapter( screen->m_chapter );  // the table's WR and gap columns
		const bool changed = screen->picking( ) && screen->m_panel.update( );
		if( screen->picking( ) )
			screen->m_panel.tick( event.m_frame_time );
		if( changed || swap )
			screen->publish( );
	}

	void PauseScreen::read_retry( ) {
		const pause_actions_t& actions = m_sources.m_actions;
		m_retry_shown                  = m_mode == 1 && actions.m_partner_session && actions.m_partner_session( actions.m_context );
		if( m_focus == static_cast< std::int32_t >( entry_t::retry_meeting ) && !m_retry_shown )
			m_focus = static_cast< std::int32_t >( entry_t::resume );
	}

	bool PauseScreen::read_swap( ) {
		const pause_actions_t& actions = m_sources.m_actions;
		coop::swap_view_t      view{ };
		if( actions.m_swap_view )
			actions.m_swap_view( actions.m_context, view );
		if( std::memcmp( &view, &m_swap, sizeof( view ) ) == 0 )
			return false;

		m_swap = view;
		// an entry that can't act any more gives the focus back to Resume.
		if( m_focus == static_cast< std::int32_t >( entry_t::swap_host ) && !m_swap.m_can_act )
			m_focus = static_cast< std::int32_t >( entry_t::resume );
		return true;
	}
}
