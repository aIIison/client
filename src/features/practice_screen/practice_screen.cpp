#include "practice_screen.h"

#include "display_format.h"
#include "screen_input.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::practice {
	namespace {
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( map_row_t, m_index ), 0 },
		    { "number", ui_value_t::text, offsetof( map_row_t, m_number ), sizeof( map_row_t::m_number ) },
		    { "name", ui_value_t::text, offsetof( map_row_t, m_name ), sizeof( map_row_t::m_name ) },
		    { "file", ui_value_t::text, offsetof( map_row_t, m_file ), sizeof( map_row_t::m_file ) },
		};

		const ui_field_t tab_fields[]{
		    { "index", ui_value_t::integer, offsetof( cm::chapter_tab_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( cm::chapter_tab_t, m_label ), sizeof( cm::chapter_tab_t::m_label ) },
		};
	}

	std::size_t build_rows( std::size_t chapter, map_row_t* rows, std::size_t capacity ) noexcept {
		const cm_map_t* maps = game_maps( );
		std::size_t     count{ };
		for( std::size_t index = 0; index < game_map_count && count < capacity; ++index ) {
			if( !cm::in_chapter( maps[ index ], chapter ) )
				continue;

			map_row_t& row = rows[ count++ ];
			row.m_index    = static_cast< std::int32_t >( index );
			display::format_chamber_number( count, row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, maps[ index ].m_name );
			copy_text( row.m_file, maps[ index ].m_file );
		}

		return count;
	}

	bool find_map( const char* map, std::size_t& chapter, std::int32_t& index ) noexcept {
		const cm_map_t* maps = game_maps( );
		for( std::size_t entry = 0; map && entry < game_map_count; ++entry ) {
			if( std::strcmp( maps[ entry ].m_file, map ) != 0 )
				continue;

			for( std::size_t candidate = 0; candidate < cm::chapter_count; ++candidate ) {
				if( cm::in_chapter( maps[ entry ], candidate ) ) {
					chapter = candidate;
					index   = static_cast< std::int32_t >( entry );
					return true;
				}
			}
		}

		return false;
	}

	const char* demo_text( recorded_partner::demo_state_t state, robot_t partner ) noexcept {
		switch( state ) {
		case recorded_partner::demo_state_t::downloading:
			return "Downloading";
		case recorded_partner::demo_state_t::ready:
			return "Ready";
		case recorded_partner::demo_state_t::no_demo:
			return partner == robot_t::blue ? "No demo of the blue robot" : "No demo of the orange robot";
		case recorded_partner::demo_state_t::failed:
			return "Couldn't be downloaded";
		default:
			return "Waiting for the board";
		}
	}

	PracticeScreen::~PracticeScreen( ) {
		remove( );
	}

	bool PracticeScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		cm::build_tabs( m_tabs );
		m_single_player_count = 0;
		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;
		m_coop_count = cm::chapter_count - m_single_player_count;

		if( Config* config = m_sources.m_config ) {
			m_last_map = config->find( last_map_setting );
			if( m_last_map == invalid_setting )
				m_last_map = config->add( { last_map_setting, "client", "Menu", "Last practice map", "The map the Practice screen started last; it opens there.",
				                            setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			m_challenge_setting = config->find( challenge_setting );
			if( m_challenge_setting == invalid_setting )
				m_challenge_setting = config->add( { challenge_setting, "client", "Menu", "Practice in challenge mode",
				                                     "The Practice screen's Challenge mode switch: maps start in challenge mode while it is on.", setting_type_t::toggle, 0.0,
				                                     0.0, 0.0, nullptr } );
			m_challenge            = m_challenge_setting != invalid_setting && config->toggle( m_challenge_setting );
			m_with_partner_setting = config->find( with_partner_setting );
			if( m_with_partner_setting == invalid_setting )
				m_with_partner_setting = config->add( { with_partner_setting, "client", "Menu", "Practice with a recorded partner",
				                                        "The Practice screen's start choice: coop maps start with a recorded partner while on.", setting_type_t::toggle, 0.0, 0.0,
				                                        1.0, nullptr } );
			m_prefer_partner = m_with_partner_setting != invalid_setting && config->toggle( m_with_partner_setting );
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) && text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		             text( "name", m_name, sizeof( m_name ) ) && text( "file", m_file, sizeof( m_file ) ) && text( "where", m_where, sizeof( m_where ) ) &&
		             ui.bind_integer( m_model, "chapter", &m_chapter_value ) && ui.bind_integer( m_model, "selected", &m_selected ) &&
		             ui.bind_integer( m_model, "partner", &m_partner ) && ui.bind_toggle( m_model, "challenge", &m_challenge ) &&
		             text( "partner_runners", m_partner_run.m_runners, sizeof( m_partner_run.m_runners ) ) &&
		             text( "partner_time", m_partner_time, sizeof( m_partner_time ) ) && text( "partner_demo", m_partner_demo, sizeof( m_partner_demo ) ) &&
		             ui.bind_toggle( m_model, "player_orange", &m_player_orange ) && ui.bind_toggle( m_model, "partner_timed", &m_partner_timed ) &&
		             ui.bind_toggle( m_model, "partner_known", &m_partner_known ) &&
		             ui.bind_integer( m_model, "partner_state", &m_partner_state ) && ui.bind_integer( m_model, "with_partner", &m_with_partner ) &&
		             ui.bind_toggle( m_model, "partner_usable", &m_partner_usable ) && ui.bind_toggle( m_model, "partner_wait", &m_partner_wait ) &&
		             ui.bind_toggle( m_model, "partner_wait_offered", &m_wait_offered ) && ui.bind_toggle( m_model, "partner_skip", &m_partner_skip ) &&
		             ui.bind_toggle( m_model, "partner_skip_offered", &m_skip_offered ) &&
		             ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( map_row_t ), &m_row_count ) &&
		             ui.bind_list( m_model, "sp_chapters", tab_fields, 2, m_tabs.data( ), sizeof( cm::chapter_tab_t ), &m_single_player_count ) &&
		             ui.bind_list( m_model, "coop_chapters", tab_fields, 2, m_tabs.data( ) + m_single_player_count, sizeof( cm::chapter_tab_t ), &m_coop_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) && chapter >= 0 )
				static_cast< PracticeScreen* >( context )->select_chapter( static_cast< std::size_t >( chapter ) );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< PracticeScreen* >( context )->select_map( index );
		} );
		event( "start", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->start( );
		} );
		event( "edit_triggers", []( void* context, const char* const*, std::size_t ) {
			auto*                     screen  = static_cast< PracticeScreen* >( context );
			const practice_actions_t& actions = screen->m_sources.m_actions;
			if( screen->m_selected >= 0 && actions.m_edit_triggers && !actions.m_edit_triggers( actions.m_context, game_maps( )[ screen->m_selected ].m_file, screen->m_challenge ) &&
			    screen->m_sources.m_ui )
				screen->m_sources.m_ui->toast( "The chamber couldn't start", toast_t::info );
		} );
		event( "edit_viewsnaps", []( void* context, const char* const*, std::size_t ) {
			auto*                     screen  = static_cast< PracticeScreen* >( context );
			const practice_actions_t& actions = screen->m_sources.m_actions;
			if( screen->m_selected >= 0 && actions.m_edit_viewsnaps && !actions.m_edit_viewsnaps( actions.m_context, game_maps( )[ screen->m_selected ].m_file, screen->m_challenge ) &&
			    screen->m_sources.m_ui )
				screen->m_sources.m_ui->toast( "The chamber couldn't start", toast_t::info );
		} );
		event( "start_with", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t partner{ };
			if( argument_number( arguments, count, partner ) )
				static_cast< PracticeScreen* >( context )->set_start_partner( partner != 0 );
		} );
		event( "retry", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->retry_partner( );
		} );
		event( "robot", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t orange{ };
			if( argument_number( arguments, count, orange ) )
				static_cast< PracticeScreen* >( context )->set_player_robot( orange != 0 ? robot_t::orange : robot_t::blue );
		} );
		event( "toggle_wait", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< PracticeScreen* >( context );
			screen->set_partner_toggle( recorded_partner::wait_setting, !screen->m_partner_wait );
		} );
		event( "toggle_skip", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< PracticeScreen* >( context );
			screen->set_partner_toggle( recorded_partner::skip_setting, !screen->m_partner_skip );
		} );
		event( "toggle_challenge", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< PracticeScreen* >( context );
			screen->set_challenge( !screen->challenge( ) );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< PracticeScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void PracticeScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	bool PracticeScreen::open( ) {
		return open_at( nullptr );
	}

	bool PracticeScreen::open_at( const char* map ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// else the last map started here, so the screen opens where the player was.
		const char*  last = m_sources.m_config && m_last_map != invalid_setting ? m_sources.m_config->text( m_last_map ) : nullptr;
		std::size_t  chapter{ };
		std::int32_t index{ };
		if( ( map && find_map( map, chapter, index ) ) || ( last && find_map( last, chapter, index ) ) ) {
			m_chapter  = chapter;
			m_selected = index;
		}
		build( );
		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	bool PracticeScreen::open_after_leaving( const char* map ) {
		if( !m_installed || !m_sources.m_events )
			return false;

		copy_text( m_return_map, map ? map : "" );
		m_return_at_menu = false;
		m_return_left    = false;
		if( !m_returning ) {
			m_returning = true;
			m_sources.m_events->add_listener< frame_event_t >( &on_returning, this );
		}
		return true;
	}

	// the selected map, so the screen opens there again; saved as it
	// closes or starts a map, not on every key.
	void PracticeScreen::remember_map( ) {
		Config* config = m_sources.m_config;
		if( !config || m_last_map == invalid_setting || m_selected < 0 )
			return;

		const char* map  = game_maps( )[ m_selected ].m_file;
		const char* kept = config->text( m_last_map );
		if( kept && std::strcmp( kept, map ) == 0 )
			return;

		config->set_text( m_last_map, map );
		config->save( );
	}

	void PracticeScreen::close( ) {
		if( m_open )
			remember_map( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	// every start here is in practice, so the badge says so whatever the
	// mode is now; the setup's other reasons stay for its check.
	void PracticeScreen::set_badge( const run_mode::badge_t& badge ) {
		run_mode::badge_t shown = badge;
		shown.m_level           = run_mode::badge_level_t::practice;
		shown.m_text            = "Practice";
		shown.m_reasons |= 1u << static_cast< std::uint32_t >( run_mode::reason_t::practice );
		if( m_badge.set( shown ) )
			publish( );
	}

	// the chapter's rows, and the selection's card; the selection stays when
	// it is in the chapter, else the first map.
	void PracticeScreen::build( ) {
		m_chapter_value = static_cast< std::int32_t >( m_chapter );
		m_row_count     = build_rows( m_chapter, m_rows.data( ), m_rows.size( ) );
		cm::format_subtitle( m_chapter, nullptr, 0, m_subtitle, sizeof( m_subtitle ) );

		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		if( row == m_row_count ) {
			row        = 0;
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;
		}

		m_name[ 0 ] = m_file[ 0 ] = m_where[ 0 ] = '\0';
		if( m_selected >= 0 ) {
			const cm_map_t& map = game_maps( )[ m_selected ];
			copy_text( m_name, map.m_name );
			copy_text( m_file, map.m_file );
			std::snprintf( m_where, sizeof( m_where ), "Chamber %s \xC2\xB7 %s %u", m_rows[ row ].m_number, map.m_mode == cm_mode_t::coop ? "Coop course" : "Chapter",
			               static_cast< unsigned >( map.m_chapter ) );
		}
		m_backdrop.select( m_selected >= 0 ? game_maps( )[ m_selected ].m_file : nullptr );
		const practice_actions_t& actions = m_sources.m_actions;
		m_partner                         = m_selected >= 0 && game_maps( )[ m_selected ].m_mode == cm_mode_t::coop && actions.m_start_partner && actions.m_partner_offered &&
                            actions.m_partner_offered( actions.m_context )
		                                        ? 1
		                                        : 0;
		build_partner( );
		publish( );
	}

	// the partner's run on the selected map: who, how fast, and its demo.
	// kept while no partner is offered, so the card fades out unchanged.
	void PracticeScreen::build_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !actions.m_partner_run )
			return;

		m_partner_revision = actions.m_partner_revision ? actions.m_partner_revision( actions.m_context ) : 0;
		m_partner_run      = { robot_t::blue, recorded_partner::demo_state_t::unknown, no_time, {} };
		actions.m_partner_run( actions.m_context, game_maps( )[ m_selected ].m_file, m_partner_run );
		m_partner_known = m_partner_run.m_runners[ 0 ] != 0;
		if( !m_partner_known )
			copy_text( m_partner_run.m_runners, display::missing_text );
		display::format_time( m_partner_run.m_ticks, m_partner_time, sizeof( m_partner_time ) );
		copy_text( m_partner_demo, demo_text( m_partner_run.m_demo, m_partner_run.m_player == robot_t::orange ? robot_t::blue : robot_t::orange ) );
		m_player_orange         = m_partner_run.m_player == robot_t::orange;
		m_partner_timed         = m_partner_run.m_ticks != no_time;
		m_partner_state         = static_cast< std::int32_t >( m_partner_run.m_demo );
		m_partner_usable        = m_partner_run.m_demo != recorded_partner::demo_state_t::no_demo && m_partner_run.m_demo != recorded_partner::demo_state_t::failed;
		m_with_partner          = m_partner_usable && m_prefer_partner ? 1 : 0;
		const setting_id_t wait = m_sources.m_config ? m_sources.m_config->find( recorded_partner::wait_setting ) : invalid_setting;
		const setting_id_t skip = m_sources.m_config ? m_sources.m_config->find( recorded_partner::skip_setting ) : invalid_setting;
		m_wait_offered          = wait != invalid_setting;
		m_partner_wait          = m_wait_offered && m_sources.m_config->toggle( wait );
		m_skip_offered          = skip != invalid_setting;
		m_partner_skip          = m_skip_offered && m_sources.m_config->toggle( skip );
	}

	void PracticeScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PracticeScreen::select_chapter( std::size_t chapter ) {
		if( chapter >= cm::chapter_count || chapter == m_chapter )
			return;

		m_chapter = chapter;
		build( );
	}

	void PracticeScreen::select_map( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= game_map_count || index == m_selected )
			return;

		m_selected = index;
		build( );
	}

	bool PracticeScreen::start( ) {
		return m_partner != 0 && m_with_partner != 0 ? start_partner( ) : start_alone( );
	}

	bool PracticeScreen::start_alone( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 )
			return false;

		const char* map = game_maps( )[ m_selected ].m_file;
		if( !actions.m_start || !actions.m_start( actions.m_context, map, m_challenge ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The chamber couldn't start", toast_t::info );
			return false;
		}

		remember_map( );

		return true;
	}

	void PracticeScreen::set_challenge( bool challenge ) {
		if( challenge == m_challenge )
			return;
		m_challenge = challenge;
		if( m_sources.m_config && m_challenge_setting != invalid_setting ) {
			m_sources.m_config->set_toggle( m_challenge_setting, challenge );
			m_sources.m_config->save( );
		}
		publish( );
	}

	void PracticeScreen::set_player_robot( robot_t robot ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( !actions.m_set_player_robot || robot == robot_t::none )
			return;

		actions.m_set_player_robot( actions.m_context, robot );
		build_partner( );
		publish( );
	}

	bool PracticeScreen::start_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || m_selected < 0 )
			return false;

		const char* map = game_maps( )[ m_selected ].m_file;
		if( !actions.m_start_partner( actions.m_context, map ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The chamber couldn't start with a recorded partner", toast_t::info );
			return false;
		}

		remember_map( );
		return true;
	}

	bool PracticeScreen::start_map( const char* map, bool partner ) {
		std::size_t  chapter{ };
		std::int32_t index{ };
		if( !find_map( map, chapter, index ) )
			return false;

		m_chapter  = chapter;
		m_selected = index;
		build( );
		return partner ? start_partner( ) : start_alone( );
	}

	bool PracticeScreen::set_start_partner( bool partner ) {
		if( partner && !m_partner_usable ) {
			const bool failed = m_partner_state == static_cast< std::int32_t >( recorded_partner::demo_state_t::failed );
			if( m_sources.m_ui )
				m_sources.m_ui->toast( failed ? "The partner's demo couldn't be downloaded: Retry download tries again" : "This run has no demo of the partner's robot", toast_t::info );
			return false;
		}

		m_with_partner   = partner ? 1 : 0;
		m_prefer_partner = partner;
		if( m_sources.m_config && m_with_partner_setting != invalid_setting ) {
			m_sources.m_config->set_toggle( m_with_partner_setting, partner );
			m_sources.m_config->save( );
		}
		publish( );
		return true;
	}

	void PracticeScreen::set_partner_toggle( const char* name, bool on ) {
		Config* config = m_sources.m_config;
		if( !config || m_partner == 0 )
			return;
		const setting_id_t setting = config->find( name );
		if( setting == invalid_setting )
			return;
		config->set_toggle( setting, on );
		config->save( );
		build_partner( );
		publish( );
	}

	void PracticeScreen::retry_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !actions.m_retry_partner )
			return;

		actions.m_retry_partner( actions.m_context );
		build_partner( );
		publish( );
	}

	void PracticeScreen::key( std::int32_t key ) {
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		switch( key ) {
		case ui_key::up:
			if( row > 0 && row < m_row_count )
				select_map( m_rows[ row - 1 ].m_index );
			break;
		case ui_key::down:
			if( row + 1 < m_row_count )
				select_map( m_rows[ row + 1 ].m_index );
			break;
		case ui_key::left:
			if( m_chapter > 0 )
				select_chapter( m_chapter - 1 );
			break;
		case ui_key::right:
			select_chapter( m_chapter + 1 );
			break;
		case ui_key::enter:
			start( );
			break;
		case ui_key::tab:
			if( m_partner != 0 )
				set_start_partner( m_with_partner == 0 );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	// only while open: a map that runs or the switch going off closes it, a
	// quick run of selections shows its last map's picture once it settles,
	// and the partner's demo is shown as its download goes.
	void PracticeScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< PracticeScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			screen->close( );
			return;
		}

		const practice_actions_t& actions = screen->m_sources.m_actions;
		bool                      changed = screen->m_backdrop.tick( event.m_frame_time );
		if( screen->m_partner != 0 && actions.m_partner_revision && actions.m_partner_revision( actions.m_context ) != screen->m_partner_revision ) {
			screen->build_partner( );
			changed = true;
		}
		if( changed )
			screen->publish( );
	}

	// after open_after_leaving: a frame after the game reached its menu,
	// where the main menu opens on that first frame; a new map instead ends
	// the wait.
	void PracticeScreen::on_returning( void* context, const frame_event_t& event ) {
		auto*      screen        = static_cast< PracticeScreen* >( context );
		const bool in_map        = map_started( event );
		const bool at_menu       = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready         = at_menu && screen->m_return_at_menu;
		const bool new_map       = in_map && screen->m_return_left;
		screen->m_return_at_menu = at_menu;
		screen->m_return_left    = screen->m_return_left || !in_map;
		if( !ready && !new_map )
			return;

		screen->m_returning = false;
		screen->m_sources.m_events->remove_listener< frame_event_t >( &on_returning, context );
		if( ready )
			screen->open_at( screen->m_return_map );
	}
}
