#include "fullgame_screen.h"

#include "game_maps.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "screen_input.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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

		// the row's runners and time, which name a watched run on the
		// playback controls: "a & b · 1:02:03.45".
		std::string run_title( const board_row_t& row ) {
			return std::string{ row.m_name } + " \xC2\xB7 " + row.m_time;
		}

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
		std::error_code             error;
		fs::file_time_type          newest{ };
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
		} else {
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

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		const auto list = [ & ]( const char* name, const ui_field_t* fields, std::size_t field_count, const void* rows,
		                         std::size_t row_size, const std::size_t* count ) {
			return ui.bind_list( m_model, name, fields, field_count, rows, row_size, count );
		};
		menu_view_t& view  = m_view;
		bool         bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) &&
		             text( "name", view.m_name, sizeof( view.m_name ) ) &&
		             text( "pb", view.m_pb, sizeof( view.m_pb ) ) &&
		             text( "sum_of_best", view.m_sum_of_best, sizeof( view.m_sum_of_best ) ) &&
		             ui.bind_toggle( m_model, "has_pb", &view.m_has_pb ) &&
		             ui.bind_toggle( m_model, "has_sum_of_best", &view.m_has_sum_of_best ) &&
		             ui.bind_integer( m_model, "attempts", &view.m_attempts ) &&
		             ui.bind_integer( m_model, "category", &view.m_category ) &&
		             ui.bind_integer( m_model, "group", &view.m_group ) &&
		             ui.bind_toggle( m_model, "start_choice", &view.m_start_choice ) &&
		             ui.bind_integer( m_model, "start", &view.m_start ) &&
		             ui.bind_toggle( m_model, "has_start_note", &view.m_has_start_note ) &&
		             text( "start_note", view.m_start_note, sizeof( view.m_start_note ) ) &&
		             ui.bind_toggle( m_model, "has_continue", &view.m_has_continue ) &&
		             text( "continue", view.m_continue, sizeof( view.m_continue ) ) &&
		             list( "categories", category_fields, sizeof( category_fields ) / sizeof( category_fields[ 0 ] ),
		                   view.m_categories.data( ), sizeof( category_row_t ), &view.m_category_count ) &&
		             list( "starts", start_fields, sizeof( start_fields ) / sizeof( start_fields[ 0 ] ),
		                   view.m_starts.data( ), sizeof( start_row_t ), &view.m_start_count ) &&
		             m_stats.bind( { m_sources.m_ui, m_sources.m_store }, m_model );

		board_view_t& board = m_board;
		bound               = bound && ui.bind_toggle( m_model, "board_shown", &m_board_shown ) &&
		        ui.bind_toggle( m_model, "board_offered", &board.m_offered ) &&
		        ui.bind_toggle( m_model, "board_loading", &board.m_loading ) &&
		        text( "board_head", board.m_head, sizeof( board.m_head ) ) &&
		        text( "board_note", board.m_note, sizeof( board.m_note ) ) &&
		        ui.bind_toggle( m_model, "downloading", &board.m_downloading ) &&
		        ui.bind_integer( m_model, "download_percent", &board.m_download_percent ) &&
		        text( "download", board.m_download, sizeof( board.m_download ) ) &&
		        ui.bind_toggle( m_model, "can_practise_run", &board.m_can_practise_run ) &&
		        ui.bind_toggle( m_model, "can_practise_partner", &board.m_can_practise_partner ) &&
		        list( "board_rows", board_fields, sizeof( board_fields ) / sizeof( board_fields[ 0 ] ),
		              board.m_rows.data( ), sizeof( board_row_t ), &board.m_count ) &&
		        list( "board_window", window_fields, sizeof( window_fields ) / sizeof( window_fields[ 0 ] ), &m_window,
		              sizeof( board_window_t ), &m_window_count ) &&
		        ui.bind_toggle( m_model, "board_more", &board.m_more ) &&
		        ui.bind_toggle( m_model, "board_more_failed", &board.m_more_failed ) &&
		        ui.bind_integer( m_model, "board_more_row", &board.m_more_row );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "group", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t group{ };
			if( argument_number( arguments, count, group ) )
				static_cast< FullgameScreen* >( context )->select_group( group );
		} );
		event( "category", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< FullgameScreen* >( context )->select_category( index );
		} );
		event( "start", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< FullgameScreen* >( context )->select_start( index );
		} );
		event( "play", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->play( );
		} );
		event( "practice", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->practice( );
		} );
		event( "resume", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->resume( );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->close( );
		} );
		// the card's tabs: board(0) the category's runs, board(1) its board.
		event( "board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t shown{ };
			if( argument_number( arguments, count, shown ) )
				static_cast< FullgameScreen* >( context )->show_board( shown != 0 );
		} );
		event( "watch_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< FullgameScreen* >( context )->watch_run( row );
		} );
		event( "watch_video", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< FullgameScreen* >( context )->watch_video( row );
		} );
		event( "open_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< FullgameScreen* >( context )->open_run( row );
		} );
		event( "practise_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< FullgameScreen* >( context )->practise_run( row );
		} );
		event( "scroll_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t first{ };
			if( argument_number( arguments, count, first ) )
				static_cast< FullgameScreen* >( context )->scroll_board( first );
		} );
		event( "retry_board", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->retry_board( );
		} );
		event( "practise_partner", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->practise_partner( );
		} );
		event( "cancel_download", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->cancel_download( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< FullgameScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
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
	void FullgameScreen::show_board( bool shown ) {
		if( shown && !m_board.m_offered )
			return;

		m_board_shown = shown;
		if( shown )
			m_board_category.clear( );
		refresh( );
	}

	void FullgameScreen::set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept {
		m_board_transport         = transport;
		m_board_transport_context = context;
	}

	void FullgameScreen::set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept {
		m_demo_transport         = transport;
		m_demo_transport_context = context;
	}

	// the selected category's board, unless it is the one shown or asked
	// for. the boards' worker starts the first time.
	void FullgameScreen::request_board( ) {
		const category_t& category = current( );
		if( m_board_category == category.m_id )
			return;

		if( !m_speedrun.installed( ) ) {
			if( m_board_transport )
				m_speedrun.set_transport( m_board_transport, m_board_transport_context );
			m_speedrun.install( m_user_data.c_str( ) );
		}

		// a new board: no slot holds a run, and the list starts at the top.
		m_board_category = category.m_id;
		m_runs.clear( );
		m_pages = { };
		for( board_row_t& row : m_board.m_rows )
			row.m_run = -1;
		m_board.m_count     = 0;
		m_board.m_head[ 0 ] = '\0';
		m_window.m_first    = 0;
		m_window.m_capacity = static_cast< std::int32_t >( board_window_rows );
		m_window.m_jump     = 0;
		++m_window.m_serial;
		ask_page( speedrun::board_top );
		m_board.m_loading = m_pages.m_asking;
		copy_text( m_board.m_note, m_board.m_loading ? "Loading the board\xE2\x80\xA6" : "The board couldn't load" );
		show_more( );
	}

	void FullgameScreen::ask_page( std::int32_t top ) {
		m_board_request  = m_speedrun.board( m_board_category.c_str( ), top );
		m_pages.m_asking = m_board_request != speedrun::invalid_request;
		m_pages.m_failed = !m_pages.m_asking;
	}

	// the loading row under the runs: while a page after the first is out
	// or failed. it keeps its row while it fades out under the new runs.
	void FullgameScreen::show_more( ) {
		const bool more = !m_runs.empty( ) && ( m_pages.m_asking || m_pages.m_failed );
		if( more && !m_board.m_more )
			m_board.m_more_row = static_cast< std::int32_t >( m_runs.size( ) );
		m_board.m_more        = more;
		m_board.m_more_failed = m_pages.m_failed;
		m_window.m_total      = static_cast< std::int32_t >( m_runs.size( ) ) + ( more ? 1 : 0 );
	}

	void FullgameScreen::scroll_board( std::int32_t first ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( total == 0 )
			return;

		m_window.m_first = std::clamp( first, 0, std::max( 0, total - m_window.m_capacity ) );
		m_board.m_count = fill_board_window( m_runs, m_window.m_first, m_board.m_rows.data( ), m_board.m_rows.size( ) );
		if( const std::int32_t top = next_page( m_pages, m_runs.size( ),
		                                        m_window.m_first + static_cast< std::int32_t >( m_board.m_count ) ) )
			ask_page( top );
		show_more( );
		publish_rows( );
	}

	void FullgameScreen::jump_board( std::int32_t row ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( row < 0 || row >= total )
			return;

		m_window.m_jump = row;
		++m_window.m_serial;
		scroll_board( row_window_around( total, m_window.m_capacity, row ) );
	}

	void FullgameScreen::retry_board( ) {
		if( const std::int32_t top = retry_page( m_pages ) )
			ask_page( top );
		show_more( );
		publish_rows( );
	}

	// a scroll changes the rows, the window and the loading row only: the
	// rest of the screen's model isn't read again.
	void FullgameScreen::publish_rows( ) {
		if( !m_sources.m_ui || m_model == invalid_model )
			return;

		for( const char* name : { "board_rows", "board_window", "board_more", "board_more_failed", "board_more_row" } )
			m_sources.m_ui->dirty( m_model, name );
	}

	// the answer to the board asked for; older answers are dropped.
	bool FullgameScreen::poll_board( ) {
		if( !m_speedrun.installed( ) )
			return false;

		bool               changed = false;
		speedrun::result_t result;
		while( m_speedrun.take_result( result ) ) {
			if( result.m_id != m_board_request )
				continue;

			// a later page appends; only the first sets the notes.
			const bool first  = m_pages.m_top == 0;
			const bool loaded = result.m_status == speedrun::status_t::ok ||
			                    result.m_status == speedrun::status_t::stale;
			m_board_request   = speedrun::invalid_request;
			m_board.m_loading = false;
			changed           = true;
			take_page( m_pages, loaded ? &result.m_runs : nullptr, m_runs );
			m_board.m_count = fill_board_window( m_runs, m_window.m_first, m_board.m_rows.data( ),
			                                     m_board.m_rows.size( ) );
			format_board_head( m_runs.size( ), m_board.m_head, sizeof( m_board.m_head ) );
			show_more( );
			if( !first )
				continue;

			if( loaded ) {
				m_board.m_note[ 0 ] = '\0';
				if( result.m_status == speedrun::status_t::stale ) {
					char ago[ 32 ]{ };
					display::format_ago( static_cast< std::int64_t >( std::time( nullptr ) ) - result.m_fetched_at, ago,
					                     sizeof( ago ) );
					std::snprintf( m_board.m_note, sizeof( m_board.m_note ), "Offline \xC2\xB7 last loaded %s", ago );
				}
			} else {
				m_board.m_head[ 0 ] = '\0';
				copy_text( m_board.m_note, result.m_status == speedrun::status_t::offline
				                               ? "speedrun.com couldn't be reached"
				                               : "speedrun.com's answer couldn't be read" );
			}
		}
		return changed;
	}

	const speedrun::run_t* FullgameScreen::row_run( std::int32_t row ) const noexcept {
		return row >= 0 && static_cast< std::size_t >( row ) < m_runs.size( )
		           ? &m_runs[ static_cast< std::size_t >( row ) ]
		           : nullptr;
	}

	bool FullgameScreen::watch_run( std::int32_t row ) {
		if( !m_sources.m_actions.m_play_demo ) {
			notice( "Demos can't play here" );
			return false;
		}
		return start_fetch( row, after_fetch_t::watch );
	}

	bool FullgameScreen::watch_video( std::int32_t row ) {
		const speedrun::run_t* run = row_run( row );
		if( !run || run->m_videos.empty( ) || !m_sources.m_actions.m_open_url )
			return false;

		return m_sources.m_actions.m_open_url( m_sources.m_actions.m_context, run->m_videos.front( ).c_str( ) );
	}

	bool FullgameScreen::open_run( std::int32_t row ) {
		const speedrun::run_t* run = row_run( row );
		if( !run || run->m_weblink.empty( ) || !m_sources.m_actions.m_open_url )
			return false;

		return m_sources.m_actions.m_open_url( m_sources.m_actions.m_context, run->m_weblink.c_str( ) );
	}

	bool FullgameScreen::practise_run( std::int32_t row ) {
		return m_board.m_can_practise_run && start_fetch( row, after_fetch_t::practise );
	}

	bool FullgameScreen::practise_partner( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		return m_board.m_can_practise_partner && actions.m_practise_partner( actions.m_context );
	}

	// the run's demos on a thread of their own; poll_fetch picks up the
	// result on the game thread.
	bool FullgameScreen::start_fetch( std::int32_t row, after_fetch_t after ) {
		const speedrun::run_t* run = row_run( row );
		if( !run )
			return false;
		if( m_fetching ) {
			notice( "A run's demos are downloading already" );
			return false;
		}

		const board_row_t shown = board_row( *run, row );
		if( shown.m_demos != static_cast< std::int32_t >( demo_links_t::downloadable ) ) {
			notice( shown.m_demos_note );
			return false;
		}

		// a thread a cancelled download left is done with by now, or ends soon.
		if( m_fetch.joinable( ) )
			m_fetch.join( );

		m_fetch_run      = *run;
		m_fetch_root     = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_fetch_category = &current( );
		m_fetch_result   = { };
		m_after          = after;
		m_fetch_done.store( false );
		m_fetch_cancel.store( false );
		m_fetch_bytes.store( 0 );
		m_fetch_total.store( 0 );
		m_shown_percent            = -1;
		m_fetching                 = true;
		m_board.m_downloading      = true;
		m_board.m_download_percent = 0;
		copy_text( m_board.m_download, "Downloading the run's demos" );

		m_fetch = std::thread( [ this ] {
			run_demos::options_t options{ };
			options.m_user_data         = m_user_data.c_str( );
			options.m_user_agent        = m_user_agent.c_str( );
			options.m_transport         = m_demo_transport;
			options.m_transport_context = m_demo_transport_context;
			options.m_cancel            = &m_fetch_cancel;
			options.m_progress          = []( void* context, std::uint64_t received, std::uint64_t total ) {
                auto* screen = static_cast< FullgameScreen* >( context );
                screen->m_fetch_bytes.store( received, std::memory_order_relaxed );
                screen->m_fetch_total.store( total, std::memory_order_relaxed );
                return !screen->m_fetch_cancel.load( std::memory_order_relaxed );
			};
			options.m_progress_context = this;
			run_demos::fetch( m_fetch_run, options, m_fetch_result );
			// what Watch plays, and where the run starts and ends in it.
			if( m_after == after_fetch_t::watch && !m_fetch_cancel.load( std::memory_order_relaxed ) ) {
				// the board's time, in ticks, ends the run where the board does.
				const double board_ticks = static_cast< double >( m_fetch_run.m_time_ms ) / 1000.0 /
				                           default_interval_per_tick;
				m_fetch_paths  = watch_paths( m_fetch_result.m_demos );
				m_fetch_bounds = watch_bounds(
				    *m_fetch_category, m_fetch_paths, m_fetch_root,
				    m_fetch_run.m_time_ms > 0 ? static_cast< std::int32_t >( std::llround( board_ticks ) ) : no_time );
			}
			m_fetch_done.store( true, std::memory_order_release );
		} );
		publish( );
		return true;
	}

	// the download's progress while it runs, its result once it is done.
	// the text changes only with the percent shown.
	bool FullgameScreen::poll_fetch( ) {
		if( !m_fetching )
			return false;
		if( m_fetch_done.load( std::memory_order_acquire ) ) {
			finish_fetch( );
			return true;
		}

		const std::uint64_t total = m_fetch_total.load( std::memory_order_relaxed );
		const std::uint64_t bytes = m_fetch_bytes.load( std::memory_order_relaxed );
		const std::int32_t  percent =
            total > 0 ? static_cast< std::int32_t >( ( bytes < total ? bytes : total ) * 100 / total ) : 0;
		if( percent == m_shown_percent )
			return false;

		m_shown_percent            = percent;
		m_board.m_download_percent = percent;
		if( total > 0 )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "Downloading the run's demos \xC2\xB7 %d%%", static_cast< int >( percent ) );
		return true;
	}

	void FullgameScreen::finish_fetch( ) {
		if( m_fetch.joinable( ) )
			m_fetch.join( );
		m_fetching              = false;
		m_board.m_downloading   = false;
		m_board.m_download[ 0 ] = '\0';

		const run_demos::result_t& result = m_fetch_result;
		if( m_fetch_cancel.load( std::memory_order_relaxed ) || result.m_status == run_demos::status_t::cancelled )
			return;
		if( result.m_demos.empty( ) ) {
			const char* reason = result.m_problems.empty( ) ? "the links held no demos"
			                                                : result.m_problems.front( ).m_reason.c_str( );
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "The run's demos couldn't be downloaded: %s", reason );
			notice( m_board.m_download );
			return;
		}
		if( result.m_status == run_demos::status_t::partial )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "%u demos; some of the run's links couldn't be fetched",
			               static_cast< unsigned >( result.m_demos.size( ) ) );

		const fullgame_actions_t& actions = m_sources.m_actions;
		if( m_after == after_fetch_t::practise ) {
			// the partner set takes every demo: both robots where the run has them.
			std::vector< std::string > paths;
			for( const run_demos::demo_t& demo : result.m_demos )
				paths.push_back( demo.m_path );
			if( !actions.m_practise_run ||
			    !actions.m_practise_run( actions.m_context, m_fetch_run.m_id.c_str( ), paths ) )
				notice( "The recorded partner couldn't start with this run" );
			return;
		}

		// the row of the run, for its title; the board may have reloaded.
		std::string title = m_fetch_run.m_id;
		for( std::size_t row = 0; row < m_runs.size( ); ++row ) {
			if( m_runs[ row ].m_id == m_fetch_run.m_id )
				title = run_title( board_row( m_runs[ row ], static_cast< std::int32_t >( row ) ) );
		}
		if( !watch_list( m_fetch_paths, title.c_str( ), m_fetch_bounds ) )
			notice( "The run's demos couldn't play" );
	}

	bool FullgameScreen::watch_list( const std::vector< std::string >& paths, const char* title,
	                                 const watch_bounds_t& bounds ) {
		if( !m_watch.play_list( paths, title ) )
			return false;
		if( m_sources.m_timer )
			m_sources.m_timer->watch( &watched_run, this, bounds );
		return true;
	}

	void FullgameScreen::cancel_download( ) {
		if( !m_fetching )
			return;

		m_fetch_cancel.store( true, std::memory_order_relaxed );
		copy_text( m_board.m_download, "Stopping the download\xE2\x80\xA6" );
		publish( );
	}

	// waits for the download's thread: only when the screen goes away.
	void FullgameScreen::stop_fetch( ) {
		m_fetch_cancel.store( true, std::memory_order_relaxed );
		if( m_fetch.joinable( ) )
			m_fetch.join( );
		m_fetching            = false;
		m_board.m_downloading = false;
	}

	bool FullgameScreen::play_watched( void* context, const char* path, const char* title ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_play_demo && actions.m_play_demo( actions.m_context, path, title );
	}

	std::uint32_t FullgameScreen::watch_ends( void* context ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_demo_ends ? actions.m_demo_ends( actions.m_context ) : 0;
	}

	std::int32_t FullgameScreen::watched_tick( void* context ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_demo_tick ? actions.m_demo_tick( actions.m_context ) : 0;
	}

	bool FullgameScreen::watched_run( void* context, watched_t& run ) {
		const boards::DemoWatch& watch = static_cast< FullgameScreen* >( context )->m_watch;
		run                            = { watch.list_index( ), watched_tick( context ) };
		return watch.waiting( ) && watch.list_size( ) > 0;
	}

	// back from the run's demos: the screen, on the board it played from.
	void FullgameScreen::watch_back( void* context ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( screen->open( ) )
			screen->show_board( true );
	}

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
		changed      = screen->poll_fetch( ) || changed;
		if( changed )
			screen->publish( );
	}
}
