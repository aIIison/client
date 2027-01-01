#include "fullgame_menu_view.h"

#include "display_format.h"
#include "folders.h"
#include "text.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// what the Full game screen shows of the store and the save folders.
namespace p2sr::fullgame {
	// -- the saves --

	save_t newest_save( const char* folder ) {
		save_t save{ };

		// no folder, no saves.
		if( !folder || !folder[ 0 ] )
			return save;

		namespace fs = std::filesystem;
		std::error_code    error;
		fs::file_time_type newest{ };

		const fs::directory_options            options = fs::directory_options::skip_permission_denied;
		fs::recursive_directory_iterator       entry{ fs::u8path( folder ), options, error };
		const fs::recursive_directory_iterator end;

		for( ; !error && entry != end; entry.increment( error ) ) {
			// the folder and those just below it, no deeper.
			if( entry.depth( ) > 1 ) {
				entry.disable_recursion_pending( );
				continue;
			}

			if( !entry->is_regular_file( error ) || entry->path( ).extension( ) != ".sav" )
				continue;

			// newer than the newest so far? the game can only load one whose name is text.
			const fs::file_time_type written = entry->last_write_time( error );
			const std::string        name    = path_text( entry->path( ).stem( ) );
			if( error || name.empty( ) || ( save.m_found && written <= newest ) )
				continue;

			save.m_found = true;
			newest       = written;
			copy_text( save.m_name, name );
		}

		// how long ago it was.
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

	saves_found_t find_run_saves( const char* run_saves ) {
		const bool    has_folder = run_saves && run_saves[ 0 ];
		saves_found_t found{ };

		for( std::size_t index = 0; index < start_choice_count; ++index ) {
			// a new game needs no save.
			const char* save = start_choices[ index ].m_save;
			if( !save ) {
				found[ index ] = true;
				continue;
			}

			if( !has_folder )
				continue;

			// the client brings the rest.
			const std::filesystem::path file = std::filesystem::u8path( run_saves ) / ( std::string{ save } + ".sav" );
			std::error_code             error;
			found[ index ] = std::filesystem::is_regular_file( file, error );
		}

		return found;
	}

	// -- what the screen shows --

	group_t category_group( const category_t& category ) noexcept {
		if( category.m_coop )
			return std::strcmp( category.m_first_map, coop_start.m_map ) == 0 ? group_t::full_game : group_t::courses;

		const rule_t& last_end   = category.m_ends[ category.m_end_count - 1 ];
		const bool    to_the_end = std::strcmp( last_end.m_map, sp_end.m_map ) == 0;

		return category.m_start_choice && to_the_end ? group_t::full_game : group_t::chapters;
	}

	std::vector< std::size_t > group_categories( group_t group, bool experimental ) {
		// the experimental ones come last, when they are listed.
		std::vector< std::size_t > places;

		for( const bool listed_last : { false, true } ) {
			if( listed_last && !experimental )
				break;

			for( std::size_t index = 0; index < category_count; ++index ) {
				const category_t& category = categories[ index ];

				// the table's order otherwise.
				if( category.m_experimental == listed_last && category_group( category ) == group )
					places.push_back( index );
			}
		}

		return places;
	}

	namespace {
		// a category's row in the list, from its stats.
		category_row_t category_row( std::size_t index, const chamber_stats_t& stats ) {
			category_row_t row{ };
			row.m_index = static_cast< std::int32_t >( index );
			copy_text( row.m_name, categories[ index ].m_name );
			display::format_time( stats.m_pb_ticks, row.m_pb, sizeof( row.m_pb ) );

			return row;
		}

		// the selected category's card, its runs kept under key.
		void show_card( const Store& store, std::size_t index, const char* key, const chamber_stats_t& stats,
		                menu_view_t& view ) {
			const category_t& category = categories[ index ];
			view.m_category            = static_cast< std::int32_t >( index );
			copy_text( view.m_name, category.m_name );

			// how its runs went.
			view.m_has_pb = stats.m_pb_ticks != no_time;
			display::format_time( stats.m_pb_ticks, view.m_pb, sizeof( view.m_pb ) );

			// the golds along the PB's splits, added up.
			const char*                             map = category.m_first_map;
			std::array< split_t, max_store_splits > golds{ };
			std::array< split_t, max_store_splits > route{ };

			const std::size_t gold_count  = store.gold_splits( map, key, golds.data( ), golds.size( ) );
			const std::size_t route_count = store.pb_splits( map, key, route.data( ), route.size( ) );

			const std::int32_t sum_of_best = timer::sum_of_best( route.data( ), route_count, golds.data( ),
			                                                     gold_count );
			view.m_has_sum_of_best         = sum_of_best != no_time;
			display::format_time( sum_of_best, view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		}

		// single player's start: every choice, a save's only once the client folder has it, with why the
		// others are missing (only a build that skipped the bundling has none).
		void show_starts( const menu_choices_t& choices, menu_view_t& view ) {
			view.m_start_choice = choices.m_category->m_start_choice;
			view.m_start        = static_cast< std::int32_t >( choices.m_start - start_choices );

			// a row for each start, and a note for each save that is missing.
			std::size_t used = 0;

			for( std::size_t index = 0; index < start_choice_count; ++index ) {
				const start_choice_t& choice = start_choices[ index ];
				start_row_t&          row    = view.m_starts[ view.m_start_count++ ];
				row.m_index                  = static_cast< std::int32_t >( index );
				row.m_available              = choices.m_found[ index ];
				copy_text( row.m_name, choice.m_name );

				// say which one is missing.
				if( row.m_available || used >= sizeof( view.m_start_note ) )
					continue;

				const int written = std::snprintf( view.m_start_note + used, sizeof( view.m_start_note ) - used,
				                                   "%sThe %s is missing from this client: reinstall it to add it.",
				                                   used ? " " : "", choice.m_name );
				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}

			// only for a category that offers the starts.
			view.m_has_start_note = view.m_start_choice && used > 0;
		}

		// a chapter's setups: the ones it can start with, and the player's choice of each.
		void show_setups( const menu_choices_t& choices, menu_view_t& view ) {
			const chapter_setup_t offered = chapter_setup( *choices.m_category, true, true );
			view.m_offers_betsrighter     = offered.m_betsrighter;
			view.m_offers_fly             = offered.m_fly;

			view.m_betsrighter = choices.m_betsrighter;
			view.m_fly         = choices.m_fly;
		}

		// Continue: the newest save, and how old it is.
		void show_continue( const save_t& save, menu_view_t& view ) {
			view.m_has_continue = save.m_found;

			if( !save.m_found ) {
				copy_text( view.m_continue, "No save yet" );
				return;
			}

			char ago[ 32 ]{ };
			display::format_ago( save.m_age_seconds, ago, sizeof( ago ) );
			std::snprintf( view.m_continue, sizeof( view.m_continue ), "%s, %s", save_label( save.m_name ), ago );
		}
	}

	namespace {
		// a run's row, for a category with this PB.
		run_row_t run_row( const run_t& run, std::size_t index, std::int32_t pb_ticks ) {
			run_row_t row{ };
			row.m_id          = run.m_id;
			row.m_index       = static_cast< std::int32_t >( index );
			row.m_pb          = run.m_pb && run.m_ticks == pb_ticks;
			row.m_reconnected = run.m_reconnected;
			display::format_time( run.m_ticks, row.m_time, sizeof( row.m_time ) );
			display::format_date( run.m_started_at, row.m_date, sizeof( row.m_date ) );

			return row;
		}
	}

	void show_runs( const Store& store, const char* map, const char* category, run_rows_t& rows ) {
		std::array< run_t, max_store_history > runs{ };
		const std::size_t                      count = store.runs( map, category, runs.data( ), runs.size( ) );

		// an imported PB that is faster than every run here is no row's.
		chamber_stats_t stats{ };
		store.chamber( map, category, stats );

		// another category's rows go, and so do folded ones that leave no room.
		if( rows.m_category != category || rows.m_count + count > rows.m_rows.size( ) ) {
			rows.m_category = category;
			rows.m_count    = 0;
		}

		// the rows there are: each has the next run, or its run is gone.
		std::size_t next = 0;
		for( std::size_t index = 0; index < rows.m_count; ++index ) {
			run_row_t& row = rows.m_rows[ index ];
			if( row.m_gone )
				continue;

			if( next < count && runs[ next ].m_id == row.m_id )
				row = run_row( runs[ next++ ], index, stats.m_pb_ticks );
			else
				row.m_gone = true;
		}

		// the rest comes after them.
		for( ; next < count; ++next, ++rows.m_count )
			rows.m_rows[ rows.m_count ] = run_row( runs[ next ], rows.m_count, stats.m_pb_ticks );

		rows.m_left = static_cast< std::int32_t >( count );
	}

	void build_menu_view( const Store& store, const menu_choices_t& choices, menu_view_t& view ) {
		const group_t group = category_group( *choices.m_category );

		// only the chosen category's group is listed.
		view            = { };
		view.m_category = -1;
		view.m_group    = static_cast< std::int32_t >( group );

		for( const std::size_t index : group_categories( group, choices.m_experimental ) ) {
			// the category's runs are kept under its setups' key.
			const category_t&     category = categories[ index ];
			const chapter_setup_t setup    = chapter_setup( category, choices.m_betsrighter, choices.m_fly );
			char                  key[ max_store_category ]{ };
			store_category( category, key, sizeof( key ), setup );

			chamber_stats_t stats{ };
			store.chamber( category.m_first_map, key, stats );
			view.m_categories[ view.m_category_count++ ] = category_row( index, stats );

			// the chosen one also fills the card.
			if( &category == choices.m_category )
				show_card( store, index, key, stats, view );
		}

		show_starts( choices, view );
		show_setups( choices, view );
		show_continue( choices.m_save, view );
	}
}
