#include "fullgame_screen.h"

#include "game_maps.h"
#include "display_format.h"
#include "screen_input.h"
#include "text.h"

#include <chrono>
#include <cstdio>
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

		const ui_field_t save_fields[]{
		    { "index", ui_value_t::integer, offsetof( save_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( save_row_t, m_name ), sizeof( save_row_t::m_name ) },
		    { "ready", ui_value_t::toggle, offsetof( save_row_t, m_ready ), 0 },
		    { "status", ui_value_t::text, offsetof( save_row_t, m_status ), sizeof( save_row_t::m_status ) },
		    { "own", ui_value_t::toggle, offsetof( save_row_t, m_own ), 0 },
		    { "busy", ui_value_t::toggle, offsetof( save_row_t, m_busy ), 0 },
		};

		// what a finished copy tells the player.
		const char* import_text( import_result_t result ) noexcept {
			switch( result ) {
			case import_result_t::copied:
				return "Your save is set up as the run's start";
			case import_result_t::not_a_save:
				return "That file isn't a Portal 2 save";
			case import_result_t::other_map:
				return "That save isn't on the first map, so a run can't start from it";
			case import_result_t::unwritable:
				return "The client couldn't write the save into its folder";
			default:
				return "Your save couldn't be read";
			}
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
					if( category.m_experimental == late && offered( category, experimental ) && category_group( category ) == group )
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
					holds = cm::in_chapter( maps[ index ], chapter ) && std::strcmp( maps[ index ].m_file, category.m_first_map ) == 0;
				if( !holds )
					continue;

				for( std::size_t index = 0; index < game_map_count; ++index ) {
					if( cm::in_chapter( maps[ index ], chapter ) && chamber_picture( maps[ index ].m_file, picture, sizeof( picture ) ) )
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
		for( fs::recursive_directory_iterator it{ fs::u8path( folder ), options, error }, end; !error && it != end; it.increment( error ) ) {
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

	group_t category_group( const category_t& category ) noexcept {
		if( category.m_coop )
			return std::strcmp( category.m_first_map, coop_start.m_map ) == 0 ? group_t::full_game : group_t::courses;

		const bool to_the_end = category.m_end_count > 0 && std::strcmp( category.m_ends[ category.m_end_count - 1 ].m_map, sp_end.m_map ) == 0;
		return category.m_start_choice && to_the_end ? group_t::full_game : group_t::chapters;
	}

	void build_menu_view( const Store& store, const category_t& current, bool experimental, const start_choice_t& start, const run_saves_t& found, const own_saves_t& own,
	                      const save_work_t& work, const save_t& save, menu_view_t& view ) {
		view            = { };
		view.m_category = -1;
		view.m_group    = static_cast< std::int32_t >( category_group( current ) );
		char key[ max_store_category ]{ };
		for_each_in_group( category_group( current ), experimental, [ & ]( std::size_t index ) {
			const category_t& category = categories[ index ];
			category_row_t&   row      = view.m_categories[ view.m_category_count++ ];
			row.m_index                = static_cast< std::int32_t >( index );
			copy_text( row.m_name, category.m_name );

			store_category( category, key, sizeof( key ) );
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
			const std::size_t                       gold_count  = store.gold_splits( category.m_first_map, key, golds.data( ), golds.size( ) );
			const std::int32_t                      sum_of_best = timer::sum_of_best( golds.data( ), gold_count );
			view.m_has_sum_of_best                              = sum_of_best != no_time;
			display::format_time( sum_of_best, view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		} );

		// single player's start: every choice, a save's only once the client
		// has it; each save with how it is set up.
		view.m_start_choice = current.m_start_choice;
		view.m_start        = static_cast< std::int32_t >( &start - start_choices );
		for( std::size_t index = 0; index < start_choice_count; ++index ) {
			const start_choice_t& choice = start_choices[ index ];
			start_row_t&          row    = view.m_starts[ view.m_start_count++ ];
			row.m_index                  = static_cast< std::int32_t >( index );
			row.m_available              = found[ index ].m_found;
			copy_text( row.m_name, choice.m_name );
			if( !choice.m_save )
				continue;

			save_row_t& entry = view.m_saves[ view.m_save_count++ ];
			entry.m_index     = row.m_index;
			entry.m_ready     = found[ index ].m_found;
			entry.m_own       = own[ index ].m_found;
			entry.m_busy      = work.m_copying >= 0 || work.m_making >= 0;
			copy_text( entry.m_name, choice.m_name );
			char ago[ 32 ]{ };
			if( work.m_copying == row.m_index ) {
				copy_text( entry.m_status, "Copying your save\xE2\x80\xA6" );
			} else if( work.m_making == row.m_index ) {
				copy_text( entry.m_status, "Play the intro: it saves before the run's start." );
			} else if( entry.m_ready ) {
				display::format_ago( found[ index ].m_age_seconds, ago, sizeof( ago ) );
				std::snprintf( entry.m_status, sizeof( entry.m_status ), "Made %s", ago );
			} else if( entry.m_own ) {
				display::format_ago( own[ index ].m_age_seconds, ago, sizeof( ago ) );
				std::snprintf( entry.m_status, sizeof( entry.m_status ), "Not set up. Your game has one, made %s.", ago );
			} else {
				copy_text( entry.m_status, "Not set up yet. Make one in a new game." );
			}
		}

		// Solo Co-op runs need splitscreen starts (#401).
		view.m_playable = current.m_session != session_t::splitscreen;
		if( !view.m_playable )
			copy_text( view.m_unavailable, solo_unavailable_text );

		// Continue: the newest save, and how old it is.
		view.m_has_continue = save.m_found;
		if( save.m_found ) {
			char ago[ 32 ]{ };
			display::format_ago( save.m_age_seconds, ago, sizeof( ago ) );
			std::snprintf( view.m_continue, sizeof( view.m_continue ), "%s \xC2\xB7 %s", save.m_name, ago );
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
		m_sources   = sources;
		m_saves     = sources.m_saves ? sources.m_saves : "";
		m_run_saves = sources.m_run_saves ? sources.m_run_saves : "";

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		const auto list = [ & ]( const char* name, const ui_field_t* fields, std::size_t field_count, const void* rows, std::size_t row_size, const std::size_t* count ) {
			return ui.bind_list( m_model, name, fields, field_count, rows, row_size, count );
		};
		menu_view_t& view  = m_view;
		bool         bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) && text( "name", view.m_name, sizeof( view.m_name ) ) &&
		             text( "pb", view.m_pb, sizeof( view.m_pb ) ) && text( "sum_of_best", view.m_sum_of_best, sizeof( view.m_sum_of_best ) ) &&
		             ui.bind_toggle( m_model, "has_pb", &view.m_has_pb ) && ui.bind_toggle( m_model, "has_sum_of_best", &view.m_has_sum_of_best ) &&
		             ui.bind_integer( m_model, "attempts", &view.m_attempts ) && ui.bind_integer( m_model, "category", &view.m_category ) &&
		             ui.bind_integer( m_model, "group", &view.m_group ) && ui.bind_toggle( m_model, "start_choice", &view.m_start_choice ) &&
		             ui.bind_integer( m_model, "start", &view.m_start ) && ui.bind_toggle( m_model, "playable", &view.m_playable ) &&
		             text( "unavailable", view.m_unavailable, sizeof( view.m_unavailable ) ) && ui.bind_toggle( m_model, "has_continue", &view.m_has_continue ) &&
		             text( "continue", view.m_continue, sizeof( view.m_continue ) ) &&
		             list( "categories", category_fields, sizeof( category_fields ) / sizeof( category_fields[ 0 ] ), view.m_categories.data( ), sizeof( category_row_t ),
		                   &view.m_category_count ) &&
		             list( "starts", start_fields, sizeof( start_fields ) / sizeof( start_fields[ 0 ] ), view.m_starts.data( ), sizeof( start_row_t ), &view.m_start_count ) &&
		             list( "saves", save_fields, sizeof( save_fields ) / sizeof( save_fields[ 0 ] ), view.m_saves.data( ), sizeof( save_row_t ), &view.m_save_count );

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
		event( "use_save", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< FullgameScreen* >( context )->use_save( index );
		} );
		event( "make_save", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< FullgameScreen* >( context )->make_save( index );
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
		// a copy under way finishes first: it only touches files.
		if( m_copy.joinable( ) )
			m_copy.join( );
		m_copying = -1;
		m_copy_result.store( -1, std::memory_order_relaxed );
		m_making   = -1;
		m_save_due = false;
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

	const category_t& FullgameScreen::current( ) const noexcept {
		// the timer's own setting, so both always agree.
		const Config*      config   = m_sources.m_config;
		const setting_id_t setting  = config ? config->find( category_setting ) : invalid_setting;
		const category_t*  category = setting != invalid_setting ? find_category( config->text( setting ), experimental( ) ) : nullptr;
		return category ? *category : categories[ 0 ];
	}

	const start_choice_t& FullgameScreen::start( ) const noexcept {
		const Config*         config  = m_sources.m_config;
		const setting_id_t    setting = config ? config->find( start_setting ) : invalid_setting;
		const start_choice_t* choice  = setting != invalid_setting ? find_start_choice( config->text( setting ) ) : nullptr;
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

		// the save folders are read once per opening; a copy that finished
		// while it was closed reports now.
		m_save  = newest_save( m_saves.c_str( ) );
		m_found = find_run_saves( m_run_saves.c_str( ) );
		m_own   = find_own_saves( m_saves.c_str( ) );
		finish_copy( );
		refresh( );
		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void FullgameScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	void FullgameScreen::set_badge( const char* text, bool legal ) {
		if( m_badge.set( text, legal ) )
			publish( );
	}

	void FullgameScreen::refresh( ) {
		const category_t& category = current( );
		if( m_sources.m_store )
			build_menu_view( *m_sources.m_store, category, experimental( ), start( ), m_found, m_own, { m_copying, m_making }, m_save, m_view );
		m_backdrop.select( category_picture_map( category ) );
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

		if( config->set_text( setting, categories[ index ].m_id ) )
			config->save( );
		refresh( );
	}

	// the start is the fullgame timer's setting too.
	bool FullgameScreen::select_start( std::int32_t index ) {
		Config*            config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( start_setting ) : invalid_setting;
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count || setting == invalid_setting )
			return false;
		if( !m_found[ static_cast< std::size_t >( index ) ].m_found ) {
			notice( save_missing_text );
			return false;
		}

		if( config->set_text( setting, start_choices[ index ].m_id ) )
			config->save( );
		refresh( );

		return true;
	}

	// the game's save folder is only read: the worker copies the file the
	// list found into the client's folder, after checking it.
	bool FullgameScreen::use_save( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count || !start_choices[ index ].m_save || copying( ) || m_making >= 0 )
			return false;

		const own_save_t& own = m_own[ static_cast< std::size_t >( index ) ];
		if( !own.m_found || m_run_saves.empty( ) ) {
			notice( "Your game's saves have none of these" );
			return false;
		}

		if( m_copy.joinable( ) )
			m_copy.join( );
		m_copying = index;
		m_copy_result.store( -1, std::memory_order_relaxed );
		m_copy = std::thread{ [ this, source = own.m_path, run_saves = m_run_saves, name = std::string{ start_choices[ index ].m_save } ] {
			const import_result_t result = import_save( source, run_saves.c_str( ), name.c_str( ) );
			m_copy_result.store( static_cast< std::int32_t >( result ), std::memory_order_release );
		} };
		refresh( );

		return true;
	}

	// on the game thread, once the worker is done: the save becomes the
	// start when it was copied.
	void FullgameScreen::finish_copy( ) {
		const std::int32_t result = m_copy_result.load( std::memory_order_acquire );
		if( m_copying < 0 || result < 0 )
			return;

		m_copy.join( );
		const std::int32_t index = m_copying;
		m_copying                = -1;
		m_copy_result.store( -1, std::memory_order_relaxed );
		m_found           = find_run_saves( m_run_saves.c_str( ) );
		const auto copied = static_cast< import_result_t >( result );
		if( copied == import_result_t::copied )
			select_start( index );
		refresh( );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( import_text( copied ), copied == import_result_t::copied ? toast_t::success : toast_t::warning );
	}

	// a new game in the current mode, as New game's Play starts it; the save
	// point's input then asks for the save (on_input), made between frames.
	bool FullgameScreen::make_save( std::int32_t index ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		Events*                   events  = m_sources.m_events;
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count || !start_choices[ index ].m_save || copying( ) || m_making >= 0 )
			return false;
		if( !events || !actions.m_save || m_run_saves.empty( ) ) {
			notice( "The client can't make run saves in this game" );
			return false;
		}

		events->add_listener< entity_input_event_t >( &on_input, this );
		events->add_listener< map_loaded_event_t >( &on_map, this );
		m_making   = index;
		m_save_due = false;
		if( !actions.m_start || !actions.m_start( actions.m_context, run_save_map, false ) ) {
			stop_making( "The new game couldn't start", toast_t::warning );
			return false;
		}
		refresh( );

		return true;
	}

	void FullgameScreen::stop_making( const char* text, toast_t kind ) {
		if( Events* events = m_sources.m_events ) {
			events->remove_listener< entity_input_event_t >( &on_input, this );
			events->remove_listener< map_loaded_event_t >( &on_map, this );
			events->remove_listener< frame_event_t >( &on_save_frame, this );
		}
		m_making   = -1;
		m_save_due = false;
		refresh( );
		if( text && m_sources.m_ui )
			m_sources.m_ui->toast( text, kind );
	}

	// the save point asks for the save on the next frame, outside the
	// entity I/O that fired it; the run's own start coming first means the
	// game was past the point (a later save loaded).
	void FullgameScreen::on_input( void* context, const entity_input_event_t& event ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( screen->m_making < 0 || screen->m_save_due )
			return;

		const auto index = static_cast< std::size_t >( screen->m_making );
		if( input_matches( save_points[ index ], event.m_target_name, event.m_input_name, event.m_parameter ) ) {
			screen->m_save_due = screen->m_sources.m_events->add_listener< frame_event_t >( &on_save_frame, screen );
			if( !screen->m_save_due )
				screen->stop_making( "The save couldn't be made", toast_t::warning );
		} else if( input_matches( start_choices[ index ].m_rule, event.m_target_name, event.m_input_name, event.m_parameter ) ) {
			screen->stop_making( "The game was past the point the save is made at; nothing was saved", toast_t::warning );
		}
	}

	// another map: the new game was left.
	void FullgameScreen::on_map( void* context, const map_loaded_event_t& event ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( event.m_map && !equal_without_case( event.m_map, run_save_map ) )
			screen->stop_making( "Another map loaded, so no save was made", toast_t::warning );
	}

	void FullgameScreen::on_save_frame( void* context, const frame_event_t& ) {
		auto*                     screen  = static_cast< FullgameScreen* >( context );
		const fullgame_actions_t& actions = screen->m_sources.m_actions;
		const std::int32_t        index   = screen->m_making;
		if( index < 0 )
			return;

		const start_choice_t& choice = start_choices[ index ];
		if( !actions.m_save || !actions.m_save( actions.m_context, choice.m_save ) ) {
			screen->stop_making( "The save couldn't be made", toast_t::warning );
			return;
		}

		// the game writes it in the background: the start follows it now,
		// and the screen finds the file when it next opens.
		Config*            config  = screen->m_sources.m_config;
		const setting_id_t setting = config ? config->find( start_setting ) : invalid_setting;
		if( setting != invalid_setting && config->set_text( setting, choice.m_id ) )
			config->save( );
		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "%s made. Runs start from it now", choice.m_name );
		screen->stop_making( text, toast_t::success );
	}

	// how the category's run begins (start_plan): a coop map never starts
	// alone (#390), the coop lobby plays it as a campaign run or says why
	// it can't; a save loads; any other map starts.
	bool FullgameScreen::launch( bool practice ) {
		const fullgame_actions_t& actions  = m_sources.m_actions;
		const category_t&         category = current( );
		const start_choice_t&     choice   = start( );
		if( category.m_session == session_t::splitscreen ) {
			notice( solo_unavailable_text );
			return false;
		}
		if( category.m_start_choice && choice.m_save ) {
			// the save may have come or gone since the screen opened, or it
			// never did (the tests' console command).
			m_found = find_run_saves( m_run_saves.c_str( ) );
			refresh( );
			if( !m_found[ static_cast< std::size_t >( &choice - start_choices ) ].m_found ) {
				notice( save_missing_text );
				return false;
			}
		}

		const start_plan_t plan = start_plan( category, choice );
		if( plan.m_save ) {
			if( actions.m_load && actions.m_load( actions.m_context, plan.m_save, practice ) )
				return true;

			notice( "The save couldn't load" );
			return false;
		}
		if( plan.m_session == session_t::coop ) {
			if( actions.m_coop_lobby && actions.m_coop_lobby( actions.m_context, plan.m_map, category.m_name, practice ) )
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
		case ui_key::escape:
			close( );
			break;
		default:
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

		screen->finish_copy( );
		if( screen->m_backdrop.tick( event.m_frame_time ) )
			screen->publish( );
	}
}
