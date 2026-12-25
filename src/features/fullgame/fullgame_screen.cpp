#include "fullgame_screen.h"

#include "game_maps.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "screen_input.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the Full game screen: its categories, the selected one's card, and starting a run of it.
namespace p2sr::fullgame {
	namespace {
		const ui_field_t category_fields[]{
		    { "index", ui_value_t::integer, offsetof( category_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( category_row_t, m_name ), sizeof( category_row_t::m_name ) },
		    { "pb", ui_value_t::text, offsetof( category_row_t, m_pb ), sizeof( category_row_t::m_pb ) },
		};

		const ui_field_t start_fields[]{
		    { "index", ui_value_t::integer, offsetof( start_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( start_row_t, m_name ), sizeof( start_row_t::m_name ) },
		    { "available", ui_value_t::toggle, offsetof( start_row_t, m_available ), 0 },
		};

		const ui_field_t board_fields[]{
		    { "run", ui_value_t::integer, offsetof( board_row_t, m_run ), 0 },
		    { "rank", ui_value_t::text, offsetof( board_row_t, m_rank ), sizeof( board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( board_row_t, m_name ), sizeof( board_row_t::m_name ) },
		    { "runner", ui_value_t::text, offsetof( board_row_t, m_runners ), sizeof( board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( board_row_t, m_runners ) + sizeof( board_row_t::m_runners[ 0 ] ),
		      sizeof( board_row_t::m_runners[ 1 ] ) },
		    { "coop", ui_value_t::toggle, offsetof( board_row_t, m_coop ), 0 },
		    { "you", ui_value_t::toggle, offsetof( board_row_t, m_you ), 0 },
		    { "time", ui_value_t::text, offsetof( board_row_t, m_time ), sizeof( board_row_t::m_time ) },
		    { "date", ui_value_t::text, offsetof( board_row_t, m_date ), sizeof( board_row_t::m_date ) },
		    { "demos", ui_value_t::integer, offsetof( board_row_t, m_demos ), 0 },
		    { "demos_note", ui_value_t::text, offsetof( board_row_t, m_demos_note ),
		      sizeof( board_row_t::m_demos_note ) },
		    { "has_video", ui_value_t::toggle, offsetof( board_row_t, m_has_video ), 0 },
		};

		const ui_field_t window_fields[]{
		    { "first", ui_value_t::integer, offsetof( board_window_t, m_first ), 0 },
		    { "total", ui_value_t::integer, offsetof( board_window_t, m_total ), 0 },
		    { "capacity", ui_value_t::integer, offsetof( board_window_t, m_capacity ), 0 },
		    { "jump", ui_value_t::integer, offsetof( board_window_t, m_jump ), 0 },
		    { "serial", ui_value_t::integer, offsetof( board_window_t, m_serial ), 0 },
		};

		// is the map in the chapter?
		bool chapter_holds( std::size_t chapter, const char* map ) noexcept {
			const cm_map_t* maps = game_maps( );

			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( cm::in_chapter( maps[ index ], chapter ) && std::strcmp( maps[ index ].m_file, map ) == 0 )
					return true;
			}

			return false;
		}

		// the chapter's first chamber with a picture; null without any.
		const char* chapter_picture_map( std::size_t chapter ) noexcept {
			const cm_map_t* maps = game_maps( );
			char            picture[ 48 ];

			for( std::size_t index = 0; index < game_map_count; ++index ) {
				const char* map = maps[ index ].m_file;
				if( cm::in_chapter( maps[ index ], chapter ) && chamber_picture( map, picture, sizeof( picture ) ) )
					return map;
			}

			return nullptr;
		}

		// the picture of the chapter the category starts in: a chapter may open on a map without one (a
		// transition). null without any.
		const char* category_picture_map( const category_t& category ) noexcept {
			for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
				if( chapter_holds( chapter, category.m_first_map ) )
					return chapter_picture_map( chapter );
			}

			return nullptr;
		}
	}

	FullgameScreen::~FullgameScreen( ) {
		remove( );
	}

	bool FullgameScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );

		// the texts are kept: the caller's may go.
		m_sources    = sources;
		m_saves      = sources.m_saves ? sources.m_saves : "";
		m_run_saves  = sources.m_run_saves ? sources.m_run_saves : "";
		m_user_data  = sources.m_user_data ? sources.m_user_data : "";
		m_user_agent = sources.m_user_agent ? sources.m_user_agent : "";

		// the list that plays a run's demos.
		boards::DemoWatch::sources_t watch{ };
		watch.m_events    = sources.m_events;
		watch.m_play      = member_callback< &FullgameScreen::play_watched >;
		watch.m_back      = member_callback< &FullgameScreen::watch_back >;
		watch.m_context   = this;
		watch.m_demo_ends = member_callback< &FullgameScreen::watch_ends >;
		m_watch.install( watch );

		// the screen itself.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );

		return m_installed;
	}

	bool FullgameScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };

		// the parts every screen has.
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( m_backdrop.bind( ui, m_model ) );

		// the selected category's card.
		bind.value( "name", m_view.m_name );
		bind.value( "pb", m_view.m_pb );
		bind.value( "sum_of_best", m_view.m_sum_of_best );
		bind.value( "has_pb", m_view.m_has_pb );
		bind.value( "has_sum_of_best", m_view.m_has_sum_of_best );
		bind.value( "attempts", m_view.m_attempts );
		bind.value( "category", m_view.m_category );
		bind.value( "group", m_view.m_group );

		// how it starts, and the save to go on from.
		bind.value( "start_choice", m_view.m_start_choice );
		bind.value( "start", m_view.m_start );
		bind.value( "has_start_note", m_view.m_has_start_note );
		bind.value( "start_note", m_view.m_start_note );
		bind.value( "has_continue", m_view.m_has_continue );
		bind.value( "continue", m_view.m_continue );

		// the lists, and the card's stats.
		bind.list( "categories", category_fields, m_view.m_categories.data( ), m_view.m_category_count );
		bind.list( "starts", start_fields, m_view.m_starts.data( ), m_view.m_start_count );
		bind.also( m_stats.bind( { m_sources.m_ui, m_sources.m_store }, m_model ) );

		bind_runs( bind );
		bind_board( bind );
		bind_events( bind );

		return bind.m_bound;
	}

	void FullgameScreen::bind_board( model_binder_t& bind ) {
		bind.value( "board_shown", m_board_shown );
		bind.value( "board_offered", m_board.m_offered );
		bind.value( "board_loading", m_board.m_loading );
		bind.value( "board_head", m_board.m_head );
		bind.value( "board_note", m_board.m_note );

		// a run's demos.
		bind.value( "downloading", m_board.m_downloading );
		bind.value( "download_percent", m_board.m_download_percent );
		bind.value( "download", m_board.m_download );
		bind.value( "can_practise_run", m_board.m_can_practise_run );
		bind.value( "can_practise_partner", m_board.m_can_practise_partner );

		// the runs, and the row under them.
		bind.list( "board_rows", board_fields, m_board.m_rows.data( ), m_board.m_count );
		bind.list( "board_window", window_fields, &m_window, m_window_count );
		bind.value( "board_more", m_board.m_more );
		bind.value( "board_more_failed", m_board.m_more_failed );
		bind.value( "board_more_row", m_board.m_more_row );
	}

	void FullgameScreen::bind_events( model_binder_t& bind ) {
		// the category's.
		bind.event< &FullgameScreen::select_group >( "group" );
		bind.event< &FullgameScreen::select_category >( "category" );
		bind.event< &FullgameScreen::select_start >( "start" );
		bind.event< &FullgameScreen::play >( "play" );
		bind.event< &FullgameScreen::practice >( "practice" );
		bind.event< &FullgameScreen::resume >( "resume" );
		bind.event< &FullgameScreen::close >( "back" );

		// the Board tab's.
		bind.event< &FullgameScreen::pick_tab >( "board" );
		bind.event< &FullgameScreen::watch_run >( "watch_run" );
		bind.event< &FullgameScreen::watch_video >( "watch_video" );
		bind.event< &FullgameScreen::practise_run >( "practise_run" );
		bind.event< &FullgameScreen::scroll_board >( "scroll_board" );
		bind.event< &FullgameScreen::retry_board >( "retry_board" );
		bind.event< &FullgameScreen::practise_partner >( "practise_partner" );
		bind.event< &FullgameScreen::cancel_download >( "cancel_download" );

		// and the keys, whichever tab is shown.
		bind.event< &FullgameScreen::key >( "key" );
	}

	void FullgameScreen::remove( ) {
		// nothing plays or downloads any more.
		stop_fetch( );
		m_watch.remove( );

		if( m_sources.m_timer )
			m_sources.m_timer->stop_watching( );

		// the board is asked for again after the next install.
		m_speedrun.remove( );
		m_board_request = speedrun::invalid_request;
		m_board_category.clear( );
		m_runs.clear( );
		m_pages       = { };
		m_window      = { };
		m_board       = { };
		m_board_shown = false;

		m_run_rows     = { };
		m_run_selected = -1;
		m_run_asks     = false;

		// the screen goes.
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_stats.unbind( );
		m_sources = { };
	}

	// -- the timer's settings --

	setting_id_t FullgameScreen::setting( const char* name ) const noexcept {
		return m_sources.m_config ? m_sources.m_config->find( name ) : invalid_setting;
	}

	const category_t& FullgameScreen::current( ) const noexcept {
		const setting_id_t chosen = setting( category_setting );
		if( chosen == invalid_setting )
			return categories[ 0 ];

		const category_t* category = find_category( m_sources.m_config->text( chosen ), experimental( ) );

		return category ? *category : categories[ 0 ];
	}

	const start_choice_t& FullgameScreen::start( ) const noexcept {
		const setting_id_t chosen = setting( start_setting );
		if( chosen == invalid_setting )
			return start_choices[ 0 ];

		const start_choice_t* choice = find_start_choice( m_sources.m_config->text( chosen ) );

		return choice ? *choice : start_choices[ 0 ];
	}

	bool FullgameScreen::experimental( ) const noexcept {
		const setting_id_t toggle = setting( experimental_setting );

		return toggle != invalid_setting && m_sources.m_config->toggle( toggle );
	}

	bool FullgameScreen::setup_on( const char* name ) const noexcept {
		const setting_id_t toggle = setting( name );

		return toggle == invalid_setting || m_sources.m_config->toggle( toggle );
	}

	// -- opening and refreshing --

	bool FullgameScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// the save folders are read once per opening.
		m_save  = newest_save( m_saves.c_str( ) );
		m_found = find_run_saves( m_run_saves.c_str( ) );
		refresh( );

		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                      member_callback< &FullgameScreen::on_frame >, this );

		return m_open;
	}

	void FullgameScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &FullgameScreen::on_frame >, this );
		m_open = false;
		keep_asked( );

		// the download's thread ends by itself and is joined later, so closing never waits on the network.
		if( m_fetching )
			m_fetch_cancel.store( true, std::memory_order_relaxed );
	}

	void FullgameScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void FullgameScreen::refresh( ) {
		const category_t& category = current( );

		if( m_sources.m_store )
			refresh_card( category );

		m_backdrop.select( category_picture_map( category ) );

		// the Board tab: offered for a category speedrun.com has a fullgame
		// board for, and it follows the selection.
		const fullgame_actions_t& actions = m_sources.m_actions;
		m_board.m_offered                 = !m_user_data.empty( ) && speedrun::board_key( category.m_id );
		m_board.m_can_practise_run        = category.m_coop && actions.m_practise_run;
		m_board.m_can_practise_partner    = category.m_coop && actions.m_practise_partner;

		if( !m_board.m_offered )
			m_board_shown = false;

		if( m_board_shown ) {
			request_board( );
			fill_rows( );
		}

		publish( );
	}

	void FullgameScreen::refresh_card( const category_t& category ) {
		menu_choices_t choices{ };
		choices.m_category     = &category;
		choices.m_experimental = experimental( );
		choices.m_start        = &start( );
		choices.m_found        = m_found;
		choices.m_save         = m_save;
		choices.m_betsrighter  = setup_on( betsrighter_setting );
		choices.m_fly          = setup_on( fly_setting );
		m_built_revision       = m_sources.m_store->revision( );
		build_menu_view( *m_sources.m_store, choices, m_view );

		// the runs and the stats, under the key the category's runs are kept under. the stats are read only while the
		// runs page shows.
		char key[ max_store_category ]{ };
		store_category( category, key, sizeof( key ), chapter_setup( category, choices.m_betsrighter, choices.m_fly ) );
		refresh_runs( category.m_first_map, key );

		if( !m_board_shown )
			m_stats.show( category.m_first_map, key );
	}

	void FullgameScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void FullgameScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// -- choosing --

	void FullgameScreen::select_group( std::int32_t group ) {
		if( group < 0 || static_cast< std::size_t >( group ) >= group_count || group == m_view.m_group )
			return;

		const std::vector< std::size_t > places = group_categories( static_cast< group_t >( group ), experimental( ) );
		if( !places.empty( ) )
			select_category( static_cast< std::int32_t >( places.front( ) ) );
	}

	void FullgameScreen::select_category( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= category_count )
			return;

		const setting_id_t chosen = setting( category_setting );
		if( chosen == invalid_setting )
			return;

		m_sources.m_config->set_text( chosen, categories[ index ].m_id );
		refresh( );
	}

	bool FullgameScreen::select_start( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count )
			return false;

		const setting_id_t chosen = setting( start_setting );
		if( chosen == invalid_setting )
			return false;

		// a save the client doesn't have can't start a run.
		if( !m_found[ static_cast< std::size_t >( index ) ] ) {
			notice( m_view.m_start_note );
			return false;
		}

		// kept as a setting; the timer reads it there.
		m_sources.m_config->set_text( chosen, start_choices[ index ].m_id );
		refresh( );

		return true;
	}

	bool FullgameScreen::next_start( ) {
		const std::size_t selected = static_cast< std::size_t >( &start( ) - start_choices );

		for( std::size_t step = 1; step < start_choice_count; ++step ) {
			const std::size_t index = ( selected + step ) % start_choice_count;
			if( m_found[ index ] )
				return select_start( static_cast< std::int32_t >( index ) );
		}

		return false;
	}

	// -- starting a run --

	bool FullgameScreen::launch( bool practice ) {
		const fullgame_actions_t& actions  = m_sources.m_actions;
		void* const               context  = actions.m_context;
		const category_t&         category = current( );
		const start_choice_t&     choice   = start( );
		const start_plan_t        plan     = start_plan( category, choice );

		// the save may have come or gone since the screen opened, or it never did (the tests' console
		// command).
		if( plan.m_save ) {
			m_found = find_run_saves( m_run_saves.c_str( ) );
			refresh( );

			if( !m_found[ static_cast< std::size_t >( &choice - start_choices ) ] ) {
				notice( m_view.m_start_note );
				return false;
			}
		}

		bool        started{ };
		const char* failure{ };

		if( plan.m_save ) {
			started = actions.m_load && actions.m_load( context, plan.m_save, practice );
			failure = "The save couldn't load";
		}
		else if( plan.m_session == session_t::coop ) {
			// a coop map never starts alone: the lobby plays it as a campaign run or says why it can't.
			started = actions.m_coop_lobby && actions.m_coop_lobby( context, plan.m_map, category.m_name, practice );
			failure = cm::lobby_unavailable_text;
		}
		else if( plan.m_session == session_t::splitscreen ) {
			// Solo Co-op plays a splitscreen game of its own.
			started = actions.m_splitscreen && actions.m_splitscreen( context, plan.m_map, practice );
			failure = "The splitscreen game couldn't start";
		}
		else {
			started = actions.m_start && actions.m_start( context, plan.m_map, practice );
			failure = "The run couldn't start";
		}

		if( !started )
			notice( failure );

		return started;
	}

	bool FullgameScreen::play( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		if( actions.m_run_mode )
			actions.m_run_mode( actions.m_context );

		return launch( false );
	}

	bool FullgameScreen::practice( ) {
		return launch( true );
	}

	bool FullgameScreen::resume( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;

		// is there one?
		if( !m_save.m_found ) {
			notice( "No save to continue yet" );
			return false;
		}

		// then load it.
		if( !actions.m_continue || !actions.m_continue( actions.m_context, m_save.m_name ) ) {
			notice( "The save couldn't load" );
			return false;
		}

		return true;
	}

	// -- the keyboard and the frames --

	void FullgameScreen::key( std::int32_t key ) {
		if( run_key( key ) )
			return;

		// the selected category's row; past them all when it isn't listed.
		std::size_t row = 0;
		while( row < m_view.m_category_count && m_view.m_categories[ row ].m_index != m_view.m_category )
			++row;

		switch( key ) {
		// up and down go through the rows, left and right through the groups.
		case ui_key::up:
			if( row > 0 && row < m_view.m_category_count )
				select_category( m_view.m_categories[ row - 1 ].m_index );

			break;
		case ui_key::down:
			if( row + 1 < m_view.m_category_count )
				select_category( m_view.m_categories[ row + 1 ].m_index );

			break;
		case ui_key::left:
			select_group( m_view.m_group - 1 );
			break;
		case ui_key::right:
			select_group( m_view.m_group + 1 );
			break;

		// the buttons.
		case ui_key::enter:
		case ui_key::numpad_enter:
			play( );
			break;
		case ui_key::p:
			practice( );
			break;
		case ui_key::c:
			resume( );
			break;

		// the next start.
		case ui_key::tab:
			if( m_view.m_start_choice )
				next_start( );

			break;
		case ui_key::escape:
			// a download first, then the board, then the screen.
			if( m_fetching )
				cancel_download( );
			else if( m_board_shown )
				show_board( false );
			else
				close( );

			break;
		default:
			// B switches between the tabs.
			if( ui_key::character( key ) == 'b' )
				show_board( !m_board_shown );

			break;
		}
	}

	void FullgameScreen::on_frame( const frame_event_t& event ) {
		if( !m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			close( );
			return;
		}

		// a quick run of selections shows its last category's picture once it settles.
		const bool picture = m_backdrop.tick( event.m_frame_time );
		const bool board   = poll_board( );
		const bool fetched = poll_fetch( );

		// what the store wrote since: a run that was deleted, or one that just ended.
		const bool written = m_sources.m_store && m_sources.m_store->revision( ) != m_built_revision;
		if( written )
			refresh_card( current( ) );

		if( picture || board || fetched || written )
			publish( );
	}
}
