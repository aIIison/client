#include "livesplit_import.h"

#include "clock.h"
#include "display_format.h"
#include "screen_input.h"
#include "screen_shared.h"
#include "text.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>

namespace p2sr::livesplit_import {
	namespace {
		const ui_field_t category_fields[]{
		    { "id", ui_value_t::integer, offsetof( category_row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( category_row_t, m_value ), sizeof( category_row_t::m_value ) },
		};

		const ui_field_t segment_fields[]{
		    { "id", ui_value_t::integer, offsetof( segment_row_t, m_id ), 0 },
		    { "index", ui_value_t::integer, offsetof( segment_row_t, m_index ), 0 },
		    { "section", ui_value_t::text, offsetof( segment_row_t, m_section ), sizeof( segment_row_t::m_section ) },
		    { "name", ui_value_t::text, offsetof( segment_row_t, m_name ), sizeof( segment_row_t::m_name ) },
		    { "pb", ui_value_t::text, offsetof( segment_row_t, m_pb ), sizeof( segment_row_t::m_pb ) },
		    { "gold", ui_value_t::text, offsetof( segment_row_t, m_gold ), sizeof( segment_row_t::m_gold ) },
		    { "value", ui_value_t::text, offsetof( segment_row_t, m_value ), sizeof( segment_row_t::m_value ) },
		    { "skipped", ui_value_t::toggle, offsetof( segment_row_t, m_skipped ), 0 },
		};

		constexpr const char* skip_label{ "Skip" };

		bool setting_on( const Config* config, const char* name ) {
			const setting_id_t setting = config ? config->find( name ) : invalid_setting;
			return setting != invalid_setting && config->toggle( setting );
		}
	}

	LivesplitImport::~LivesplitImport( ) {
		remove( );
	}

	bool LivesplitImport::install( const sources_t& sources ) {
		remove( );
		m_sources = sources;
		if( !m_sources.m_store )
			return false;

		// the Settings row's place: a toggle that is never read, shown as
		// the row's two buttons.
		if( Config* config = m_sources.m_config ) {
			if( config->find( row_setting ) == invalid_setting )
				config->add( { row_setting, "client", row_section, "Import LiveSplit splits", "Bring over your PB, golds, PB history and attempts from a LiveSplit splits file (.lss).",
				               setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			m_imported_setting = config->find( imported_setting );
			if( m_imported_setting == invalid_setting )
				m_imported_setting = config->add( { imported_setting, "client", row_section, "Imported at", "When the last LiveSplit import was made.", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			set_imported( m_imported_setting != invalid_setting ? std::strtoll( config->text( m_imported_setting ), nullptr, 10 ) : 0 );
		}

		bool bound = true;
		if( Ui* ui = m_sources.m_ui ) {
			m_model = ui->create_model( model_name );
			bound   = m_model != invalid_model && ui->bind_text( m_model, "file", m_file, sizeof( m_file ) ) && ui->bind_text( m_model, "source", m_source, sizeof( m_source ) ) &&
			        ui->bind_text( m_model, "summary", m_summary, sizeof( m_summary ) ) && ui->bind_text( m_model, "warning", m_warning, sizeof( m_warning ) ) &&
			        ui->bind_toggle( m_model, "can_import", &m_can_import ) && ui->bind_toggle( m_model, "chapters", &m_chapters_shown ) &&
			        ui->bind_list( m_model, "category_rows", category_fields, std::size( category_fields ), m_category_rows.data( ), sizeof( category_row_t ), &m_category_count ) &&
			        ui->bind_list( m_model, "segments", segment_fields, std::size( segment_fields ), m_rows.data( ), sizeof( segment_row_t ), &m_row_count );

			const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
				bound = bound && ui->bind_event( m_model, name, callback, this );
			};
			event( "import", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->apply( );
			} );
			event( "close", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->close( );
			} );
			event( "toggle_chapters", []( void* context, const char* const*, std::size_t ) {
				auto* screen = static_cast< LivesplitImport* >( context );
				screen->set_chapters( !screen->m_chapters );
			} );
			event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
				std::int32_t key{ };
				if( argument_number( arguments, count, key ) )
					static_cast< LivesplitImport* >( context )->key( key );
			} );
			bound = bound && ui->add_screen( screen_id, document );
		}

		// the category's dropdown lists every category; a segment's, Skip and the route.
		Dropdown::source_t source{ };
		source.m_context = this;
		source.m_fill    = []( void* context, std::int32_t owner, Dropdown& dropdown ) {
            auto& screen = *static_cast< LivesplitImport* >( context );
            if( owner == category_id ) {
                for( const fullgame::category_t& category : fullgame::categories )
                    dropdown.add( category.m_name, &category == screen.m_category );
                return true;
            }

            const auto segment = static_cast< std::size_t >( owner - segment_id_base );
            if( owner < segment_id_base || segment >= screen.m_match.size( ) || !screen.m_category )
                return false;
            dropdown.add( skip_label, screen.m_match[ segment ] == skipped );
            for( std::size_t index = 0; index < screen.m_route.m_count; ++index )
                dropdown.add( screen.m_route.m_splits[ index ].m_name, screen.m_match[ segment ] == static_cast< std::int32_t >( index ) );
            return true;
		};
		source.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			auto& screen = *static_cast< LivesplitImport* >( context );
			if( owner == category_id )
				screen.set_category( index );
			else if( owner >= segment_id_base )
				screen.set_split( static_cast< std::size_t >( owner - segment_id_base ), static_cast< std::int32_t >( index ) - 1 );
		};
		source.m_step = []( void* context, std::int32_t owner, std::int32_t direction ) {
			auto& screen = *static_cast< LivesplitImport* >( context );
			if( owner == category_id ) {
				const std::ptrdiff_t at   = screen.m_category ? screen.m_category - fullgame::categories : -1;
				const std::ptrdiff_t next = at + direction;
				if( next >= 0 && next < static_cast< std::ptrdiff_t >( fullgame::category_count ) )
					screen.set_category( static_cast< std::size_t >( next ) );
				return;
			}

			const auto segment = static_cast< std::size_t >( owner - segment_id_base );
			if( owner < segment_id_base || segment >= screen.m_match.size( ) )
				return;
			const std::int32_t next = screen.m_match[ segment ] + direction;
			if( next >= skipped && next < static_cast< std::int32_t >( screen.m_route.m_count ) )
				screen.set_split( segment, next );
		};
		if( m_sources.m_ui )
			bound = bound && m_dropdown.bind( *m_sources.m_ui, m_model, source );
		else
			m_dropdown.set_source( source );

		m_installed = bound;
		return bound;
	}

	void LivesplitImport::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->remove_screen( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_installed = false;
		m_open      = false;
		m_listening = false;
		m_pick.reset( );
		m_read.reset( );
		m_sources = { };
	}

	void LivesplitImport::row_action( void* context, std::int32_t action ) {
		auto& import = *static_cast< LivesplitImport* >( context );
		if( action == 0 )
			import.choose_file( );
		else
			import.undo( );
	}

	bool LivesplitImport::choose_file( ) {
		if( !m_installed || m_pick || m_read )
			return false;

		const pick_fn_t pick = m_sources.m_pick ? m_sources.m_pick : &os::pick_file;
		m_pick               = pick( "Import LiveSplit splits", "LiveSplit splits", "lss" );
		if( !m_pick )
			return false;

		if( !m_listening && m_sources.m_events )
			m_listening = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		poll( );
		return true;
	}

	void LivesplitImport::undo( ) {
		if( !m_installed )
			return;

		m_sources.m_store->remove_splits_import( store_source, nullptr );
		set_imported( 0 );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( "The LiveSplit import was taken out. Your own runs stay." );
	}

	void LivesplitImport::on_frame( void* context, const frame_event_t& ) {
		static_cast< LivesplitImport* >( context )->poll( );
	}

	// the pick, then the read: each checked once a frame until it is done.
	void LivesplitImport::poll( ) {
		if( m_pick && m_pick->m_status.load( std::memory_order_acquire ) != os::pick_status_t::waiting ) {
			const std::shared_ptr< const os::file_pick_t > pick = std::move( m_pick );
			const os::pick_status_t                        done = pick->m_status.load( std::memory_order_acquire );
			if( done == os::pick_status_t::picked )
				start_read( pick->m_path );
			else if( done == os::pick_status_t::unavailable && m_sources.m_ui ) {
				char text[ 192 ];
				std::snprintf( text, sizeof( text ), "The file picker couldn't open: %s.", pick->m_problem.c_str( ) );
				m_sources.m_ui->toast( text, toast_t::error );
			}
		}

		if( m_read && m_read->m_done.load( std::memory_order_acquire ) ) {
			const std::shared_ptr< read_job_t > read = std::move( m_read );
			if( read->m_read )
				review( std::move( read->m_run ), base_name( read->m_path ).c_str( ) );
			else if( m_sources.m_ui ) {
				char text[ 192 ];
				std::snprintf( text, sizeof( text ), "%s can't be imported: %s.", base_name( read->m_path ).c_str( ), read->m_problem.c_str( ) );
				m_sources.m_ui->toast( text, toast_t::error );
			}
		}

		if( !m_pick && !m_read && m_listening ) {
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;
		}
	}

	// a splits file with a long history is a few megabytes: it is read
	// and parsed on a thread of its own, or here when none can start.
	void LivesplitImport::start_read( const std::string& path ) {
		auto job    = std::make_shared< read_job_t >( );
		job->m_path = path;
		m_read      = job;
		try {
			std::thread{ [ job ] {
				job->m_read = read_lss( job->m_path, job->m_run, job->m_problem );
				job->m_done.store( true, std::memory_order_release );
			} }.detach( );
		} catch( ... ) {
			job->m_read = read_lss( job->m_path, job->m_run, job->m_problem );
			job->m_done.store( true, std::memory_order_release );
		}
	}

	bool LivesplitImport::review( lss_run_t run, const char* file_name ) {
		if( !m_installed )
			return false;
		if( run.m_segments.size( ) > max_segments ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "That splits file has more segments than any Portal 2 run.", toast_t::error );
			return false;
		}

		m_run = std::move( run );
		copy_text( m_file, file_name ? file_name : "" );
		m_category = guess_category( m_run, m_chapters );
		rebuild( );
		if( m_open || !m_sources.m_ui )
			return true;

		m_open = show_screen( *m_sources.m_ui, nullptr, screen_id, nullptr, nullptr );
		return m_open;
	}

	bool LivesplitImport::set_category( std::size_t index ) {
		if( index >= fullgame::category_count )
			return false;

		m_category = &fullgame::categories[ index ];
		rebuild( );
		return true;
	}

	void LivesplitImport::set_chapters( bool chapters ) {
		m_chapters = chapters;
		rebuild( );
	}

	bool LivesplitImport::set_split( std::size_t segment, std::int32_t split ) {
		if( !m_category || segment >= m_match.size( ) || split < skipped || split >= static_cast< std::int32_t >( m_route.m_count ) )
			return false;

		// a split goes to one segment: the one that had it is skipped.
		if( split != skipped ) {
			for( std::int32_t& other : m_match ) {
				if( other == split )
					other = skipped;
			}
		}
		m_match[ segment ] = split;
		char key[ max_store_category ];
		store_key( key, sizeof( key ) );
		build_import( m_run, *m_category, key, m_route, m_match, m_plan );
		publish( );
		return true;
	}

	bool LivesplitImport::apply( ) {
		if( !m_category || !m_installed )
			return false;

		const import_plan_t& plan = m_plan;
		m_sources.m_store->import_splits( plan.m_import, plan.m_pb_splits.data( ), plan.m_pb_splits.size( ), plan.m_golds.data( ), plan.m_golds.size( ), plan.m_history.data( ),
		                                  plan.m_history.size( ) );
		set_imported( unix_time( ) );
		if( m_sources.m_ui ) {
			char pb[ 16 ];
			display::format_time( plan.m_import.m_pb_ticks, pb, sizeof( pb ) );
			char text[ 192 ];
			std::snprintf( text, sizeof( text ), "Imported %s from LiveSplit: PB %s, %u golds, %u attempts.", m_category->m_name, pb, static_cast< unsigned >( plan.m_golds.size( ) ),
			               static_cast< unsigned >( plan.m_import.m_attempts ) );
			m_sources.m_ui->toast( text, toast_t::success );
		}
		close( );
		return true;
	}

	// remembered in the config, so Undo and the date are there next start.
	void LivesplitImport::set_imported( std::int64_t at ) {
		m_imported_at        = at > 0 ? at : 0;
		m_imported_note[ 0 ] = '\0';
		if( m_imported_at ) {
			char date[ 32 ]{ };
			display::format_local_date( m_imported_at, date, sizeof( date ) );
			std::snprintf( m_imported_note, sizeof( m_imported_note ), "Imported %s", date );
		}

		Config* config = m_sources.m_config;
		if( !config || m_imported_setting == invalid_setting )
			return;
		char text[ 24 ]{ };
		if( m_imported_at )
			std::snprintf( text, sizeof( text ), "%lld", static_cast< long long >( m_imported_at ) );
		if( std::strcmp( config->text( m_imported_setting ), text ) != 0 && config->set_text( m_imported_setting, text ) )
			config->save( );
	}

	void LivesplitImport::close( ) {
		m_dropdown.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, nullptr, screen_id, nullptr, nullptr );
		m_open = false;
	}

	void LivesplitImport::key( std::int32_t key ) {
		if( key == ui_key::escape )
			close( );
		else if( key == ui_key::enter || key == ui_key::numpad_enter )
			apply( );
	}

	void LivesplitImport::store_key( char* out, std::size_t size ) const {
		const fullgame::chapter_setup_t setup = fullgame::chapter_setup( *m_category, setting_on( m_sources.m_config, fullgame::betsrighter_setting ),
		                                                                 setting_on( m_sources.m_config, fullgame::fly_setting ) );
		fullgame::store_category( *m_category, out, size, setup );
	}

	// the time runs of the category start at here: the start setting's for
	// single player's full game and chapter 1.
	const fullgame::start_choice_t* LivesplitImport::start_choice( ) const {
		if( !m_category || !m_category->m_start_choice )
			return nullptr;
		const Config*                   config  = m_sources.m_config;
		const setting_id_t              setting = config ? config->find( fullgame::start_setting ) : invalid_setting;
		const fullgame::start_choice_t* choice  = setting != invalid_setting ? fullgame::find_start_choice( config->text( setting ) ) : nullptr;
		return choice ? choice : &fullgame::start_choices[ 0 ];
	}

	std::int32_t LivesplitImport::start_ticks( ) const {
		const fullgame::start_choice_t* choice = start_choice( );
		return fullgame::start_ticks( *m_category, choice ? *choice : fullgame::start_choices[ 0 ] );
	}

	// the route and the matches for the category, and the import from them.
	void LivesplitImport::rebuild( ) {
		m_route = { };
		m_match.assign( m_run.m_segments.size( ), skipped );
		m_plan = { };
		if( m_category ) {
			category_route( *m_category, m_chapters, m_route );
			match_segments( m_run, m_route, m_match );
			char key[ max_store_category ];
			store_key( key, sizeof( key ) );
			build_import( m_run, *m_category, key, m_route, m_match, m_plan );
		}
		publish( );
	}

	void LivesplitImport::publish( ) {
		std::snprintf( m_source, sizeof( m_source ), "%s · %s · %u segments · %s", m_run.m_game.empty( ) ? "No game name" : m_run.m_game.c_str( ),
		               m_run.m_category.empty( ) ? "No category name" : m_run.m_category.c_str( ), static_cast< unsigned >( m_run.m_segments.size( ) ),
		               m_run.m_game_time ? "Game Time" : "Real Time" );

		category_row_t& category = m_category_rows[ 0 ];
		category.m_id            = category_id;
		copy_text( category.m_value, m_category ? m_category->m_name : "Choose a category" );
		m_chapters_shown = m_chapters;
		m_can_import     = m_category != nullptr;

		// the warnings, most important first.
		m_warning[ 0 ] = '\0';
		if( !m_category )
			copy_text( m_warning, "The file's category wasn't recognised: choose the one it is for." );
		else if( offset_differs( m_run, start_ticks( ) ) ) {
			char file_start[ 16 ], here[ 16 ];
			display::format_time( m_run.m_offset_ticks < 0 ? -m_run.m_offset_ticks : m_run.m_offset_ticks, file_start, sizeof( file_start ) );
			display::format_time( start_ticks( ), here, sizeof( here ) );
			const fullgame::start_choice_t* choice = start_choice( );
			char                            start[ 48 ]{ };
			if( choice )
				std::snprintf( start, sizeof( start ), " (%s)", choice->m_name );
			// "5.00 in" for a run already going, "at -1.50" for a countdown.
			std::snprintf( m_warning, sizeof( m_warning ), "LiveSplit starts this run %s%s%s; the client starts it at %s%s. Times are imported unchanged.",
			               m_run.m_offset_ticks < 0 ? "at -" : "", file_start, m_run.m_offset_ticks < 0 ? "" : " in", here, start );
		}

		std::size_t skipped_count = 0;
		m_row_count               = 0;
		for( std::size_t index = 0; index < m_run.m_segments.size( ) && m_row_count < m_rows.size( ); ++index ) {
			const lss_segment_t& segment = m_run.m_segments[ index ];
			segment_row_t&       row     = m_rows[ m_row_count++ ];
			const std::int32_t   split   = index < m_match.size( ) ? m_match[ index ] : skipped;
			row.m_id                     = static_cast< std::int32_t >( index ) + segment_id_base;
			row.m_index                  = static_cast< std::int32_t >( index );
			const std::string name{ segment_name( segment.m_name ) };
			copy_text( row.m_name, name.empty( ) ? display::missing_text : name.c_str( ) );
			copy_text( row.m_section, section_opened( m_run, index ).c_str( ) );
			display::format_time( segment.m_pb_ticks, row.m_pb, sizeof( row.m_pb ) );
			display::format_time( segment.m_gold_ticks, row.m_gold, sizeof( row.m_gold ) );
			row.m_skipped = split == skipped;
			copy_text( row.m_value, row.m_skipped ? skip_label : m_route.m_splits[ split ].m_name );
			skipped_count += row.m_skipped ? 1 : 0;
		}

		if( m_category ) {
			char pb[ 16 ];
			display::format_time( m_plan.m_import.m_pb_ticks, pb, sizeof( pb ) );
			int written = std::snprintf( m_summary, sizeof( m_summary ), "PB %s · %u golds · %u attempts · %u PBs in its history", pb, static_cast< unsigned >( m_plan.m_golds.size( ) ),
			                             static_cast< unsigned >( m_plan.m_import.m_attempts ), static_cast< unsigned >( m_plan.m_history.size( ) ) );
			if( skipped_count && written > 0 && static_cast< std::size_t >( written ) < sizeof( m_summary ) )
				std::snprintf( m_summary + written, sizeof( m_summary ) - static_cast< std::size_t >( written ), " · %u skipped", static_cast< unsigned >( skipped_count ) );
		} else
			copy_text( m_summary, display::missing_text );

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}
}
