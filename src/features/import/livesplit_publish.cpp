#include "livesplit_import.h"

#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// what the LiveSplit import's review shows of the page picked.
namespace p2sr::livesplit_import {
	namespace {
		// the date of a unix time in local time: "2026-11-30".
		// local date and time, cut after the date.
		void format_day( std::int64_t at, char* out, std::size_t size ) {
			char date[ 32 ]{ };
			display::format_local_date( at, date, sizeof( date ) );

			const char* space = std::strchr( date, ' ' );
			if( space )
				date[ space - date ] = '\0';

			copy_text( out, size, date );
		}
	}

	// what every state of the screen shares.
	void LivesplitImport::publish( ) {
		m_busy_shown     = busy( );
		m_applying_shown = m_apply != nullptr;
		m_empty_shown    = m_pages.empty( );
		copy_text( m_import_label, m_pages.size( ) > 1 ? "Import all" : "Import" );

		// a running import writes its own progress.

		if( !m_apply ) {
			m_progress = 0;
			copy_text( m_progress_text, m_read ? "Reading the splits files" : "" );
		}

		m_category_rows[ 0 ].m_id = category_id;
		m_row_count               = 0;
		m_warning[ 0 ]            = '\0';
		m_skipped[ 0 ]            = '\0';
		m_history[ 0 ]            = '\0';

		// the tabs, then the page or the empty screen.

		publish_pages( );

		if( !m_pages.empty( ) )
			publish_page( *m_pages[ m_page ] );
		else {
			m_file[ 0 ]   = '\0';
			m_source[ 0 ] = '\0';
			copy_text( m_category_rows[ 0 ].m_value, "Choose a category" );
			m_chapters_shown = false;
			copy_text( m_summary, "" );
		}

		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// one file has no tabs.
	void LivesplitImport::publish_pages( ) {
		m_page_row_count = m_pages.size( ) > 1 ? m_pages.size( ) : 0;
		for( std::size_t index = 0; index < m_page_row_count; ++index ) {
			page_row_t& row = m_page_rows[ index ];
			row.m_index     = static_cast< std::int32_t >( index );
			row.m_selected  = index == m_page;
			copy_text( row.m_name, m_pages[ index ]->m_name.c_str( ) );
		}

		// is there anything to import?

		m_can_import = std::any_of( m_pages.begin( ), m_pages.end( ), []( const std::shared_ptr< page_t >& page ) {
			return page->m_category != nullptr;
		} );
	}

	// the file and its category.

	void LivesplitImport::publish_page( const page_t& page ) {
		copy_text( m_file, page.m_name.c_str( ) );
		copy_text( m_category_rows[ 0 ].m_value, page.m_category ? page.m_category->m_name : "Choose a category" );
		m_chapters_shown = page.m_chapters;

		// then what the review says about it.

		describe_file( page.m_run );
		describe_warning( page );
		const std::size_t skipped_count = publish_segments( page );
		describe_summary( page, skipped_count );
		describe_history( page );
	}

	// what the file says about itself, its speedrun.com variables too.
	void LivesplitImport::describe_file( const lss_run_t& run ) {
		std::string about = run.m_category.empty( ) ? std::string{ "No category name" } : run.m_category;
		std::string details;

		for( const lss_variable_t& variable : run.m_variables )
			details += ( details.empty( ) ? "" : ", " ) + variable.m_value;

		if( !run.m_platform.empty( ) )
			details += ( details.empty( ) ? "" : ", " ) + run.m_platform;

		if( !details.empty( ) )
			about += " (" + details + ")";

		// game, category, segment count and timing method.

		std::snprintf( m_source, sizeof( m_source ), "%s · %s · %u segments · %s",
		               run.m_game.empty( ) ? "No game name" : run.m_game.c_str( ), about.c_str( ),
		               static_cast< unsigned >( run.m_segments.size( ) ), run.m_game_time ? "Game Time" : "Real Time" );
	}

	// the warnings, most important first.
	void LivesplitImport::describe_warning( const page_t& page ) {
		const lss_run_t& run             = page.m_run;
		bool             shared_category = false;

		// does a later file take this category's place?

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
			const bool  countdown = run.m_offset_ticks < 0;
			const char* before    = countdown ? "at -" : "";
			const char* after     = countdown ? "" : " in";
			std::snprintf(
			    m_warning, sizeof( m_warning ),
			    "LiveSplit starts this run %s%s%s; the client starts it at %s%s. Times are imported unchanged.", before,
			    file_start, after, here, start );
		}
	}

	std::size_t LivesplitImport::publish_segments( const page_t& page ) {
		const lss_run_t& run           = page.m_run;
		std::size_t      skipped_count = 0;

		// one row per segment, as many as the screen holds.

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

			// the client's split it goes to.
			copy_text( row.m_value, row.m_skipped ? skip_label : page.m_route.m_splits[ split ].m_name );
			skipped_count += row.m_skipped ? 1 : 0;
		}

		return skipped_count;
	}

	void LivesplitImport::describe_summary( const page_t& page, std::size_t skipped_count ) {
		// PB, golds and history, then what was skipped.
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
		}
		else
			copy_text( m_summary, display::missing_text );
	}

	// the history: "412 attempts: 380 resets and 32 finished runs in 38
	// sessions, 2019-04-02 to 2026-11-30", and what only counts.
	void LivesplitImport::describe_history( const page_t& page ) {
		const lss_run_t&         run     = page.m_run;
		const history_summary_t& history = page.m_history;
		const auto               listed  = static_cast< std::uint32_t >( run.m_attempts.size( ) );

		// how many attempts there are in all, listed or only counted.
		const std::uint32_t total = std::max( run.m_attempt_count, listed );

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
		}
		else if( total )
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
	}
}
