#include "fullgame_screen.h"

#include "game_maps.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "screen_input.h"
#include "text.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <system_error>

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

		// a category is offered unless it is experimental and the switch is off.
		bool offered( const category_t& category, bool experimental ) noexcept {
			return !category.m_experimental || experimental;
		}

		// the group's categories in the order the list shows them: those
		// always offered first, then the experimental ones (Single Player
		// SLA after Solo Co-op, as speedrun.com lists them).
		template < typename visit_t >
		void for_each_in_group( group_t group, bool experimental, visit_t visit ) {
			for( const bool late : { false, true } ) {
				for( std::size_t index = 0; index < category_count; ++index ) {
					const category_t& category = categories[ index ];
					if( category.m_experimental == late && offered( category, experimental ) &&
					    category_group( category ) == group )
						visit( index );
				}
			}
		}

		// the first chamber with a picture in the chapter of the category's
		// first map: a chapter may open on a map without one (a transition).
		// null without any.
		const char* category_picture_map( const category_t& category ) noexcept {
			const cm_map_t* maps = game_maps( );
			char            picture[ 48 ];

			for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
				bool holds = false;
				for( std::size_t index = 0; index < game_map_count && !holds; ++index )
					holds = cm::in_chapter( maps[ index ], chapter ) &&
					        std::strcmp( maps[ index ].m_file, category.m_first_map ) == 0;

				if( !holds )
					continue;

				for( std::size_t index = 0; index < game_map_count; ++index ) {
					if( cm::in_chapter( maps[ index ], chapter ) &&
					    chamber_picture( maps[ index ].m_file, picture, sizeof( picture ) ) )
						return maps[ index ].m_file;
				}

				return nullptr;
			}

			return nullptr;
		}
	}

	save_t newest_save( const char* folder ) {
		save_t save{ };

		if( !folder || !folder[ 0 ] )
			return save;

		namespace fs = std::filesystem;
		std::error_code    error;
		fs::file_time_type newest{ };

		const fs::directory_options options = fs::directory_options::skip_permission_denied;
		for( fs::recursive_directory_iterator it{ fs::u8path( folder ), options, error }, end; !error && it != end;
		     it.increment( error ) ) {
			if( it.depth( ) > 1 ) {
				it.disable_recursion_pending( );
				continue;
			}

			if( !it->is_regular_file( error ) || it->path( ).extension( ) != ".sav" )
				continue;

			const fs::file_time_type written = it->last_write_time( error );
			if( error || ( save.m_found && written <= newest ) )
				continue;

			save.m_found = true;
			newest       = written;
			copy_text( save.m_name, it->path( ).stem( ).u8string( ) );
		}

		if( save.m_found ) {
			const auto age     = fs::file_time_type::clock::now( ) - newest;
			save.m_age_seconds = std::chrono::duration_cast< std::chrono::seconds >( age ).count( );
		}

		return save;
	}

	const char* save_label( const char* name ) noexcept {
		if( std::strcmp( name, "quick" ) == 0 )
			return "Quicksave";

		if( std::strcmp( name, "autosave" ) == 0 || std::strcmp( name, "autosavedangerous" ) == 0 )
			return "Autosave";

		return name;
	}

	group_t category_group( const category_t& category ) noexcept {
		if( category.m_coop )
			return std::strcmp( category.m_first_map, coop_start.m_map ) == 0 ? group_t::full_game : group_t::courses;

		const bool to_the_end = category.m_end_count > 0 &&
		                        std::strcmp( category.m_ends[ category.m_end_count - 1 ].m_map, sp_end.m_map ) == 0;

		return category.m_start_choice && to_the_end ? group_t::full_game : group_t::chapters;
	}

	saves_found_t find_run_saves( const char* run_saves ) {
		saves_found_t found{ };

		for( std::size_t index = 0; index < start_choice_count; ++index ) {
			const char* save = start_choices[ index ].m_save;
			found[ index ]   = !save;

			if( !save || !run_saves || !run_saves[ 0 ] )
				continue;

			std::error_code error;
			found[ index ] = std::filesystem::is_regular_file(
			    std::filesystem::u8path( run_saves ) / ( std::string{ save } + ".sav" ), error );
		}

		return found;
	}

	void build_menu_view( const Store& store, const category_t& current, bool experimental, const start_choice_t& start,
	                      const saves_found_t& found, const save_t& save, menu_view_t& view, bool bets, bool fly ) {
		view            = { };
		view.m_category = -1;
		view.m_group    = static_cast< std::int32_t >( category_group( current ) );
		char key[ max_store_category ]{ };
		for_each_in_group( category_group( current ), experimental, [ & ]( std::size_t index ) {
			const category_t& category = categories[ index ];
			category_row_t&   row      = view.m_categories[ view.m_category_count++ ];
			row.m_index                = static_cast< std::int32_t >( index );
			copy_text( row.m_name, category.m_name );

			store_category( category, key, sizeof( key ), chapter_setup( category, bets, fly ) );
			chamber_stats_t stats{ };
			store.chamber( category.m_first_map, key, stats );
			char pb[ 16 ]{ };
			display::format_time( stats.m_pb_ticks, pb, sizeof( pb ) );

			if( stats.m_pb_ticks == no_time )
				copy_text( row.m_pb, "No PB yet" );
			else
				std::snprintf( row.m_pb, sizeof( row.m_pb ), "PB %s", pb );

			if( &category != &current )
				return;

			// the current category's card.
			view.m_category = row.m_index;
			copy_text( view.m_name, category.m_name );
			view.m_has_pb = stats.m_pb_ticks != no_time;
			display::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );
			view.m_attempts = static_cast< std::int32_t >( stats.m_attempts );
			std::array< split_t, max_store_splits > golds{ };
			const std::size_t gold_count = store.gold_splits( category.m_first_map, key, golds.data( ), golds.size( ) );
			std::array< split_t, max_store_splits > route{ };  // the PB's splits
			const std::size_t  route_count = store.pb_splits( category.m_first_map, key, route.data( ), route.size( ) );
			const std::int32_t sum_of_best = timer::sum_of_best( route.data( ), route_count, golds.data( ),
			                                                     gold_count );
			view.m_has_sum_of_best         = sum_of_best != no_time;
			display::format_time( sum_of_best, view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		} );

		// single player's start: every choice, a save's only once the client
		// folder has it (the packages and install.ps1 bundle both), with why
		// the others are missing.
		view.m_start_choice = current.m_start_choice;
		view.m_start        = static_cast< std::int32_t >( &start - start_choices );
		std::size_t used    = 0;

		for( std::size_t index = 0; index < start_choice_count; ++index ) {
			const start_choice_t& choice = start_choices[ index ];
			start_row_t&          row    = view.m_starts[ view.m_start_count++ ];
			row.m_index                  = static_cast< std::int32_t >( index );
			row.m_available              = found[ index ];
			copy_text( row.m_name, choice.m_name );

			if( found[ index ] || used >= sizeof( view.m_start_note ) )
				continue;

			// only a build that skipped the bundling has none.
			const int written = std::snprintf( view.m_start_note + used, sizeof( view.m_start_note ) - used,
			                                   "%sThe %s is missing from this client: reinstall it to add it.",
			                                   used ? " " : "", choice.m_name );
			used += written > 0 ? static_cast< std::size_t >( written ) : 0;
		}

		view.m_has_start_note = view.m_start_choice && used > 0;

		// Continue: the newest save, and how old it is.
		view.m_has_continue = save.m_found;

		if( save.m_found ) {
			char ago[ 32 ]{ };
			display::format_ago( save.m_age_seconds, ago, sizeof( ago ) );
			std::snprintf( view.m_continue, sizeof( view.m_continue ), "%s \xC2\xB7 %s", save_label( save.m_name ),
			               ago );
		}
		else {
			copy_text( view.m_continue, "No save yet" );
		}
	}

	FullgameScreen::~FullgameScreen( ) {
		remove( );
	}

	bool FullgameScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources    = sources;
		m_saves      = sources.m_saves ? sources.m_saves : "";
		m_run_saves  = sources.m_run_saves ? sources.m_run_saves : "";
		m_user_data  = sources.m_user_data ? sources.m_user_data : "";
		m_user_agent = sources.m_user_agent ? sources.m_user_agent : "";
		m_watch.install( { sources.m_events, &play_watched, &watch_back, this, &watch_ends } );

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
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( m_backdrop.bind( ui, m_model ) );

		bind.value( "name", m_view.m_name );
		bind.value( "pb", m_view.m_pb );
		bind.value( "sum_of_best", m_view.m_sum_of_best );
		bind.value( "has_pb", m_view.m_has_pb );
		bind.value( "has_sum_of_best", m_view.m_has_sum_of_best );
		bind.value( "attempts", m_view.m_attempts );
		bind.value( "category", m_view.m_category );
		bind.value( "group", m_view.m_group );
		bind.value( "start_choice", m_view.m_start_choice );
		bind.value( "start", m_view.m_start );
		bind.value( "has_start_note", m_view.m_has_start_note );
		bind.value( "start_note", m_view.m_start_note );
		bind.value( "has_continue", m_view.m_has_continue );
		bind.value( "continue", m_view.m_continue );

		bind.list( "categories", category_fields, m_view.m_categories.data( ), m_view.m_category_count );
		bind.list( "starts", start_fields, m_view.m_starts.data( ), m_view.m_start_count );
		bind.also( m_stats.bind( { m_sources.m_ui, m_sources.m_store }, m_model ) );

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
		bind.value( "downloading", m_board.m_downloading );
		bind.value( "download_percent", m_board.m_download_percent );
		bind.value( "download", m_board.m_download );
		bind.value( "can_practise_run", m_board.m_can_practise_run );
		bind.value( "can_practise_partner", m_board.m_can_practise_partner );
		bind.list( "board_rows", board_fields, m_board.m_rows.data( ), m_board.m_count );
		bind.list( "board_window", window_fields, &m_window, m_window_count );
		bind.value( "board_more", m_board.m_more );
		bind.value( "board_more_failed", m_board.m_more_failed );
		bind.value( "board_more_row", m_board.m_more_row );
	}

	void FullgameScreen::bind_events( model_binder_t& bind ) {
		bind.event< &FullgameScreen::select_group >( "group" );
		bind.event< &FullgameScreen::select_category >( "category" );
		bind.event< &FullgameScreen::select_start >( "start" );
		bind.event< &FullgameScreen::play >( "play" );
		bind.event< &FullgameScreen::practice >( "practice" );
		bind.event< &FullgameScreen::resume >( "resume" );
		bind.event< &FullgameScreen::close >( "back" );

		// the card's tabs: board(0) the category's runs, board(1) its board.
		bind.event( "board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t shown{ };
			if( argument_number( arguments, count, shown ) )
				static_cast< FullgameScreen* >( context )->show_board( shown != 0 );
		} );
		bind.event< &FullgameScreen::watch_run >( "watch_run" );
		bind.event< &FullgameScreen::watch_video >( "watch_video" );
		bind.event< &FullgameScreen::open_run >( "open_run" );
		bind.event< &FullgameScreen::practise_run >( "practise_run" );
		bind.event< &FullgameScreen::scroll_board >( "scroll_board" );
		bind.event< &FullgameScreen::retry_board >( "retry_board" );
		bind.event< &FullgameScreen::practise_partner >( "practise_partner" );
		bind.event< &FullgameScreen::cancel_download >( "cancel_download" );
		bind.event< &FullgameScreen::key >( "key" );
	}

	void FullgameScreen::remove( ) {
		stop_fetch( );
		m_watch.remove( );

		if( m_sources.m_timer )
			m_sources.m_timer->stop_watching( );

		m_speedrun.remove( );
		m_board_request = speedrun::invalid_request;
		m_board_category.clear( );
		m_runs.clear( );
		m_pages       = { };
		m_window      = { };
		m_board       = { };
		m_board_shown = false;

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

	const category_t& FullgameScreen::current( ) const noexcept {
		// the timer's own setting, so both always agree.
		const Config*      config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( category_setting ) : invalid_setting;
		const category_t*  category =
            setting != invalid_setting ? find_category( config->text( setting ), experimental( ) ) : nullptr;
		return category ? *category : categories[ 0 ];
	}

	const start_choice_t& FullgameScreen::start( ) const noexcept {
		const Config*         config  = m_sources.m_config;
		const setting_id_t    setting = config ? config->find( start_setting ) : invalid_setting;
		const start_choice_t* choice  = setting != invalid_setting ? find_start_choice( config->text( setting ) )
		                                                           : nullptr;

		return choice ? *choice : start_choices[ 0 ];
	}

	bool FullgameScreen::experimental( ) const noexcept {
		const Config*      config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( experimental_setting ) : invalid_setting;

		return setting != invalid_setting && config->toggle( setting );
	}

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
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	// a download going stops: what it fetched isn't played once the
	// player has left. the thread ends by itself and is joined later, so
	// closing never waits on the network.
	void FullgameScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;

		if( m_fetching )
			m_fetch_cancel.store( true, std::memory_order_relaxed );
	}

	void FullgameScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void FullgameScreen::refresh( ) {
		const category_t& category = current( );

		if( m_sources.m_store ) {
			// a chapter's PB is the one of the setups it starts with.
			const Config* config = m_sources.m_config;
			const auto    on     = [ config ]( const char* name ) {
                const setting_id_t setting = config ? config->find( name ) : invalid_setting;
                return setting == invalid_setting || config->toggle( setting );
			};

			build_menu_view( *m_sources.m_store, category, experimental( ), start( ), m_found, m_save, m_view,
			                 on( betsrighter_setting ), on( fly_setting ) );

			// the stats are read only while the runs page shows, under the
			// key the category's runs are kept under.
			if( !m_board_shown ) {
				char key[ max_store_category ]{ };
				store_category( category, key, sizeof( key ),
				                chapter_setup( category, on( betsrighter_setting ), on( fly_setting ) ) );
				m_stats.show( category.m_first_map, key );
			}
		}

		m_backdrop.select( category_picture_map( category ) );

		// the Board tab: offered for a category speedrun.com has a fullgame
		// board for, and it follows the selection.
		const fullgame_actions_t& actions = m_sources.m_actions;
		m_board.m_offered                 = !m_user_data.empty( ) && speedrun::board_key( category.m_id );
		m_board.m_can_practise_run        = category.m_coop && actions.m_practise_run;
		m_board.m_can_practise_partner    = category.m_coop && actions.m_practise_partner;

		if( !m_board.m_offered )
			m_board_shown = false;

		if( m_board_shown )
			request_board( );

		publish( );
	}

	void FullgameScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void FullgameScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void FullgameScreen::select_group( std::int32_t group ) {
		if( group < 0 || static_cast< std::size_t >( group ) >= group_count || group == m_view.m_group )
			return;

		std::int32_t first = -1;
		for_each_in_group( static_cast< group_t >( group ), experimental( ), [ & ]( std::size_t index ) {
			if( first < 0 )
				first = static_cast< std::int32_t >( index );
		} );
		select_category( first );
	}

	// the category is the fullgame timer's setting, so the timer follows it.
	void FullgameScreen::select_category( std::int32_t index ) {
		Config*            config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( category_setting ) : invalid_setting;
		if( index < 0 || static_cast< std::size_t >( index ) >= category_count || setting == invalid_setting )
			return;

		config->set_text( setting, categories[ index ].m_id );
		refresh( );
	}

	// the start is the fullgame timer's setting too.
	bool FullgameScreen::select_start( std::int32_t index ) {
		Config*            config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( start_setting ) : invalid_setting;
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count || setting == invalid_setting )
			return false;

		if( !m_found[ static_cast< std::size_t >( index ) ] ) {
			notice( m_view.m_start_note );
			return false;
		}

		config->set_text( setting, start_choices[ index ].m_id );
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

	// how the category's run begins (start_plan): a coop map never starts
	// alone, the coop lobby plays it as a campaign run or says why
	// it can't; Solo Co-op starts a splitscreen game of its own; a
	// save loads; any other map starts.
	bool FullgameScreen::launch( bool practice ) {
		const fullgame_actions_t& actions  = m_sources.m_actions;
		const category_t&         category = current( );
		const start_choice_t&     choice   = start( );

		if( category.m_session == session_t::splitscreen ) {
			if( actions.m_splitscreen &&
			    actions.m_splitscreen( actions.m_context, start_plan( category, choice ).m_map, practice ) )
				return true;

			notice( "The splitscreen game couldn't start" );
			return false;
		}

		if( category.m_start_choice && choice.m_save ) {
			// the save may have come or gone since the screen opened, or it
			// never did (the tests' console command).
			m_found = find_run_saves( m_run_saves.c_str( ) );
			refresh( );

			if( !m_found[ static_cast< std::size_t >( &choice - start_choices ) ] ) {
				notice( m_view.m_start_note );
				return false;
			}
		}

		// a run going ends as a reset, as the Restart key ends it: starting
		// the category again on the map the run is on (a save start's
		// sp_a1_intro1) is no map change, and the start rule only starts a
		// run that isn't going, so the old run would carry on.
		if( m_sources.m_timer )
			m_sources.m_timer->reset_run( );

		const start_plan_t plan = start_plan( category, choice );
		if( plan.m_save ) {
			if( actions.m_load && actions.m_load( actions.m_context, plan.m_save, practice ) )
				return true;

			notice( "The save couldn't load" );
			return false;
		}

		if( plan.m_session == session_t::coop ) {
			if( actions.m_coop_lobby &&
			    actions.m_coop_lobby( actions.m_context, plan.m_map, category.m_name, practice ) )
				return true;

			notice( cm::lobby_unavailable_text );
			return false;
		}

		if( !actions.m_start || !actions.m_start( actions.m_context, plan.m_map, practice ) ) {
			notice( "The run couldn't start" );
			return false;
		}

		return true;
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

		if( !m_save.m_found ) {
			notice( "No save to continue yet" );
			return false;
		}

		if( !actions.m_load || !actions.m_load( actions.m_context, m_save.m_name, false ) ) {
			notice( "The save couldn't load" );
			return false;
		}

		return true;
	}

	// the board is asked for again each time the tab shows: the boards'
	// cache answers at once while it is fresh.
	void FullgameScreen::key( std::int32_t key ) {
		std::size_t row = 0;
		while( row < m_view.m_category_count && m_view.m_categories[ row ].m_index != m_view.m_category )
			++row;

		switch( key ) {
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
		case ui_key::enter:
			play( );
			break;
		case ui_key::p:
			practice( );
			break;
		case ui_key::c:
			resume( );
			break;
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
			if( ui_key::character( key ) == 'b' )
				show_board( !m_board_shown );

			break;
		}
	}

	// only while open: a map that runs or the switch going off closes it, and
	// a quick run of selections shows its last category's picture once it settles.
	void FullgameScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			screen->close( );
			return;
		}

		bool changed = screen->m_backdrop.tick( event.m_frame_time );
		changed      = screen->poll_board( ) || changed;

		changed = screen->poll_fetch( ) || changed;
		if( changed )
			screen->publish( );
	}
}
