#include "practice_screen.h"

#include "display_format.h"
#include "find_or_add.h"
#include "run/instant_restart.h"
#include "screen_input.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the Practice screen: its values and events, the chamber picked in it, and starting that chamber.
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

			// each map of the chapter, numbered from 1.
			map_row_t& row = rows[ count++ ];
			row.m_index    = static_cast< std::int32_t >( index );
			display::format_chamber_number( count, row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, maps[ index ].m_name );
			copy_text( row.m_file, maps[ index ].m_file );
		}

		return count;
	}

	bool find_map( const char* map, std::size_t& chapter, std::int32_t& index ) noexcept {
		if( !map )
			return false;

		const cm_map_t* maps = game_maps( );

		for( std::size_t entry = 0; entry < game_map_count; ++entry ) {
			if( std::strcmp( maps[ entry ].m_file, map ) != 0 )
				continue;

			// found it: which chapter is it in?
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

		// the chapter tabs: single player first, then the coop courses.
		m_sources = sources;
		cm::build_tabs( m_tabs );
		m_single_player_count = 0;

		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;

		m_coop_count = cm::chapter_count - m_single_player_count;

		if( m_sources.m_config )
			add_settings( *m_sources.m_config );

		m_takeover.install(
		    { m_sources.m_ui, m_sources.m_config, m_sources.m_actions.m_takeover, m_sources.m_actions.m_context } );

		m_restart_lead.follow( m_sources.m_config, instant_restart::lead_setting, restart_lead_row );

		// the document and the values it shows.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	void PracticeScreen::add_settings( Config& config ) {
		m_last_map = find_or_add( config,
		                          { last_map_setting, "client", "Menu", "Last practice map",
		                            "The map the Practice screen started last; it opens there.", setting_type_t::text,
		                            0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		m_challenge_setting = find_or_add(
		    config, { challenge_setting, "client", "Menu", "Practice in challenge mode",
		              "The Practice screen's Challenge mode switch: maps start in challenge mode while it is on.",
		              setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
		m_challenge = m_challenge_setting != invalid_setting && config.toggle( m_challenge_setting );

		m_with_partner_setting = find_or_add(
		    config, { with_partner_setting, "client", "Menu", "Practice with a recorded partner",
		              "The Practice screen's start choice: coop maps start with a recorded partner while on.",
		              setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
		m_prefer_partner = m_with_partner_setting != invalid_setting && config.toggle( m_with_partner_setting );
	}

	bool PracticeScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( m_backdrop.bind( ui, m_model ) );
		bind.also( m_takeover.bind( m_model ) );

		// the card of the selected map, and the switch.
		bind.value( "subtitle", m_subtitle );
		bind.value( "name", m_name );
		bind.value( "file", m_file );
		bind.value( "where", m_where );
		bind.value( "chapter", m_chapter_value );
		bind.value( "selected", m_selected );
		bind.value( "partner", m_partner );
		bind.value( "challenge", m_challenge );

		// its recorded partner.
		bind.value( "partner_runners", m_partner_run.m_runners );
		bind.value( "partner_time", m_partner_time );
		bind.value( "partner_demo", m_partner_demo );
		bind.value( "player_orange", m_player_orange );
		bind.value( "partner_timed", m_partner_timed );
		bind.value( "partner_known", m_partner_known );
		bind.value( "partner_state", m_partner_state );
		bind.value( "with_partner", m_with_partner );
		bind.value( "partner_usable", m_partner_usable );
		bind.value( "partner_exact", m_partner_exact );
		bind.value( "partner_timing_offered", m_timing_offered );

		// its restarts.
		bind.value( "instant_restart", m_instant_restart );
		bind_card_row( bind, "restart_leads", m_restart_lead.row( ) );

		// the chapter tabs and their maps.
		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );
		bind.list( "sp_chapters", tab_fields, m_tabs.data( ), m_single_player_count );
		bind.list( "coop_chapters", tab_fields, m_tabs.data( ) + m_single_player_count, m_coop_count );

		bind_events( bind );
		return bind.m_bound;
	}

	void PracticeScreen::bind_events( model_binder_t& bind ) {
		bind.event< &PracticeScreen::pick_chapter >( "chapter" );
		bind.event< &PracticeScreen::select_map >( "pick" );
		bind.event< &PracticeScreen::start >( "start" );
		bind.event< &PracticeScreen::edit_triggers >( "edit_triggers" );
		bind.event< &PracticeScreen::pick_start >( "start_with" );
		bind.event< &PracticeScreen::retry_partner >( "retry" );
		bind.event< &PracticeScreen::pick_robot >( "robot" );
		bind.event< &PracticeScreen::pick_timing >( "timing" );
		bind.event< &PracticeScreen::toggle_challenge >( "toggle_challenge" );
		bind.event< &PracticeScreen::toggle_instant_restart >( "toggle_instant_restart" );

		// the number fields', named as their template names them.
		bind.event< &PracticeScreen::type_number >( "set" );
		bind.event< &PracticeScreen::press_number >( "step" );
		bind.event< &PracticeScreen::slide_number >( "slide" );
		bind.event< &PracticeScreen::close >( "back" );
		bind.event< &PracticeScreen::key >( "key" );
	}

	// ---- what the document's buttons do ---------------------------------------------

	void PracticeScreen::pick_chapter( std::int32_t chapter ) {
		select_chapter( static_cast< std::size_t >( chapter ) );
	}

	void PracticeScreen::pick_start( std::int32_t partner ) {
		set_start_partner( partner != 0 );
	}

	void PracticeScreen::pick_robot( std::int32_t orange ) {
		set_player_robot( orange != 0 ? robot_t::orange : robot_t::blue );
	}

	void PracticeScreen::pick_timing( std::int32_t exact ) {
		set_partner_exact( exact != 0 );
	}

	void PracticeScreen::toggle_challenge( ) {
		set_challenge( !m_challenge );
	}

	void PracticeScreen::toggle_instant_restart( ) {
		set_instant_restart( !m_instant_restart );
	}

	NumberRow& PracticeScreen::number_row( std::int32_t row ) noexcept {
		return row == restart_lead_row ? m_restart_lead : m_takeover.lead_in( );
	}

	void PracticeScreen::type_number( std::int32_t row, const char* text ) {
		number_row( row ).type( text );
		publish( );
	}

	void PracticeScreen::press_number( std::int32_t row, control_steps_t steps ) {
		number_row( row ).press( steps );
		publish( );
	}

	void PracticeScreen::slide_number( std::int32_t row, float place ) {
		number_row( row ).slide( place );
		publish( );
	}

	void PracticeScreen::edit_triggers( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const cm_map_t*           map     = selected_map( );
		if( !map || !actions.m_edit_triggers )
			return;

		if( !actions.m_edit_triggers( actions.m_context, map->m_file, m_challenge ) )
			toast( "The chamber couldn't start" );
	}

	void PracticeScreen::toast( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// ---- opening and closing --------------------------------------------------------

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

		// the map asked for, else the last one started here, so the screen opens
		// where the player was.
		const bool   remembered = m_sources.m_config && m_last_map != invalid_setting;
		const char*  last       = remembered ? m_sources.m_config->text( m_last_map ) : nullptr;
		std::size_t  chapter{ };
		std::int32_t index{ };

		if( find_map( map, chapter, index ) || find_map( last, chapter, index ) ) {
			m_chapter  = chapter;
			m_selected = index;
		}

		build( );

		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                      member_callback< &PracticeScreen::on_frame >, this );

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
			m_sources.m_events->add_listener< frame_event_t >( member_callback< &PracticeScreen::on_returning >, this );
		}

		return true;
	}

	// the selected map, so the screen opens there again; saved as it
	// closes or starts a map, not on every key.
	void PracticeScreen::remember_map( ) {
		Config*         config = m_sources.m_config;
		const cm_map_t* map    = selected_map( );
		if( !config || m_last_map == invalid_setting || !map )
			return;

		const char* kept = config->text( m_last_map );
		if( kept && std::strcmp( kept, map->m_file ) == 0 )
			return;

		config->set_text( m_last_map, map->m_file );
	}

	void PracticeScreen::close( ) {
		if( m_open )
			remember_map( );

		if( m_open )
			m_takeover.look_away( );

		Ui* shown_in = m_installed && m_open ? m_sources.m_ui : nullptr;
		hide_screen( shown_in, m_sources.m_events, screen_id, member_callback< &PracticeScreen::on_frame >, this );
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

	// ---- the selected chamber -------------------------------------------------------

	const cm_map_t* PracticeScreen::selected_map( ) const noexcept {
		return m_selected >= 0 ? &game_maps( )[ m_selected ] : nullptr;
	}

	std::size_t PracticeScreen::selected_row( ) const noexcept {
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		return row;
	}

	// the chapter's rows, and the selection's card; the selection stays when
	// it is in the chapter, else the first map.
	void PracticeScreen::build( ) {
		m_chapter_value = static_cast< std::int32_t >( m_chapter );
		m_row_count     = build_rows( m_chapter, m_rows.data( ), m_rows.size( ) );
		cm::format_subtitle( m_chapter, nullptr, 0, m_subtitle, sizeof( m_subtitle ) );

		std::size_t row = selected_row( );
		if( row == m_row_count ) {
			row        = 0;
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;
		}

		read_restart( );

		// the card: the map's name, where it is and its picture.
		m_name[ 0 ]  = '\0';
		m_file[ 0 ]  = '\0';
		m_where[ 0 ] = '\0';

		const cm_map_t* map  = selected_map( );
		const bool      coop = map && map->m_mode == cm_mode_t::coop;

		if( map ) {
			copy_text( m_name, map->m_name );
			copy_text( m_file, map->m_file );
			std::snprintf( m_where, sizeof( m_where ), "Chamber %s \xC2\xB7 %s %u", m_rows[ row ].m_number,
			               coop ? "Coop course" : "Chapter", static_cast< unsigned >( map->m_chapter ) );
		}

		m_backdrop.select( map ? map->m_file : nullptr );

		// can it be played with a recorded partner?
		const practice_actions_t& actions = m_sources.m_actions;
		const bool                asked   = coop && actions.m_start_partner && actions.m_partner_offered;
		const bool                offered = asked && actions.m_partner_offered( actions.m_context );

		m_partner = offered ? 1 : 0;
		build_choices( );
		publish( );
	}

	// how the selected map is started: its recorded partner, and its takeover beside it.
	void PracticeScreen::build_choices( ) {
		build_partner( );

		const cm_map_t* map = selected_map( );
		m_takeover.show( map ? map->m_file : nullptr, m_challenge, m_partner != 0 && m_with_partner != 0 );
	}

	// the partner's run on the selected map: who, how fast, and its demo.
	// kept while no partner is offered, so the card fades out unchanged.
	void PracticeScreen::build_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !actions.m_partner_run )
			return;

		m_partner_revision = actions.m_partner_revision ? actions.m_partner_revision( actions.m_context ) : 0;

		// out of challenge mode there is no partner, and asking for its run would download its demo.
		if( !m_challenge ) {
			m_with_partner = 0;
			return;
		}

		// ask for the run.
		m_partner_run = { robot_t::blue, recorded_partner::demo_state_t::unknown, no_time, {} };
		actions.m_partner_run( actions.m_context, game_maps( )[ m_selected ].m_file, m_partner_run );

		// who plays it, and how fast.
		m_partner_known = m_partner_run.m_runners[ 0 ] != 0;
		if( !m_partner_known )
			copy_text( m_partner_run.m_runners, display::missing_text );

		m_partner_timed = m_partner_run.m_ticks != no_time;
		display::format_time( m_partner_run.m_ticks, m_partner_time, sizeof( m_partner_time ) );

		// which robot it plays, and how its demo is doing.
		const recorded_partner::demo_state_t demo = m_partner_run.m_demo;

		m_player_orange = m_partner_run.m_player == robot_t::orange;
		copy_text( m_partner_demo, demo_text( demo, m_player_orange ? robot_t::blue : robot_t::orange ) );
		m_partner_state = static_cast< std::int32_t >( demo );

		// it can be chosen unless its demo is missing or failed.
		m_partner_usable = demo != recorded_partner::demo_state_t::no_demo &&
		                   demo != recorded_partner::demo_state_t::failed;
		m_with_partner = m_partner_usable && m_prefer_partner ? 1 : 0;

		// the Partner timing setting, while the partner has it.
		const Config*      config = m_sources.m_config;
		const setting_id_t timing = config ? config->find( recorded_partner::timing_setting ) : invalid_setting;
		const char*        chosen = timing != invalid_setting ? config->text( timing ) : nullptr;

		m_timing_offered = timing != invalid_setting;
		m_partner_exact  = chosen && std::strcmp( chosen, "strict" ) == 0;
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

	// ---- starting it ----------------------------------------------------------------

	bool PracticeScreen::start( ) {
		const bool  take_over = m_takeover.chosen( );
		const char* problem   = take_over ? m_takeover.run( ).m_problem : nullptr;

		if( problem ) {
			toast( problem );
			return false;
		}

		const bool started = m_partner != 0 && m_with_partner != 0 ? start_partner( ) : start_alone( );

		// the level is on its way, and the run plays as it starts.
		if( started && take_over )
			m_takeover.start( );

		return started;
	}

	bool PracticeScreen::start_alone( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const cm_map_t*           map     = selected_map( );
		if( !map )
			return false;

		if( !actions.m_start || !actions.m_start( actions.m_context, map->m_file, m_challenge ) ) {
			toast( "The chamber couldn't start" );
			return false;
		}

		remember_map( );

		return true;
	}

	// ---- the card's choices ---------------------------------------------------------

	void PracticeScreen::set_challenge( bool challenge ) {
		if( challenge == m_challenge )
			return;

		m_challenge = challenge;

		// the choice stays for the next time.
		if( m_sources.m_config && m_challenge_setting != invalid_setting )
			m_sources.m_config->set_toggle( m_challenge_setting, challenge );

		build_choices( );
		publish( );
	}

	void PracticeScreen::set_player_robot( robot_t robot ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( !actions.m_set_player_robot || robot == robot_t::none )
			return;

		actions.m_set_player_robot( actions.m_context, robot );
		build_choices( );
		publish( );
	}

	bool PracticeScreen::start_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const cm_map_t*           map     = selected_map( );
		if( m_partner == 0 || !map )
			return false;

		if( !actions.m_start_partner( actions.m_context, map->m_file ) ) {
			toast( "The chamber couldn't start with a recorded partner" );
			return false;
		}

		// it started in challenge mode, whatever the switch said.
		set_challenge( true );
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
		// a partner plays in challenge mode only.
		if( partner && !m_challenge ) {
			toast( recorded_partner::needs_challenge_mode );
			return false;
		}

		// and only with a demo.
		if( partner && !m_partner_usable ) {
			const bool failed = m_partner_state ==
			                    static_cast< std::int32_t >( recorded_partner::demo_state_t::failed );

			toast( failed ? "The partner's demo couldn't be downloaded: Retry download tries again"
			              : "This run has no demo of the partner's robot" );
			return false;
		}

		// remember the choice.
		m_with_partner   = partner ? 1 : 0;
		m_prefer_partner = partner;

		if( m_sources.m_config && m_with_partner_setting != invalid_setting )
			m_sources.m_config->set_toggle( m_with_partner_setting, partner );

		build_choices( );
		publish( );
		return true;
	}

	void PracticeScreen::set_partner_exact( bool exact ) {
		Config* config = m_sources.m_config;
		if( !config || m_partner == 0 )
			return;

		const setting_id_t setting = config->find( recorded_partner::timing_setting );
		if( setting == invalid_setting )
			return;

		config->set_text( setting, exact ? "strict" : "adaptive" );
		build_choices( );
		publish( );
	}

	// the settings are added after the screen, so they are looked up as it shows them.
	void PracticeScreen::read_restart( ) {
		const Config*      config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( instant_restart::switch_setting ) : invalid_setting;

		m_instant_restart = setting != invalid_setting && config->toggle( setting );
		m_restart_lead.read( );
	}

	void PracticeScreen::set_instant_restart( bool on ) {
		Config*            config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( instant_restart::switch_setting ) : invalid_setting;
		if( setting == invalid_setting )
			return;

		config->set_toggle( setting, on );
		read_restart( );
		publish( );
	}

	void PracticeScreen::retry_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !m_challenge || !actions.m_retry_partner )
			return;

		actions.m_retry_partner( actions.m_context );
		build_choices( );
		publish( );
	}

	void PracticeScreen::key( std::int32_t key ) {
		if( m_takeover.key( key ) )
			return;

		const std::size_t row = selected_row( );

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
		case ui_key::numpad_enter:
			start( );
			break;
		case ui_key::tab:
			if( m_partner != 0 )
				set_start_partner( m_with_partner == 0 );

			break;
		case ui_key::c:
			toggle_challenge( );
			break;
		case ui_key::i:
			toggle_instant_restart( );
			break;
		case ui_key::p:
			if( m_partner != 0 && m_challenge )
				set_player_robot( m_player_orange ? robot_t::blue : robot_t::orange );

			break;
		case ui_key::e:
			if( m_challenge )
				set_partner_exact( !m_partner_exact );

			break;
		case ui_key::d:
			if( m_partner_run.m_demo == recorded_partner::demo_state_t::failed )
				retry_partner( );

			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	// ---- events ---------------------------------------------------------------------

	// only while open.
	void PracticeScreen::on_frame( const frame_event_t& event ) {
		// a map that runs or the switch going off closes it.
		if( !m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			close( );
			return;
		}

		// after a quick run of selections the last map's picture shows once it settles.
		bool changed = m_backdrop.tick( event.m_frame_time );

		// the partner's demo is shown as its download goes.
		const practice_actions_t& actions = m_sources.m_actions;
		const bool                watched = m_partner != 0 && actions.m_partner_revision;
		if( watched && actions.m_partner_revision( actions.m_context ) != m_partner_revision ) {
			build_choices( );
			changed = true;
		}

		changed = m_takeover.tick( ) || changed;

		if( changed )
			publish( );
	}

	// after open_after_leaving: opens a frame after the game reached its menu,
	// where the main menu opens on that first frame; a new map instead ends the wait.
	void PracticeScreen::on_returning( const frame_event_t& event ) {
		const bool in_map  = map_started( event );
		const bool at_menu = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready   = at_menu && m_return_at_menu;
		const bool new_map = in_map && m_return_left;

		m_return_at_menu = at_menu;
		m_return_left    = m_return_left || !in_map;

		if( !ready && !new_map )
			return;

		// the wait is over.
		m_returning = false;
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &PracticeScreen::on_returning >, this );

		if( ready )
			open_at( m_return_map );
	}
}
