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

		const ui_field_t tab_fields[]{
		    { "index", ui_value_t::integer, offsetof( cm::chapter_tab_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( cm::chapter_tab_t, m_label ), sizeof( cm::chapter_tab_t::m_label ) },
		};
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

	void build_menu_view( const Store& store, const category_t& current, bool experimental, const save_t& save, menu_view_t& view ) {
		view            = { };
		view.m_category = -1;
		char key[ max_store_category ]{ };
		for( std::size_t index = 0; index < category_count; ++index ) {
			const category_t& category = categories[ index ];
			if( category.m_experimental && !experimental && &category != &current )
				continue;

			category_row_t& row = view.m_categories[ view.m_category_count++ ];
			row.m_index         = static_cast< std::int32_t >( index );
			copy_text( row.m_name, category.m_name );

			store_category( category, key, sizeof( key ) );
			chamber_stats_t stats{ };
			store.chamber( category.m_first_map, key, stats );
			char pb[ 16 ]{ };
			timer::format_time( stats.m_pb_ticks, pb, sizeof( pb ) );
			if( stats.m_pb_ticks == no_time )
				copy_text( row.m_pb, "No PB yet" );
			else
				std::snprintf( row.m_pb, sizeof( row.m_pb ), "PB %s", pb );

			if( &category != &current )
				continue;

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
		}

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

	const char* chapter_first_map( std::size_t chapter ) noexcept {
		if( chapter >= cm::chapter_count )
			return nullptr;

		const cm_map_t* maps = game_maps( );
		for( std::size_t index = 0; index < game_map_count; ++index ) {
			if( cm::in_chapter( maps[ index ], chapter ) )
				return maps[ index ].m_file;
		}

		return nullptr;
	}

	namespace {
		// the chapter's first chamber with a picture: a chapter may open on
		// a map without one (a transition). null without any.
		const char* chapter_picture_map( std::size_t chapter ) noexcept {
			if( chapter >= cm::chapter_count )
				return nullptr;

			const cm_map_t* maps = game_maps( );
			char            picture[ 48 ];
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( cm::in_chapter( maps[ index ], chapter ) && chamber_picture( maps[ index ].m_file, picture, sizeof( picture ) ) )
					return maps[ index ].m_file;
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
		m_sources = sources;
		m_saves   = sources.m_saves ? sources.m_saves : "";

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		menu_view_t& view  = m_view;
		bool         bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) && text( "name", view.m_name, sizeof( view.m_name ) ) &&
		             text( "pb", view.m_pb, sizeof( view.m_pb ) ) && text( "sum_of_best", view.m_sum_of_best, sizeof( view.m_sum_of_best ) ) &&
		             ui.bind_toggle( m_model, "has_pb", &view.m_has_pb ) && ui.bind_toggle( m_model, "has_sum_of_best", &view.m_has_sum_of_best ) &&
		             ui.bind_integer( m_model, "attempts", &view.m_attempts ) && ui.bind_integer( m_model, "category", &view.m_category ) &&
		             ui.bind_toggle( m_model, "has_continue", &view.m_has_continue ) && text( "continue", view.m_continue, sizeof( view.m_continue ) ) &&
		             ui.bind_integer( m_model, "chapter", &m_chapter ) &&
		             ui.bind_list( m_model, "categories", category_fields, sizeof( category_fields ) / sizeof( category_fields[ 0 ] ), view.m_categories.data( ),
		                           sizeof( category_row_t ), &view.m_category_count ) &&
		             ui.bind_list( m_model, "chapters", tab_fields, sizeof( tab_fields ) / sizeof( tab_fields[ 0 ] ), m_tabs.data( ), sizeof( cm::chapter_tab_t ), &m_tab_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "category", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< FullgameScreen* >( context )->select_category( index );
		} );
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) )
				static_cast< FullgameScreen* >( context )->select_chapter( chapter );
		} );
		event( "play_chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) )
				static_cast< FullgameScreen* >( context )->play_chapter( chapter );
		} );
		event( "new_game", []( void* context, const char* const*, std::size_t ) {
			static_cast< FullgameScreen* >( context )->new_game( );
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

	bool FullgameScreen::experimental( ) const noexcept {
		const Config*      config  = m_sources.m_config;
		const setting_id_t setting = config ? config->find( experimental_setting ) : invalid_setting;
		return setting != invalid_setting && config->toggle( setting );
	}

	bool FullgameScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// the save folder is read once per opening.
		m_save = newest_save( m_saves.c_str( ) );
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
			build_menu_view( *m_sources.m_store, category, experimental( ), m_save, m_view );

		// the chapters of the category's mode; the selection stays in it.
		std::array< cm::chapter_tab_t, cm::chapter_count > all{ };
		cm::build_tabs( all );
		const cm_mode_t mode = category.m_coop ? cm_mode_t::coop : cm_mode_t::single_player;
		m_tab_count          = 0;
		for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
			if( cm_chapters[ chapter ].m_mode == mode )
				m_tabs[ m_tab_count++ ] = all[ chapter ];
		}
		if( m_tab_count > 0 && cm_chapters[ static_cast< std::size_t >( m_chapter ) ].m_mode != mode )
			m_chapter = m_tabs[ 0 ].m_index;
		show_chapter( );
		publish( );
	}

	void FullgameScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// the selected chapter's picture behind the screen.
	void FullgameScreen::show_chapter( ) {
		m_backdrop.select( m_chapter >= 0 ? chapter_picture_map( static_cast< std::size_t >( m_chapter ) ) : nullptr );
	}

	void FullgameScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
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

	void FullgameScreen::select_chapter( std::int32_t chapter ) {
		for( std::size_t tab = 0; tab < m_tab_count; ++tab ) {
			if( m_tabs[ tab ].m_index == chapter ) {
				m_chapter = chapter;
				show_chapter( );
				publish( );
				return;
			}
		}
	}

	// a coop map never starts alone (#390): the coop lobby plays it as a
	// campaign run, or says why it can't.
	bool FullgameScreen::start( const char* map, bool practice, const char* failed ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		if( map && cm::coop_map( map ) ) {
			if( actions.m_coop_lobby && actions.m_coop_lobby( actions.m_context, map, current( ).m_name, practice ) )
				return true;

			notice( cm::lobby_unavailable_text );
			return false;
		}
		if( !map || !actions.m_start || !actions.m_start( actions.m_context, map, practice ) ) {
			notice( failed );
			return false;
		}

		return true;
	}

	bool FullgameScreen::new_game( ) {
		return start( current( ).m_first_map, false, "The new game couldn't start" );
	}

	bool FullgameScreen::resume( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		if( !m_save.m_found ) {
			notice( "No save to continue yet" );
			return false;
		}
		if( !actions.m_load || !actions.m_load( actions.m_context, m_save.m_name ) ) {
			notice( "The save couldn't load" );
			return false;
		}

		return true;
	}

	// a chapter is practice, never a timed run.
	bool FullgameScreen::play_chapter( std::int32_t chapter ) {
		return start( chapter >= 0 ? chapter_first_map( static_cast< std::size_t >( chapter ) ) : nullptr, true, "The chapter couldn't start" );
	}

	void FullgameScreen::key( std::int32_t key ) {
		std::int32_t row = 0;
		while( static_cast< std::size_t >( row ) < m_view.m_category_count && m_view.m_categories[ static_cast< std::size_t >( row ) ].m_index != m_view.m_category )
			++row;
		std::int32_t tab = 0;
		while( static_cast< std::size_t >( tab ) < m_tab_count && m_tabs[ static_cast< std::size_t >( tab ) ].m_index != m_chapter )
			++tab;

		switch( key ) {
		case ui_key::up:
			if( row > 0 && static_cast< std::size_t >( row ) < m_view.m_category_count )
				select_category( m_view.m_categories[ static_cast< std::size_t >( row - 1 ) ].m_index );
			break;
		case ui_key::down:
			if( static_cast< std::size_t >( row + 1 ) < m_view.m_category_count )
				select_category( m_view.m_categories[ static_cast< std::size_t >( row + 1 ) ].m_index );
			break;
		case ui_key::left:
			if( tab > 0 && static_cast< std::size_t >( tab ) < m_tab_count )
				select_chapter( m_tabs[ static_cast< std::size_t >( tab - 1 ) ].m_index );
			break;
		case ui_key::right:
			if( static_cast< std::size_t >( tab + 1 ) < m_tab_count )
				select_chapter( m_tabs[ static_cast< std::size_t >( tab + 1 ) ].m_index );
			break;
		case ui_key::enter:
			new_game( );
			break;
		case ui_key::c:
			resume( );
			break;
		case ui_key::p:
			play_chapter( m_chapter );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	// only while open: a map that runs or the switch going off closes it, and
	// a quick run of selections shows its last chapter's picture once it settles.
	void FullgameScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) )
			screen->close( );
		else if( screen->m_backdrop.tick( event.m_frame_time ) )
			screen->publish( );
	}
}
