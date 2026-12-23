#include "livesplit_import.h"

#include "clock.h"
#include "display_format.h"
#include "files.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

		bool setting_on( const Config* config, const char* name ) {
			const setting_id_t setting = config ? config->find( name ) : invalid_setting;
			return setting != invalid_setting && config->toggle( setting );
		}

		// a file name without its .lss: "Portal 2 - Single Player".
		std::string shown_name( const std::string& file ) {
			// cut the extension, when there is one.
			const std::size_t dot = file.rfind( '.' );
			return dot != std::string::npos && dot > 0 && equal_without_case( file.substr( dot ).c_str( ), ".lss" )
			           ? file.substr( 0, dot )
			           : file;
		}
	}

	LivesplitImport::~LivesplitImport( ) {
		remove( );
	}

	bool LivesplitImport::install( const sources_t& sources ) {
		remove( );
		m_sources = sources;

		// nothing works without a store.
		if( !m_sources.m_store )
			return false;

		// the Settings row and its remembered values.
		if( Config* config = m_sources.m_config )
			add_settings( *config );

		// what the dropdowns ask.
		Dropdown::source_t source{ };
		source.m_context = this;
		source.m_fill    = &fill_dropdown;
		source.m_pick    = &pick_dropdown;
		source.m_step    = &step_dropdown;

		m_installed = true;

		// the screen with its model, or the dropdowns alone for the tests.
		if( Ui* ui = m_sources.m_ui ) {
			m_model     = ui->create_model( model_name );
			m_installed = m_model != invalid_model && bind_model( ) && ui->add_screen( screen_id, document ) &&
			              m_dropdown.bind( *ui, m_model, source );
		}
		else
			m_dropdown.set_source( source );

		publish( );
		return m_installed;
	}

	void LivesplitImport::add_settings( Config& config ) {
		// the Settings row's place: a toggle that is never read, shown as
		// the row's two buttons.
		find_or_add( config, { row_setting, "client", row_section, "Import LiveSplit splits",
		                       "Bring over your PB, golds and every attempt with its resets from LiveSplit's splits "
		                       "files (.lss).",
		                       setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );

		// the date of the last import, and LiveSplit's folder.
		m_imported_setting = find_or_add( config, { imported_setting, "client", row_section, "Imported at",
		                                            "When the last LiveSplit import was made.", setting_type_t::text,
		                                            0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		m_folder_setting = find_or_add( config, { folder_setting, "client", row_section, "LiveSplit folder",
		                                          "Where LiveSplit's settings.cfg is.", setting_type_t::text, 0.0, 0.0,
		                                          0.0, "", nullptr, 0, setting_store_t::state } );

		// show what was remembered.
		set_imported( m_imported_setting != invalid_setting
		                  ? std::strtoll( config.text( m_imported_setting ), nullptr, 10 )
		                  : 0 );
		m_folder = m_folder_setting != invalid_setting ? config.text( m_folder_setting ) : "";
	}

	bool LivesplitImport::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };

		// text and state.
		bind.value( "file", m_file );
		bind.value( "source", m_source );
		bind.value( "summary", m_summary );
		bind.value( "history", m_history );
		bind.value( "skipped_note", m_skipped );
		bind.value( "warning", m_warning );
		bind.value( "progress_text", m_progress_text );
		bind.value( "import_label", m_import_label );
		bind.value( "empty_note", m_empty_note );
		bind.value( "progress", m_progress );
		bind.value( "can_import", m_can_import );
		bind.value( "chapters", m_chapters_shown );
		bind.value( "empty", m_empty_shown );
		bind.value( "busy", m_busy_shown );
		bind.value( "applying", m_applying_shown );

		// the lists.
		bind.list( "pages", page_fields, m_page_rows.data( ), m_page_row_count );
		bind.list( "category_rows", category_fields, m_category_rows.data( ), m_category_count );
		bind.list( "segments", segment_fields, m_rows.data( ), m_row_count );

		// the buttons and keys.
		bind.event< &LivesplitImport::apply >( "import" );
		bind.event< &LivesplitImport::close >( "close" );
		bind.event< &LivesplitImport::choose_file >( "choose" );
		bind.event< &LivesplitImport::find_files >( "find" );
		bind.event< &LivesplitImport::remove_page >( "remove_page" );
		bind.event( "page", &page_event );
		bind.event( "toggle_chapters", &toggle_chapters_event );
		bind.event< &LivesplitImport::key >( "key" );

		return bind.m_bound;
	}

	void LivesplitImport::page_event( void* context, const char* const* arguments, std::size_t count ) {
		std::int32_t index{ };

		if( argument_number( arguments, count, index ) && index >= 0 )
			static_cast< LivesplitImport* >( context )->set_page( static_cast< std::size_t >( index ) );
	}

	void LivesplitImport::toggle_chapters_event( void* context, const char* const*, std::size_t ) {
		auto& screen = *static_cast< LivesplitImport* >( context );
		screen.set_chapters( !screen.chapters( ) );
	}

	// the category's dropdown lists every category; a segment's, Skip and the route.
	bool LivesplitImport::fill_dropdown( void* context, std::int32_t owner, Dropdown& dropdown ) {
		auto& screen = *static_cast< LivesplitImport* >( context );
		// no page to change, or an import holds them.
		if( screen.m_pages.empty( ) || screen.m_apply )
			return false;

		const page_t& page = *screen.m_pages[ screen.m_page ];

		// the category's own dropdown.
		if( owner == category_id ) {
			for( const fullgame::category_t& category : fullgame::categories )
				dropdown.add( category.m_name, &category == page.m_category );

			return true;
		}

		// a segment's: Skip, then the route's splits.
		const auto segment = static_cast< std::size_t >( owner - segment_id_base );
		if( owner < segment_id_base || segment >= page.m_match.size( ) || !page.m_category )
			return false;

		dropdown.add( skip_label, page.m_match[ segment ] == skipped );

		for( std::size_t index = 0; index < page.m_route.m_count; ++index )
			dropdown.add( page.m_route.m_splits[ index ].m_name,
			              page.m_match[ segment ] == static_cast< std::int32_t >( index ) );

		return true;
	}

	void LivesplitImport::pick_dropdown( void* context, std::int32_t owner, std::size_t index ) {
		auto& screen = *static_cast< LivesplitImport* >( context );

		// a category, or a segment's split; the row before the first split is Skip.
		if( owner == category_id )
			screen.set_category( index );
		else if( owner >= segment_id_base )
			screen.set_split( static_cast< std::size_t >( owner - segment_id_base ),
			                  static_cast< std::int32_t >( index ) - 1 );
	}

	void LivesplitImport::step_dropdown( void* context, std::int32_t owner, std::int32_t direction ) {
		auto& screen = *static_cast< LivesplitImport* >( context );
		if( screen.m_pages.empty( ) )
			return;

		const page_t& page = *screen.m_pages[ screen.m_page ];

		// one category on or back, without wrapping.
		if( owner == category_id ) {
			const std::ptrdiff_t at   = page.m_category ? page.m_category - fullgame::categories : -1;
			const std::ptrdiff_t next = at + direction;
			if( next >= 0 && next < static_cast< std::ptrdiff_t >( fullgame::category_count ) )
				screen.set_category( static_cast< std::size_t >( next ) );

			return;
		}

		// one split on or back, Skip included.
		const auto segment = static_cast< std::size_t >( owner - segment_id_base );
		if( owner < segment_id_base || segment >= page.m_match.size( ) )
			return;

		const std::int32_t next = page.m_match[ segment ] + direction;
		if( next >= skipped && next < static_cast< std::int32_t >( page.m_route.m_count ) )
			screen.set_split( segment, next );
	}

	void LivesplitImport::remove( ) {
		// an import being built finishes first: it holds the store.
		if( m_apply_thread.joinable( ) )
			m_apply_thread.join( );

		// drop the listeners and the screen.
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->remove_screen( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		// forget everything.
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
		// a pick that has ended starts the read, or says why it couldn't.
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
			}
			else if( done == os::pick_status_t::unavailable && m_sources.m_ui ) {
				char text[ 192 ];
				std::snprintf( text, sizeof( text ), "The file picker couldn't open: %s.", pick->m_problem.c_str( ) );
				m_sources.m_ui->toast( text, toast_t::error );
			}
		}

		// a finished read becomes pages.
		if( m_read && m_read->m_done.load( std::memory_order_acquire ) ) {
			const std::shared_ptr< read_job_t > read = std::move( m_read );
			take_read( *read );
		}

		// a finished import is taken in; a running one shows its progress.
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

		// the screen shows whether something is going.
		const bool busy_now = busy( );
		if( busy_now != m_busy_shown )
			publish( );

		// nothing left to wait for.
		if( !busy_now && m_listening ) {
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;
		}
	}

	bool LivesplitImport::review( lss_run_t run, const char* file_name, const char* path ) {
		if( !m_installed || m_apply )
			return false;

		// more segments than the screen can list.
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

		// a new file needs a free place.
		if( index == m_pages.size( ) ) {
			if( m_pages.size( ) >= max_pages ) {
				if( m_sources.m_ui )
					m_sources.m_ui->toast( "The review holds 12 files at most: import these first.", toast_t::warning );

				return false;
			}

			m_pages.push_back( nullptr );
		}

		// read the file's setup and category, then build its page.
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

		// the page shown.
		page_t& page = *m_pages[ m_page ];
		// is there such a segment and split?
		if( !page.m_category || segment >= page.m_match.size( ) )
			return false;

		if( split < skipped || split >= static_cast< std::int32_t >( page.m_route.m_count ) )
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

		// take the pages that have a category.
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

		// build them on a thread, or here when none can start.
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

		// the attempts of all pages together.
		for( const std::shared_ptr< page_t >& page : job.m_pages ) {
			build_attempts( page->m_run, *page->m_category, page->m_key, page->m_route, page->m_match, attempts,
			                splits );
			job.m_built.store( static_cast< std::uint32_t >( attempts.size( ) ), std::memory_order_relaxed );
		}

		// sessions span the pages.
		job.m_sessions = group_sessions( attempts );
		job.m_attempts = static_cast< std::uint32_t >( attempts.size( ) );

		// the store: splits, then attempts.
		for( const std::shared_ptr< page_t >& page : job.m_pages ) {
			const import_plan_t& plan = page->m_plan;
			job.m_store->import_splits( plan.m_import, { plan.m_pb_splits.data( ), plan.m_pb_splits.size( ) },
			                            { plan.m_golds.data( ), plan.m_golds.size( ) },
			                            { plan.m_history.data( ), plan.m_history.size( ) } );
		}

		job.m_store->import_attempts( store_source, attempts.data( ), attempts.size( ), splits.data( ),
		                              splits.size( ) );
		job.m_done.store( true, std::memory_order_release );
	}

	void LivesplitImport::finish_apply( ) {
		if( !m_apply )
			return;

		// wait for the thread.
		if( m_apply_thread.joinable( ) )
			m_apply_thread.join( );

		const std::shared_ptr< apply_job_t > job = std::move( m_apply );
		set_imported( unix_time( ) );

		// say what came in.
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
			}
			else
				std::snprintf(
				    text, sizeof( text ), "Imported %u categories from LiveSplit: %u attempts in %u session%s.",
				    static_cast< unsigned >( job->m_pages.size( ) ), static_cast< unsigned >( job->m_attempts ),
				    static_cast< unsigned >( job->m_sessions ), plural( job->m_sessions ) );

			m_sources.m_ui->toast( text, toast_t::success );
		}

		// the review is done.
		m_pages.clear( );
		m_page = 0;
		close( );
		publish( );
	}

	// remembered in the config, so Undo and the date are there next start.
	void LivesplitImport::set_imported( std::int64_t at ) {
		// the date and its note.
		m_imported_at        = at > 0 ? at : 0;
		m_imported_note[ 0 ] = '\0';

		if( m_imported_at ) {
			char date[ 32 ]{ };
			display::format_local_date( m_imported_at, date, sizeof( date ) );
			std::snprintf( m_imported_note, sizeof( m_imported_note ), "Imported %s", date );
		}

		// keep it in the config; "" after Undo.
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
		// clear what an earlier category left.
		page.m_route = { };
		page.m_match.assign( page.m_run.m_segments.size( ), skipped );
		page.m_plan     = { };
		page.m_key[ 0 ] = '\0';

		if( !page.m_category )
			return;

		// build it for this one.
		category_route( *page.m_category, page.m_chapters, page.m_route );
		match_segments( page.m_run, page.m_route, page.m_match );
		store_key( page );
		build_import( page.m_run, *page.m_category, page.m_key, page.m_route, page.m_match, page.m_plan );
	}
}
