#include "livesplit_import.h"

#include "clock.h"
#include "display_format.h"
#include "files.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>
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

		const ui_field_t page_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( page_row_t, m_name ), sizeof( page_row_t::m_name ) },
		    { "selected", ui_value_t::toggle, offsetof( page_row_t, m_selected ), 0 },
		};

		constexpr const char* skip_label{ "Skip" };

		// LiveSplit's settings file, in its folder.
		constexpr const char* settings_file{ "settings.cfg" };

		bool setting_on( const Config* config, const char* name ) {
			const setting_id_t setting = config ? config->find( name ) : invalid_setting;
			return setting != invalid_setting && config->toggle( setting );
		}

		// a file name without its .lss: "Portal 2 - Single Player".
		std::string shown_name( const std::string& file ) {
			const std::size_t dot = file.rfind( '.' );
			return dot != std::string::npos && dot > 0 && equal_without_case( file.substr( dot ).c_str( ), ".lss" )
			           ? file.substr( 0, dot )
			           : file;
		}

		// the date of a unix time in local time: "2026-11-30".
		void format_day( std::int64_t at, char* out, std::size_t size ) {
			char date[ 32 ]{ };
			display::format_local_date( at, date, sizeof( date ) );
			const char* space = std::strchr( date, ' ' );
			if( space )
				date[ space - date ] = '\0';
			copy_text( out, size, date );
		}

		// "s" for a count other than one.
		const char* plural( std::uint32_t count ) noexcept {
			return count == 1 ? "" : "s";
		}

		// a read thread's work: the folder's recent Portal 2 files, then each file.
		void read_files( std::vector< std::string > paths, const std::string& folder, std::string& problem,
		                 std::vector< std::string >& out_paths ) {
			if( !folder.empty( ) ) {
				std::string                    text;
				std::vector< recent_splits_t > recent;
				if( !read_file( folder + "/" + settings_file, text ) )
					problem = "its settings.cfg couldn't be read";
				else if( !parse_recent_splits( text, recent ) )
					problem = "its settings.cfg has no recent splits list";
				for( const recent_splits_t& file : recent ) {
					std::error_code error;
					if( !contains_without_case( file.m_game.c_str( ), "portal 2" ) ||
					    !std::filesystem::is_regular_file( std::filesystem::u8path( file.m_path ), error ) ||
					    std::find( paths.begin( ), paths.end( ), file.m_path ) != paths.end( ) )
						continue;
					paths.push_back( file.m_path );
				}
			}
			if( paths.size( ) > max_pages )
				paths.resize( max_pages );
			out_paths = std::move( paths );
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
				config->add( { row_setting, "client", row_section, "Import LiveSplit splits",
				               "Bring over your PB, golds and every attempt with its resets from LiveSplit's splits "
				               "files (.lss).",
				               setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );
			m_imported_setting = config->find( imported_setting );
			if( m_imported_setting == invalid_setting )
				m_imported_setting = config->add( { imported_setting, "client", row_section, "Imported at",
				                                    "When the last LiveSplit import was made.", setting_type_t::text,
				                                    0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
			m_folder_setting = config->find( folder_setting );
			if( m_folder_setting == invalid_setting )
				m_folder_setting = config->add( { folder_setting, "client", row_section, "LiveSplit folder",
				                                  "Where LiveSplit's settings.cfg is.", setting_type_t::text, 0.0, 0.0,
				                                  0.0, "", nullptr, 0, setting_store_t::state } );
			set_imported( m_imported_setting != invalid_setting
			                  ? std::strtoll( config->text( m_imported_setting ), nullptr, 10 )
			                  : 0 );
			m_folder = m_folder_setting != invalid_setting ? config->text( m_folder_setting ) : "";
		}

		bool bound = true;
		if( Ui* ui = m_sources.m_ui ) {
			m_model = ui->create_model( model_name );
			bound   = m_model != invalid_model && ui->bind_text( m_model, "file", m_file, sizeof( m_file ) ) &&
			        ui->bind_text( m_model, "source", m_source, sizeof( m_source ) ) &&
			        ui->bind_text( m_model, "summary", m_summary, sizeof( m_summary ) ) &&
			        ui->bind_text( m_model, "history", m_history, sizeof( m_history ) ) &&
			        ui->bind_text( m_model, "skipped_note", m_skipped, sizeof( m_skipped ) ) &&
			        ui->bind_text( m_model, "warning", m_warning, sizeof( m_warning ) ) &&
			        ui->bind_text( m_model, "progress_text", m_progress_text, sizeof( m_progress_text ) ) &&
			        ui->bind_text( m_model, "import_label", m_import_label, sizeof( m_import_label ) ) &&
			        ui->bind_text( m_model, "empty_note", m_empty_note, sizeof( m_empty_note ) ) &&
			        ui->bind_integer( m_model, "progress", &m_progress ) &&
			        ui->bind_toggle( m_model, "can_import", &m_can_import ) &&
			        ui->bind_toggle( m_model, "chapters", &m_chapters_shown ) &&
			        ui->bind_toggle( m_model, "empty", &m_empty_shown ) &&
			        ui->bind_toggle( m_model, "busy", &m_busy_shown ) &&
			        ui->bind_toggle( m_model, "applying", &m_applying_shown ) &&
			        ui->bind_list( m_model, "pages", page_fields, std::size( page_fields ), m_page_rows.data( ),
			                       sizeof( page_row_t ), &m_page_row_count ) &&
			        ui->bind_list( m_model, "category_rows", category_fields, std::size( category_fields ),
			                       m_category_rows.data( ), sizeof( category_row_t ), &m_category_count ) &&
			        ui->bind_list( m_model, "segments", segment_fields, std::size( segment_fields ), m_rows.data( ),
			                       sizeof( segment_row_t ), &m_row_count );

			const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
				bound = bound && ui->bind_event( m_model, name, callback, this );
			};
			event( "import", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->apply( );
			} );
			event( "close", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->close( );
			} );
			event( "choose", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->choose_file( );
			} );
			event( "find", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->find_files( );
			} );
			event( "remove_page", []( void* context, const char* const*, std::size_t ) {
				static_cast< LivesplitImport* >( context )->remove_page( );
			} );
			event( "page", []( void* context, const char* const* arguments, std::size_t count ) {
				std::int32_t index{ };
				if( argument_number( arguments, count, index ) && index >= 0 )
					static_cast< LivesplitImport* >( context )->set_page( static_cast< std::size_t >( index ) );
			} );
			event( "toggle_chapters", []( void* context, const char* const*, std::size_t ) {
				auto* screen = static_cast< LivesplitImport* >( context );
				screen->set_chapters( !screen->chapters( ) );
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
            if( screen.m_pages.empty( ) || screen.m_apply )
                return false;
            const page_t& page = *screen.m_pages[ screen.m_page ];
            if( owner == category_id ) {
                for( const fullgame::category_t& category : fullgame::categories )
                    dropdown.add( category.m_name, &category == page.m_category );
                return true;
            }

            const auto segment = static_cast< std::size_t >( owner - segment_id_base );
            if( owner < segment_id_base || segment >= page.m_match.size( ) || !page.m_category )
                return false;
            dropdown.add( skip_label, page.m_match[ segment ] == skipped );
            for( std::size_t index = 0; index < page.m_route.m_count; ++index )
                dropdown.add( page.m_route.m_splits[ index ].m_name,
				                 page.m_match[ segment ] == static_cast< std::int32_t >( index ) );
            return true;
		};
		source.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			auto& screen = *static_cast< LivesplitImport* >( context );
			if( owner == category_id )
				screen.set_category( index );
			else if( owner >= segment_id_base )
				screen.set_split( static_cast< std::size_t >( owner - segment_id_base ),
				                  static_cast< std::int32_t >( index ) - 1 );
		};
		source.m_step = []( void* context, std::int32_t owner, std::int32_t direction ) {
			auto& screen = *static_cast< LivesplitImport* >( context );
			if( screen.m_pages.empty( ) )
				return;
			const page_t& page = *screen.m_pages[ screen.m_page ];
			if( owner == category_id ) {
				const std::ptrdiff_t at   = page.m_category ? page.m_category - fullgame::categories : -1;
				const std::ptrdiff_t next = at + direction;
				if( next >= 0 && next < static_cast< std::ptrdiff_t >( fullgame::category_count ) )
					screen.set_category( static_cast< std::size_t >( next ) );
				return;
			}

			const auto segment = static_cast< std::size_t >( owner - segment_id_base );
			if( owner < segment_id_base || segment >= page.m_match.size( ) )
				return;
			const std::int32_t next = page.m_match[ segment ] + direction;
			if( next >= skipped && next < static_cast< std::int32_t >( page.m_route.m_count ) )
				screen.set_split( segment, next );
		};
		if( m_sources.m_ui )
			bound = bound && m_dropdown.bind( *m_sources.m_ui, m_model, source );
		else
			m_dropdown.set_source( source );

		m_installed = bound;
		publish( );
		return bound;
	}

	void LivesplitImport::remove( ) {
		// an import being built finishes first: it holds the store.
		if( m_apply_thread.joinable( ) )
			m_apply_thread.join( );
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
		m_apply.reset( );
		m_pages.clear( );
		m_page    = 0;
		m_sources = { };
	}

	void LivesplitImport::row_action( void* context, std::int32_t action ) {
		auto& import = *static_cast< LivesplitImport* >( context );
		if( action == 0 )
			import.open( );
		else
			import.undo( );
	}

	bool LivesplitImport::busy( ) const noexcept {
		return m_pick || m_read || m_apply;
	}

	bool LivesplitImport::show( ) {
		if( m_open || !m_sources.m_ui )
			return true;

		m_open = show_screen( *m_sources.m_ui, nullptr, screen_id, nullptr, nullptr );
		return m_open;
	}

	bool LivesplitImport::open( ) {
		if( !m_installed )
			return false;

		// a known LiveSplit folder brings its recent files right away.
		m_empty_note[ 0 ] = '\0';
		if( m_pages.empty( ) && !m_folder.empty( ) )
			read_recent( m_folder );
		publish( );
		return show( );
	}

	void LivesplitImport::listen( ) {
		if( !m_listening && m_sources.m_events )
			m_listening = m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
	}

	bool LivesplitImport::choose_file( ) {
		if( !m_installed || busy( ) )
			return false;

		const pick_fn_t pick = m_sources.m_pick ? m_sources.m_pick : &os::pick_files;
		m_pick               = pick( "Import LiveSplit splits", "LiveSplit splits", "lss" );
		m_pick_kind          = pick_kind_t::splits;
		if( !m_pick )
			return false;

		listen( );
		poll( );
		return true;
	}

	bool LivesplitImport::find_files( ) {
		if( !m_installed || busy( ) )
			return false;
		if( !m_folder.empty( ) )
			return read_recent( m_folder );

		const pick_fn_t pick = m_sources.m_pick ? m_sources.m_pick : &os::pick_file;
		m_pick      = pick( "Find LiveSplit's files: choose settings.cfg in LiveSplit's folder", "LiveSplit settings",
		                    "cfg" );
		m_pick_kind = pick_kind_t::settings;
		if( !m_pick )
			return false;

		listen( );
		poll( );
		return true;
	}

	bool LivesplitImport::read_recent( const std::string& folder ) {
		if( !m_installed || busy( ) || folder.empty( ) )
			return false;

		auto job      = std::make_shared< read_job_t >( );
		job->m_folder = folder;
		start_read( std::move( job ) );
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

	// the pick, the read and the import: each checked once a frame until it is done.
	void LivesplitImport::poll( ) {
		if( m_pick && m_pick->m_status.load( std::memory_order_acquire ) != os::pick_status_t::waiting ) {
			const std::shared_ptr< const os::file_pick_t > pick = std::move( m_pick );
			const os::pick_status_t                        done = pick->m_status.load( std::memory_order_acquire );
			if( done == os::pick_status_t::picked ) {
				auto job = std::make_shared< read_job_t >( );
				if( m_pick_kind == pick_kind_t::settings )
					job->m_folder = folder_of( pick->m_path );
				else
					job->m_paths = pick->m_paths.empty( ) ? std::vector< std::string >{ pick->m_path } : pick->m_paths;
				start_read( std::move( job ) );
			} else if( done == os::pick_status_t::unavailable && m_sources.m_ui ) {
				char text[ 192 ];
				std::snprintf( text, sizeof( text ), "The file picker couldn't open: %s.", pick->m_problem.c_str( ) );
				m_sources.m_ui->toast( text, toast_t::error );
			}
		}

		if( m_read && m_read->m_done.load( std::memory_order_acquire ) ) {
			const std::shared_ptr< read_job_t > read = std::move( m_read );
			take_read( *read );
		}

		if( m_apply && m_apply->m_done.load( std::memory_order_acquire ) )
			finish_apply( );
		else if( m_apply ) {
			const std::uint32_t built = m_apply->m_built.load( std::memory_order_relaxed );
			const std::int32_t  shown =
                m_apply->m_total ? static_cast< std::int32_t >( std::uint64_t{ built } * 100 / m_apply->m_total ) : 100;
			if( shown != m_progress ) {
				m_progress = shown;
				std::snprintf( m_progress_text, sizeof( m_progress_text ), "Building %u of %u attempts",
				               static_cast< unsigned >( built ), static_cast< unsigned >( m_apply->m_total ) );
				if( m_sources.m_ui && m_model != invalid_model )
					m_sources.m_ui->dirty_all( m_model );
			}
		}

		const bool busy_now = busy( );
		if( busy_now != m_busy_shown )
			publish( );
		if( !busy_now && m_listening ) {
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;
		}
	}

	// splits files with a long history are a few megabytes each: they are
	// read and parsed on a thread of their own, or here when none can start.
	void LivesplitImport::start_read( std::shared_ptr< read_job_t > job ) {
		m_read          = job;
		const auto work = [ job ] {
			std::vector< std::string > paths;
			read_files( std::move( job->m_paths ), job->m_folder, job->m_problem, paths );
			for( const std::string& path : paths ) {
				read_file_t& file = job->m_files.emplace_back( );
				file.m_path       = path;
				file.m_read       = read_lss( path, file.m_run, file.m_problem );
			}
			job->m_done.store( true, std::memory_order_release );
		};
		try {
			std::thread{ work }.detach( );
		} catch( ... ) {
			work( );
		}
		listen( );
		publish( );
	}

	void LivesplitImport::take_read( read_job_t& job ) {
		Ui* ui = m_sources.m_ui;
		if( !job.m_folder.empty( ) ) {
			if( !job.m_problem.empty( ) ) {
				// a folder that moved is asked for again next time.
				set_folder( "" );
				std::snprintf( m_empty_note, sizeof( m_empty_note ), "That isn't LiveSplit's folder: %s.",
				               job.m_problem.c_str( ) );
				if( ui )
					ui->toast( m_empty_note, toast_t::error );
				publish( );
				return;
			}
			set_folder( job.m_folder );
			if( job.m_files.empty( ) )
				copy_text( m_empty_note, "LiveSplit hasn't opened Portal 2 splits lately. Choose the files instead." );
		}

		std::size_t first = 0;
		bool        added = false;
		for( read_file_t& file : job.m_files ) {
			const std::string name = base_name( file.m_path );
			if( !file.m_read ) {
				if( ui ) {
					char text[ 192 ];
					std::snprintf( text, sizeof( text ), "%s can't be imported: %s.", name.c_str( ),
					               file.m_problem.c_str( ) );
					ui->toast( text, toast_t::error );
				}
				continue;
			}
			if( file.m_run.m_segments.size( ) > max_segments ) {
				if( ui )
					ui->toast( "That splits file has more segments than any Portal 2 run.", toast_t::error );
				continue;
			}

			if( review( std::move( file.m_run ), name.c_str( ), file.m_path.c_str( ) ) && !added ) {
				first = m_page;
				added = true;
			}
		}
		if( added )
			set_page( first );
		else
			publish( );
	}

	bool LivesplitImport::review( lss_run_t run, const char* file_name, const char* path ) {
		if( !m_installed || m_apply )
			return false;
		if( run.m_segments.size( ) > max_segments ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "That splits file has more segments than any Portal 2 run.", toast_t::error );
			return false;
		}

		// the same file read again takes its page's place.
		const std::string where{ path ? path : "" };
		std::size_t       index = m_pages.size( );
		for( std::size_t at = 0; !where.empty( ) && at < m_pages.size( ); ++at ) {
			if( m_pages[ at ]->m_path == where )
				index = at;
		}
		if( index == m_pages.size( ) ) {
			if( m_pages.size( ) >= max_pages ) {
				if( m_sources.m_ui )
					m_sources.m_ui->toast( "The review holds 12 files at most: import these first.", toast_t::warning );
				return false;
			}
			m_pages.push_back( nullptr );
		}

		auto page           = std::make_shared< page_t >( );
		page->m_name        = shown_name( file_name ? file_name : "" );
		page->m_path        = where;
		page->m_run         = std::move( run );
		page->m_betsrighter = setting_on( m_sources.m_config, fullgame::betsrighter_setting );
		page->m_fly         = setting_on( m_sources.m_config, fullgame::fly_setting );
		guess_setup( page->m_run, page->m_betsrighter, page->m_fly );
		page->m_category = guess_category( page->m_run, page->m_chapters );
		page->m_history  = summarize_history( page->m_run );
		rebuild( *page );
		m_pages[ index ]  = std::move( page );
		m_page            = index;
		m_empty_note[ 0 ] = '\0';
		publish( );
		return show( );
	}

	bool LivesplitImport::set_page( std::size_t index ) {
		if( index >= m_pages.size( ) )
			return false;

		m_dropdown.close( );
		m_page = index;
		publish( );
		return true;
	}

	void LivesplitImport::remove_page( ) {
		if( m_pages.empty( ) || m_apply )
			return;

		m_dropdown.close( );
		m_pages.erase( m_pages.begin( ) + static_cast< std::ptrdiff_t >( m_page ) );
		m_page = std::min( m_page, m_pages.empty( ) ? std::size_t{ 0 } : m_pages.size( ) - 1 );
		publish( );
	}

	bool LivesplitImport::set_category( std::size_t index ) {
		if( index >= fullgame::category_count || m_pages.empty( ) || m_apply )
			return false;

		page_t& page    = *m_pages[ m_page ];
		page.m_category = &fullgame::categories[ index ];
		rebuild( page );
		publish( );
		return true;
	}

	void LivesplitImport::set_chapters( bool chapters ) {
		if( m_pages.empty( ) || m_apply )
			return;

		page_t& page    = *m_pages[ m_page ];
		page.m_chapters = chapters;
		rebuild( page );
		publish( );
	}

	bool LivesplitImport::set_split( std::size_t segment, std::int32_t split ) {
		if( m_pages.empty( ) || m_apply )
			return false;

		page_t& page = *m_pages[ m_page ];
		if( !page.m_category || segment >= page.m_match.size( ) || split < skipped ||
		    split >= static_cast< std::int32_t >( page.m_route.m_count ) )
			return false;

		// a split goes to one segment: the one that had it is skipped.
		if( split != skipped ) {
			for( std::int32_t& other : page.m_match ) {
				if( other == split )
					other = skipped;
			}
		}
		page.m_match[ segment ] = split;
		build_import( page.m_run, *page.m_category, page.m_key, page.m_route, page.m_match, page.m_plan );
		publish( );
		return true;
	}

	bool LivesplitImport::apply( ) {
		if( !m_installed || busy( ) )
			return false;

		// a later file for the same category replaces an earlier one, as a
		// second import would: only the last one goes.
		auto job     = std::make_shared< apply_job_t >( );
		job->m_store = m_sources.m_store;
		for( std::size_t index = 0; index < m_pages.size( ); ++index ) {
			const std::shared_ptr< page_t >& page = m_pages[ index ];
			if( !page->m_category )
				continue;
			bool later = false;
			for( std::size_t next = index + 1; next < m_pages.size( ); ++next )
				later = later ||
				        ( m_pages[ next ]->m_category && std::strcmp( m_pages[ next ]->m_key, page->m_key ) == 0 );
			if( later )
				continue;
			job->m_pages.push_back( page );
			job->m_total += page->m_history.m_attempts;
		}
		if( job->m_pages.empty( ) )
			return false;

		m_dropdown.close( );
		m_apply    = job;
		m_progress = 0;
		std::snprintf( m_progress_text, sizeof( m_progress_text ), "Building 0 of %u attempts",
		               static_cast< unsigned >( job->m_total ) );
		try {
			m_apply_thread = std::thread{ [ job ] { build( *job ); } };
		} catch( ... ) {
			build( *job );
		}
		listen( );
		poll( );
		return true;
	}

	// the import's thread: every page's attempts, their sessions across the
	// pages, then the store's writes, each page's splits before the attempts.
	void LivesplitImport::build( apply_job_t& job ) {
		std::vector< imported_attempt_t > attempts;
		std::vector< split_t >            splits;
		attempts.reserve( job.m_total );
		for( const std::shared_ptr< page_t >& page : job.m_pages ) {
			build_attempts( page->m_run, *page->m_category, page->m_key, page->m_route, page->m_match, attempts,
			                splits );
			job.m_built.store( static_cast< std::uint32_t >( attempts.size( ) ), std::memory_order_relaxed );
		}
		job.m_sessions = group_sessions( attempts );
		job.m_attempts = static_cast< std::uint32_t >( attempts.size( ) );

		for( const std::shared_ptr< page_t >& page : job.m_pages ) {
			const import_plan_t& plan = page->m_plan;
			job.m_store->import_splits( plan.m_import, plan.m_pb_splits.data( ), plan.m_pb_splits.size( ),
			                            plan.m_golds.data( ), plan.m_golds.size( ), plan.m_history.data( ),
			                            plan.m_history.size( ) );
		}
		job.m_store->import_attempts( store_source, attempts.data( ), attempts.size( ), splits.data( ),
		                              splits.size( ) );
		job.m_done.store( true, std::memory_order_release );
	}

	void LivesplitImport::finish_apply( ) {
		if( !m_apply )
			return;
		if( m_apply_thread.joinable( ) )
			m_apply_thread.join( );

		const std::shared_ptr< apply_job_t > job = std::move( m_apply );
		set_imported( unix_time( ) );
		if( m_sources.m_ui ) {
			char text[ 192 ];
			if( job->m_pages.size( ) == 1 ) {
				const page_t& page = *job->m_pages.front( );
				char          pb[ 16 ];
				display::format_time( page.m_plan.m_import.m_pb_ticks, pb, sizeof( pb ) );
				std::snprintf( text, sizeof( text ),
				               "Imported %s from LiveSplit: PB %s, %u golds, %u attempts in %u session%s.",
				               page.m_category->m_name, pb, static_cast< unsigned >( page.m_plan.m_golds.size( ) ),
				               static_cast< unsigned >( job->m_attempts ), static_cast< unsigned >( job->m_sessions ),
				               plural( job->m_sessions ) );
			} else
				std::snprintf(
				    text, sizeof( text ), "Imported %u categories from LiveSplit: %u attempts in %u session%s.",
				    static_cast< unsigned >( job->m_pages.size( ) ), static_cast< unsigned >( job->m_attempts ),
				    static_cast< unsigned >( job->m_sessions ), plural( job->m_sessions ) );
			m_sources.m_ui->toast( text, toast_t::success );
		}
		m_pages.clear( );
		m_page = 0;
		close( );
		publish( );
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
		config->set_text( m_imported_setting, text );
	}

	void LivesplitImport::set_folder( const std::string& folder ) {
		m_folder       = folder;
		Config* config = m_sources.m_config;
		if( config && m_folder_setting != invalid_setting )
			config->set_text( m_folder_setting, folder.c_str( ) );
	}

	void LivesplitImport::close( ) {
		m_dropdown.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, nullptr, screen_id, nullptr, nullptr );
		m_open = false;
	}

	void LivesplitImport::key( std::int32_t key ) {
		if( m_apply )
			return;
		if( key == ui_key::escape )
			close( );
		else if( key == ui_key::enter || key == ui_key::numpad_enter )
			apply( );
	}

	void LivesplitImport::store_key( page_t& page ) const {
		const fullgame::chapter_setup_t setup = fullgame::chapter_setup( *page.m_category, page.m_betsrighter,
		                                                                 page.m_fly );
		fullgame::store_category( *page.m_category, page.m_key, sizeof( page.m_key ), setup );
	}

	// the time runs of the category start at here: the start setting's for
	// single player's full game and chapter 1.
	const fullgame::start_choice_t* LivesplitImport::start_choice( const page_t& page ) const {
		if( !page.m_category || !page.m_category->m_start_choice )
			return nullptr;
		const Config*                   config  = m_sources.m_config;
		const setting_id_t              setting = config ? config->find( fullgame::start_setting ) : invalid_setting;
		const fullgame::start_choice_t* choice =
		    setting != invalid_setting ? fullgame::find_start_choice( config->text( setting ) ) : nullptr;
		return choice ? choice : &fullgame::start_choices[ 0 ];
	}

	std::int32_t LivesplitImport::start_ticks( const page_t& page ) const {
		const fullgame::start_choice_t* choice = start_choice( page );
		return fullgame::start_ticks( *page.m_category, choice ? *choice : fullgame::start_choices[ 0 ] );
	}

	// the route and the matches for the page's category, and the import from them.
	void LivesplitImport::rebuild( page_t& page ) {
		page.m_route = { };
		page.m_match.assign( page.m_run.m_segments.size( ), skipped );
		page.m_plan     = { };
		page.m_key[ 0 ] = '\0';
		if( !page.m_category )
			return;

		category_route( *page.m_category, page.m_chapters, page.m_route );
		match_segments( page.m_run, page.m_route, page.m_match );
		store_key( page );
		build_import( page.m_run, *page.m_category, page.m_key, page.m_route, page.m_match, page.m_plan );
	}

	void LivesplitImport::publish( ) {
		m_busy_shown     = busy( );
		m_applying_shown = m_apply != nullptr;
		m_empty_shown    = m_pages.empty( );
		copy_text( m_import_label, m_pages.size( ) > 1 ? "Import all" : "Import" );
		if( !m_apply ) {
			m_progress = 0;
			copy_text( m_progress_text, m_read ? "Reading the splits files" : "" );
		}

		m_page_row_count = m_pages.size( ) > 1 ? m_pages.size( ) : 0;
		for( std::size_t index = 0; index < m_page_row_count; ++index ) {
			page_row_t& row = m_page_rows[ index ];
			row.m_index     = static_cast< std::int32_t >( index );
			row.m_selected  = index == m_page;
			copy_text( row.m_name, m_pages[ index ]->m_name.c_str( ) );
		}

		m_can_import = std::any_of( m_pages.begin( ), m_pages.end( ), []( const std::shared_ptr< page_t >& page ) {
			return page->m_category != nullptr;
		} );
		m_category_rows[ 0 ].m_id = category_id;
		m_row_count               = 0;
		m_warning[ 0 ]            = '\0';
		m_skipped[ 0 ]            = '\0';
		m_history[ 0 ]            = '\0';
		if( m_pages.empty( ) ) {
			m_file[ 0 ]   = '\0';
			m_source[ 0 ] = '\0';
			copy_text( m_category_rows[ 0 ].m_value, "Choose a category" );
			m_chapters_shown = false;
			copy_text( m_summary, "" );
			if( m_sources.m_ui && m_model != invalid_model )
				m_sources.m_ui->dirty_all( m_model );
			return;
		}

		const page_t&    page = *m_pages[ m_page ];
		const lss_run_t& run  = page.m_run;
		copy_text( m_file, page.m_name.c_str( ) );

		// what the file says about itself, its speedrun.com variables too.
		std::string about = run.m_category.empty( ) ? std::string{ "No category name" } : run.m_category;
		std::string details;
		for( const lss_variable_t& variable : run.m_variables )
			details += ( details.empty( ) ? "" : ", " ) + variable.m_value;
		if( !run.m_platform.empty( ) )
			details += ( details.empty( ) ? "" : ", " ) + run.m_platform;
		if( !details.empty( ) )
			about += " (" + details + ")";
		std::snprintf( m_source, sizeof( m_source ), "%s · %s · %u segments · %s",
		               run.m_game.empty( ) ? "No game name" : run.m_game.c_str( ), about.c_str( ),
		               static_cast< unsigned >( run.m_segments.size( ) ), run.m_game_time ? "Game Time" : "Real Time" );

		copy_text( m_category_rows[ 0 ].m_value, page.m_category ? page.m_category->m_name : "Choose a category" );
		m_chapters_shown = page.m_chapters;

		// the warnings, most important first.
		bool shared_category = false;
		for( std::size_t index = m_page + 1; page.m_category && index < m_pages.size( ); ++index )
			shared_category = shared_category || ( m_pages[ index ]->m_category &&
			                                       std::strcmp( m_pages[ index ]->m_key, page.m_key ) == 0 );
		if( !page.m_category )
			copy_text( m_warning, "The file's category wasn't recognised: choose the one it is for." );
		else if( shared_category )
			copy_text( m_warning, "A later file is for this category too. Only the later one is imported." );
		else if( offset_differs( run, start_ticks( page ) ) ) {
			char file_start[ 16 ], here[ 16 ];
			display::format_time( run.m_offset_ticks < 0 ? -run.m_offset_ticks : run.m_offset_ticks, file_start,
			                      sizeof( file_start ) );
			display::format_time( start_ticks( page ), here, sizeof( here ) );
			const fullgame::start_choice_t* choice = start_choice( page );
			char                            start[ 48 ]{ };
			if( choice )
				std::snprintf( start, sizeof( start ), " (%s)", choice->m_name );
			// "5.00 in" for a run already going, "at -1.50" for a countdown.
			std::snprintf(
			    m_warning, sizeof( m_warning ),
			    "LiveSplit starts this run %s%s%s; the client starts it at %s%s. Times are imported unchanged.",
			    run.m_offset_ticks < 0 ? "at -" : "", file_start, run.m_offset_ticks < 0 ? "" : " in", here, start );
		}

		std::size_t skipped_count = 0;
		for( std::size_t index = 0; index < run.m_segments.size( ) && m_row_count < m_rows.size( ); ++index ) {
			const lss_segment_t& segment = run.m_segments[ index ];
			segment_row_t&       row     = m_rows[ m_row_count++ ];
			const std::int32_t   split   = index < page.m_match.size( ) ? page.m_match[ index ] : skipped;
			row.m_id                     = static_cast< std::int32_t >( index ) + segment_id_base;
			row.m_index                  = static_cast< std::int32_t >( index );
			const std::string name{ segment_name( segment.m_name ) };
			copy_text( row.m_name, name.empty( ) ? display::missing_text : name.c_str( ) );
			copy_text( row.m_section, section_opened( run, index ).c_str( ) );
			display::format_time( segment.m_pb_ticks, row.m_pb, sizeof( row.m_pb ) );
			display::format_time( segment.m_gold_ticks, row.m_gold, sizeof( row.m_gold ) );
			row.m_skipped = split == skipped;
			copy_text( row.m_value, row.m_skipped ? skip_label : page.m_route.m_splits[ split ].m_name );
			skipped_count += row.m_skipped ? 1 : 0;
		}

		if( page.m_category ) {
			char pb[ 16 ];
			display::format_time( page.m_plan.m_import.m_pb_ticks, pb, sizeof( pb ) );
			int written = std::snprintf( m_summary, sizeof( m_summary ), "PB %s · %u golds · %u PBs in its history", pb,
			                             static_cast< unsigned >( page.m_plan.m_golds.size( ) ),
			                             static_cast< unsigned >( page.m_plan.m_history.size( ) ) );
			if( skipped_count && written > 0 && static_cast< std::size_t >( written ) < sizeof( m_summary ) )
				std::snprintf( m_summary + written, sizeof( m_summary ) - static_cast< std::size_t >( written ),
				               " · %u segment%s skipped", static_cast< unsigned >( skipped_count ),
				               plural( static_cast< std::uint32_t >( skipped_count ) ) );
		} else
			copy_text( m_summary, display::missing_text );

		// the history: "412 attempts: 380 resets and 32 finished runs in 38
		// sessions, 2019-04-02 to 2026-11-30", and what only counts.
		const history_summary_t& history = page.m_history;
		const std::uint32_t      total   = std::max< std::uint32_t >( run.m_attempt_count,
		                                                              static_cast< std::uint32_t >( run.m_attempts.size( ) ) );
		if( history.m_attempts ) {
			char first[ 16 ], last[ 16 ];
			format_day( history.m_first_at, first, sizeof( first ) );
			format_day( history.m_last_at, last, sizeof( last ) );
			int written = std::snprintf( m_history, sizeof( m_history ),
			                             "%u attempt%s: %u reset%s and %u finished run%s in %u session%s, %s to %s",
			                             static_cast< unsigned >( history.m_attempts ), plural( history.m_attempts ),
			                             static_cast< unsigned >( history.m_resets ), plural( history.m_resets ),
			                             static_cast< unsigned >( history.m_finished ), plural( history.m_finished ),
			                             static_cast< unsigned >( history.m_sessions ), plural( history.m_sessions ),
			                             first, last );
			if( total > history.m_attempts && written > 0 &&
			    static_cast< std::size_t >( written ) < sizeof( m_history ) )
				std::snprintf( m_history + written, sizeof( m_history ) - static_cast< std::size_t >( written ),
				               " · %u older only counted", static_cast< unsigned >( total - history.m_attempts ) );
		} else if( total )
			std::snprintf( m_history, sizeof( m_history ), "%u attempt%s counted; the file keeps no history of them",
			               static_cast< unsigned >( total ), plural( total ) );
		else
			copy_text( m_history, "No attempts yet" );

		// what stays behind: LiveSplit's other comparisons.
		if( !run.m_comparisons.empty( ) ) {
			std::string names;
			for( const std::string& comparison : run.m_comparisons )
				names += ( names.empty( ) ? "" : ", " ) + comparison;
			std::snprintf( m_skipped, sizeof( m_skipped ),
			               "Not imported: %s. The client compares with your PB and golds.", names.c_str( ) );
		}

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}
}
