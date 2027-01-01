#include "practice_screen.h"

#include "display_format.h"
#include "find_or_add.h"
#include "menus/menu_screen.h"
#include "run/instant_restart.h"
#include "screen_input.h"
#include "text.h"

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

		// is there something to practise in a map? not in the coop hubs, nor in Tube Ride and Long Fall.
		bool practised( const char* file ) noexcept {
			return !coop_hub( file ) && std::strcmp( file, "sp_a2_bts6" ) != 0 && std::strcmp( file, "sp_a3_00" ) != 0;
		}

		bool listed( const cm_map_t& map, std::size_t chapter ) noexcept {
			return cm::in_chapter( map, chapter ) && practised( map.m_file );
		}
	}

	std::size_t build_rows( std::size_t first, std::size_t end, const char* search, map_row_t* rows,
	                        std::size_t capacity ) noexcept {
		const cm_map_t* maps = game_maps( );
		std::size_t     count{ };

		for( std::size_t chapter = first; chapter < end; ++chapter ) {
			std::size_t number{ };

			for( std::size_t index = 0; index < game_map_count && count < capacity; ++index ) {
				if( !listed( maps[ index ], chapter ) )
					continue;

				// its place in the chapter, whatever the search leaves out.
				++number;

				if( !contains_without_case( maps[ index ].m_name, search ) )
					continue;

				map_row_t& row = rows[ count++ ];
				row.m_index    = static_cast< std::int32_t >( index );
				display::format_chamber_number( number, row.m_number, sizeof( row.m_number ) );
				copy_text( row.m_name, maps[ index ].m_name );
				copy_text( row.m_file, maps[ index ].m_file );
			}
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
				if( listed( maps[ entry ], candidate ) ) {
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

	namespace {
		constexpr std::size_t count_single_player( ) noexcept {
			std::size_t count = 0;

			for( const cm_chapter_t& chapter : cm_chapters )
				count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;

			return count;
		}

		// the first tabs; the coop courses follow.
		constexpr std::size_t single_player_chapters{ count_single_player( ) };

		// why the partner can't be chosen; null when it can. the WR's joins once its demo is there.
		const char* partner_problem( const partner_run_t& run ) noexcept {
			if( run.m_problem )
				return run.m_problem;

			switch( run.m_demo ) {
			case recorded_partner::demo_state_t::no_demo:
				return "This run has no demo of the partner's robot";
			case recorded_partner::demo_state_t::failed:
				return "The partner's demo couldn't be downloaded: Retry download tries again";
			default:
				return nullptr;
			}
		}
	}

	PracticeScreen::PracticeScreen( ) : Screen{ screen_id } {
		needs< menu::MenuScreen >( );
	}

	PracticeScreen::~PracticeScreen( ) {
		remove( );
	}

	bool PracticeScreen::install( const sources_t& sources ) {
		remove( );

		m_sources = sources;
		cm::build_tabs( m_tabs );
		offer_chapters( true, true );

		if( m_sources.m_config )
			add_settings( *m_sources.m_config );

		read_choices( );

		m_takeover.install(
		    { &ui( ), m_sources.m_config, m_sources.m_actions.m_takeover, m_sources.m_actions.m_context } );

		m_restart_lead.follow( m_sources.m_config, instant_restart::lead_setting, restart_lead_row );

		Screen::install( );
		return installed( );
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

		m_with_partner_setting = find_or_add(
		    config, { with_partner_setting, "client", "Menu", "Practice with a recorded partner",
		              "The Practice screen's start choice: coop maps start with a recorded partner while on.",
		              setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );
	}

	void PracticeScreen::bind_values( model_binder_t& bind ) {
		bind_badge( bind );
		bind.also( m_backdrop.bind( ui( ), model( ) ) );
		bind.also( m_takeover.bind( model( ) ) );

		// the list's head and its search.
		bind.value( "subtitle", m_subtitle );
		bind.value( "search", m_search );

		// the card of the selected map, and the switch.
		bind.value( "name", m_name );
		bind.value( "chapter", m_chapter_value );
		bind.value( "selected", m_selected );
		bind.value( "coop", m_coop );
		bind.value( "partner", m_partner );
		bind.value( "challenge", m_challenge );
		bind.value( "over_map", m_over_map );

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
		bind.value( "partner_shown", m_partner_shown );
		bind.value( "partner_goes_on", m_partner_goes_on );
		bind.value( "download_offered", m_download_offered );
		bind.value( "download_label", m_download_label );
		bind.value( "partner_exact", m_partner_exact );
		bind.value( "partner_timing_offered", m_timing_offered );

		// its restarts.
		bind_card_row( bind, "restart_leads", m_restart_lead.row( ) );

		// the chapter tabs, and the maps of one or of a search.
		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );
		bind.list( "sp_chapters", tab_fields, m_tabs.data( ), m_single_player_count );
		bind.list( "coop_chapters", tab_fields, m_tabs.data( ) + single_player_chapters, m_coop_count );

		bind_events( bind );
	}

	void PracticeScreen::bind_events( model_binder_t& bind ) {
		bind.event< &PracticeScreen::pick_chapter >( "chapter" );
		bind.event< &PracticeScreen::select_map >( "pick" );
		bind.event< &PracticeScreen::search >( "search" );
		bind.event< &PracticeScreen::focus_search >( "searching" );
		bind.event< &PracticeScreen::start >( "start" );
		bind.event< &PracticeScreen::edit_triggers >( "edit_triggers" );
		bind.event< &PracticeScreen::pick_start >( "start_with" );
		bind.event< &PracticeScreen::download_partner >( "download" );
		bind.event< &PracticeScreen::pick_robot >( "robot" );
		bind.event< &PracticeScreen::pick_timing >( "timing" );
		bind.event< &PracticeScreen::toggle_challenge >( "toggle_challenge" );

		// the number fields', named as their template names them.
		bind.event< &PracticeScreen::type_number >( "set" );
		bind.event< &PracticeScreen::press_number >( "step" );
		bind.event< &PracticeScreen::slide_number >( "slide" );
		bind.event< &PracticeScreen::close >( "back" );
		bind.event< &PracticeScreen::key >( "key" );
	}

	// -- what the document's buttons do --

	void PracticeScreen::focus_search( bool focused ) {
		m_searching = focused;
	}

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

	NumberRow& PracticeScreen::number_row( std::int32_t row ) noexcept {
		return row == restart_lead_row ? m_restart_lead : m_takeover.lead_in( );
	}

	void PracticeScreen::type_number( std::int32_t row, const char* text ) {
		if( row == TakeoverTimeline::row_id ) {
			m_takeover.type_point( text );
			return;
		}

		number_row( row ).type( text );
		m_takeover.refresh( );
	}

	void PracticeScreen::press_number( std::int32_t row, control_steps_t steps ) {
		if( row == TakeoverTimeline::row_id ) {
			m_takeover.press_point( steps );
			return;
		}

		number_row( row ).press( steps );
		m_takeover.refresh( );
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

		keep_choices( );

		if( !actions.m_edit_triggers( actions.m_context, map->m_file, m_challenge ) )
			toast( "The chamber couldn't start" );
	}

	void PracticeScreen::toast( const char* text ) {
		ui( ).toast( text, toast_t::info );
	}

	// -- opening and closing --

	void PracticeScreen::remove( ) {
		Screen::remove( );
		m_sources = { };
	}

	bool PracticeScreen::open( ) {
		return open_at( nullptr );
	}

	bool PracticeScreen::open_at( const char* map ) {
		if( !can_open( ) )
			return false;

		m_over_map = false;
		offer_chapters( true, true );
		read_choices( );

		return show( map );
	}

	bool PracticeScreen::open_over_map( const char* map, bool challenge, bool partner ) {
		if( !can_open( ) )
			return false;

		m_over_map = true;
		read_choices( );

		// the session stays what it is, so only its own kind of chambers can be next.
		const bool coop = cm::coop_map( map );
		offer_chapters( !coop, coop );

		// what the session plays, however it was started.
		m_challenge      = challenge;
		m_prefer_partner = m_prefer_partner || partner;

		return show( map );
	}

	// the tabs hold the single player chapters first, then the coop courses.
	void PracticeScreen::offer_chapters( bool single_player, bool coop ) {
		m_first_chapter = single_player ? 0 : single_player_chapters;
		m_end_chapter   = coop ? cm::chapter_count : single_player_chapters;

		m_single_player_count = single_player ? single_player_chapters : 0;
		m_coop_count          = coop ? cm::chapter_count - single_player_chapters : 0;
	}

	bool PracticeScreen::show( const char* map ) {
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

		// a map without a chamber in this session: the last one may be of the other kind.
		if( m_chapter < m_first_chapter || m_chapter >= m_end_chapter )
			m_chapter = m_first_chapter;

		// a search from before could hide that map.
		m_search[ 0 ] = '\0';
		build( );

		return Screen::open( );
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

	void PracticeScreen::closing( ) {
		if( !m_over_map )
			remember_map( );

		m_over_map  = false;
		m_searching = false;
		m_takeover.look_away( );
	}

	void PracticeScreen::set_badge( const run_mode::badge_t& badge ) {
		Screen::set_badge( practice_badge( badge ) );
	}

	// -- the selected chamber --

	const cm_map_t* PracticeScreen::selected_map( ) const noexcept {
		return m_selected >= 0 ? &game_maps( )[ m_selected ] : nullptr;
	}

	std::size_t PracticeScreen::selected_row( ) const noexcept {
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		return row;
	}

	// the rows of the chapter, or of every chapter offered while there is a search.
	void PracticeScreen::build_list( ) {
		m_chapter_value = static_cast< std::int32_t >( m_chapter );

		if( m_search[ 0 ] ) {
			m_row_count = build_rows( m_first_chapter, m_end_chapter, m_search, m_rows.data( ), m_rows.size( ) );
			cm::format_subtitle( m_chapter, m_search, m_row_count, m_subtitle, sizeof( m_subtitle ) );
		}
		else {
			m_row_count = build_rows( m_chapter, m_chapter + 1, "", m_rows.data( ), m_rows.size( ) );
			copy_text( m_subtitle, cm_chapters[ m_chapter ].m_name );
		}
	}

	// the rows, and the selection's card; the selection stays when it is listed, else the first map.
	void PracticeScreen::build( ) {
		build_list( );

		if( selected_row( ) == m_row_count )
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;

		m_restart_lead.read( );

		// the panel: the map's name and its picture. it fades out under its name when the search finds nothing.
		const cm_map_t* map = selected_map( );
		m_coop              = map && map->m_mode == cm_mode_t::coop;

		if( map )
			copy_text( m_name, map->m_name );

		m_backdrop.select( map ? map->m_file : nullptr );

		// can it be played with a recorded partner?
		const practice_actions_t& actions = m_sources.m_actions;
		const bool                asked   = m_coop && actions.m_start_partner && actions.m_partner_offered;
		const bool                offered = asked && actions.m_partner_offered( actions.m_context );

		m_partner = offered ? 1 : 0;
		build_choices( );
		publish( );
	}

	// how the selected map is started: its recorded partner, and its takeover beside it.
	void PracticeScreen::build_choices( ) {
		build_partner( );

		// can it start with a takeover? over a map the run of the next one can't be read ahead.
		const char* refusal = m_challenge ? nullptr : "A takeover needs challenge mode.";

		if( m_over_map )
			refusal = "A takeover starts from the main menu.";

		const cm_map_t* map = selected_map( );
		m_takeover.show( map ? map->m_file : nullptr, refusal, m_partner != 0 && m_with_partner != 0 );
	}

	// the partner's run on the selected map: who, how fast, and its demo.
	// kept while there is no partner, so the card fades out unchanged.
	void PracticeScreen::build_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !actions.m_partner_run )
			return;

		m_partner_revision = actions.m_partner_revision ? actions.m_partner_revision( actions.m_context ) : 0;

		// ask for the run.
		partner_run_t run{ };
		run.m_player = m_partner_run.m_player;
		run.m_ticks  = no_time;
		actions.m_partner_run( actions.m_context, game_maps( )[ m_selected ].m_file, m_challenge, run );

		// can it be chosen?
		const recorded_partner::demo_state_t demo   = run.m_demo;
		const bool                           failed = demo == recorded_partner::demo_state_t::failed;

		m_partner_problem  = partner_problem( run );
		m_partner_usable   = !m_partner_problem;
		m_with_partner     = m_partner_usable && m_prefer_partner ? 1 : 0;
		m_download_offered = failed || run.m_to_download;

		// the full run can't start everywhere.
		m_partner_shown = m_challenge || demo != recorded_partner::demo_state_t::no_demo;
		if( !m_partner_shown )
			return;

		m_partner_run    = run;
		m_timing_offered = m_challenge && m_timing_setting != invalid_setting;

		// who plays it, and how fast.
		m_partner_known = m_partner_run.m_runners[ 0 ] != 0;
		if( !m_partner_known )
			copy_text( m_partner_run.m_runners, display::missing_text );

		m_partner_timed = m_partner_run.m_ticks != no_time;
		display::format_time( m_partner_run.m_ticks, m_partner_time, sizeof( m_partner_time ) );

		// which robot it plays, and how its demo is doing.
		m_player_orange = m_partner_run.m_player == robot_t::orange;
		m_partner_state = static_cast< std::int32_t >( demo );

		if( m_partner_run.m_demos[ 0 ] )
			copy_text( m_partner_demo, m_partner_run.m_demos );
		else
			copy_text( m_partner_demo, demo_text( demo, m_player_orange ? robot_t::blue : robot_t::orange ) );

		// these fade out as they were.
		if( m_download_offered )
			copy_text( m_download_label, failed ? "Retry download" : "Download" );

		if( !m_challenge )
			copy_text( m_partner_goes_on, m_partner_run.m_goes_on );
	}

	void PracticeScreen::select_chapter( std::size_t chapter ) {
		if( chapter < m_first_chapter || chapter >= m_end_chapter )
			return;

		if( chapter == m_chapter && !m_search[ 0 ] )
			return;

		m_chapter     = chapter;
		m_search[ 0 ] = '\0';
		build( );
	}

	void PracticeScreen::search( const char* text ) {
		if( std::strcmp( m_search, text ) == 0 )
			return;

		copy_text( m_search, text );
		build( );
	}

	void PracticeScreen::select_map( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= game_map_count || index == m_selected )
			return;

		m_selected = index;
		build( );
	}

	// -- starting it --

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

		keep_choices( );

		if( !actions.m_start || !actions.m_start( actions.m_context, map->m_file, m_challenge ) ) {
			toast( "The chamber couldn't start" );
			return false;
		}

		remember_map( );

		return true;
	}

	// -- the card's choices --

	void PracticeScreen::read_choices( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const Config*             config  = m_sources.m_config;

		if( actions.m_player_robot )
			m_partner_run.m_player = actions.m_player_robot( actions.m_context );

		if( !config )
			return;

		m_challenge      = config->toggle( m_challenge_setting );
		m_prefer_partner = config->toggle( m_with_partner_setting );

		// the partner adds this one, while there is one.
		m_timing_setting = config->find( recorded_partner::timing_setting );
		m_partner_exact  = std::strcmp( config->text( m_timing_setting ), "strict" ) == 0;
	}

	// they stay for the next time.
	void PracticeScreen::keep_choices( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		Config*                   config  = m_sources.m_config;

		if( actions.m_set_player_robot )
			actions.m_set_player_robot( actions.m_context, m_partner_run.m_player );

		if( !config )
			return;

		config->set_toggle( m_challenge_setting, m_challenge );
		config->set_toggle( m_with_partner_setting, m_prefer_partner );
		config->set_text( m_timing_setting, m_partner_exact ? "strict" : "adaptive" );
	}

	// over a map they wait for a start: the partner in play goes by the same settings, and another robot starts its
	// chamber again at once.
	void PracticeScreen::choices_changed( ) {
		if( !m_over_map )
			keep_choices( );

		build_choices( );
		publish( );
	}

	void PracticeScreen::set_challenge( bool challenge ) {
		if( challenge == m_challenge )
			return;

		m_challenge = challenge;
		choices_changed( );
	}

	void PracticeScreen::set_player_robot( robot_t robot ) {
		if( robot == robot_t::none )
			return;

		m_partner_run.m_player = robot;
		choices_changed( );
	}

	bool PracticeScreen::start_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const cm_map_t*           map     = selected_map( );
		if( m_partner == 0 || !map )
			return false;

		keep_choices( );

		if( const char* const why = actions.m_start_partner( actions.m_context, map->m_file, m_challenge ) ) {
			toast( why );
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

		read_choices( );
		m_chapter     = chapter;
		m_search[ 0 ] = '\0';
		m_selected    = index;
		build( );

		return partner ? start_partner( ) : start_alone( );
	}

	bool PracticeScreen::set_start_partner( bool partner ) {
		if( partner && m_partner_problem ) {
			toast( m_partner_problem );
			return false;
		}

		m_prefer_partner = partner;
		choices_changed( );

		return true;
	}

	void PracticeScreen::set_partner_exact( bool exact ) {
		if( !m_timing_offered || m_partner == 0 )
			return;

		m_partner_exact = exact;
		choices_changed( );
	}

	void PracticeScreen::download_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || !m_download_offered || !actions.m_download_partner )
			return;

		actions.m_download_partner( actions.m_context, m_challenge );
		build_choices( );
		publish( );
	}

	void PracticeScreen::move_selection( std::int32_t step ) {
		const std::size_t row = selected_row( );
		if( row == m_row_count )
			return;

		const std::int32_t next = static_cast< std::int32_t >( row ) + step;
		if( next >= 0 && static_cast< std::size_t >( next ) < m_row_count )
			select_map( m_rows[ static_cast< std::size_t >( next ) ].m_index );
	}

	// typing in the search: only the list's keys and Escape.
	void PracticeScreen::search_key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			start( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void PracticeScreen::key( std::int32_t key ) {
		if( m_searching ) {
			search_key( key );
			return;
		}

		if( m_takeover.key( key ) )
			return;

		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::left:
			if( m_chapter > m_first_chapter )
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
		case ui_key::p:
			if( m_partner != 0 && m_partner_shown )
				set_player_robot( m_player_orange ? robot_t::blue : robot_t::orange );

			break;
		case ui_key::e:
			set_partner_exact( !m_partner_exact );
			break;
		case ui_key::d:
			download_partner( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	// -- events --

	// only while open.
	void PracticeScreen::frame( const frame_event_t& event ) {
		const practice_actions_t& actions = m_sources.m_actions;
		const bool                paused  = actions.m_paused && actions.m_paused( actions.m_context );

		// a map that starts, or the end of the one it is over, closes it.
		if( screen_overtaken( event, m_over_map, paused ) ) {
			close( );
			return;
		}

		// after a quick run of selections the last map's picture shows once it settles.
		bool changed = m_backdrop.tick( event.m_frame_time );

		// the partner's demo is shown as its download goes.
		const bool watched = m_partner != 0 && actions.m_partner_revision;
		if( watched && actions.m_partner_revision( actions.m_context ) != m_partner_revision ) {
			build_choices( );
			changed = true;
		}

		changed = m_takeover.tick( ) || changed;

		if( changed )
			publish( );
	}
}
