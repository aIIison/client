#include "config.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "elements/dropdown.h"
#include "screen_input.h"

#include "ui_test_support.h"
#include "tests.h"
#include "ui.h"

#include <cstdio>
#include <string>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr::tests {
	namespace {
		// a made-up Video page for the search: two sub-sections.
		void video_entries( void*, settings::search_add_fn_t add, void* sink ) {
			add( sink, { "Resolution", "The size the game draws at.", "Display", "mat_setvideomode", 0, 10 } );
			add( sink, { "Display mode", "Fullscreen, windowed or borderless.", "Display", nullptr, 0, 11 } );
			add( sink, { "Brightness", "How bright the game is.", "Picture", "mat_monitorgamma", 1, 12 } );
		}

		// more rows than the results hold.
		void endless_entries( void*, settings::search_add_fn_t add, void* sink ) {
			for( std::int32_t index = 0; index < 400; ++index )
				add( sink, { "Same row", nullptr, "Rows", nullptr, 0, index } );
		}

		// a query over the test's four pages, as an outline.
		std::string run_search( settings::SettingsSearch& search, const settings::search_page_t* pages,
		                        const char* query ) {
			search.run( query, pages, 4 );
			return search_outline( search );
		}

		bool search_matches_words( settings::SettingsSearch& search, const settings::search_page_t* pages ) {
			// a word of a description, in any case.
			const bool description = run_search( search, pages, "SCALES" ) == "0:Client|1:HUD|2:HUD scale|" &&
			                         search.searching( ) && search.matches( ) == 1;

			// a mod's rows sit under its name.
			const bool owner     = run_search( search, pages, "zeta" ) == "0:Mods|1:zeta|2:Show zeta|2:Restart|";
			const bool pages_too = run_search( search, pages, "resolution" ) == "0:Video|1:Display|2:Resolution|" &&
			                       run_search( search, pages, "mat_monitor" ) == "0:Video|1:Picture|2:Brightness|" &&
			                       run_search( search, pages, "video" ) ==
			                           "0:Video|1:Display|2:Resolution|2:Display mode|1:Picture|2:Brightness|";

			// every word counts, in any order and field.
			const bool words = run_search( search, pages, "hud scale" ) == "0:Client|1:HUD|2:HUD scale|" &&
			                   run_search( search, pages, "  scale   HUD " ) == "0:Client|1:HUD|2:HUD scale|" &&
			                   run_search( search, pages, "hud nothing" ).empty( );

			// a page without rows of its own is found by its name.
			const bool page = run_search( search, pages, "trig" ) == "0:Triggers|2:Open the Triggers page|";
			const bool every =
			    run_search( search, pages, "e" ).rfind( "0:Client|1:HUD|2:HUD scale|1:Timer|2:Show the timer|", 0 ) ==
			        0 &&
			    search_outline( search ).find( "0:Video|" ) != std::string::npos;

			// nothing matches: still searching, no results.
			const bool none = run_search( search, pages, "nothing like this" ).empty( ) && search.searching( ) &&
			                  search.matches( ) == 0 && !search.first_match( );

			return description && owner && pages_too && words && page && every && none;
		}

		bool search_knows_its_matches( settings::SettingsSearch& search, const settings::search_page_t* pages,
		                               const Config& config ) {

			// the results know where each match is.
			run_search( search, pages, "brightness" );
			const settings::search_result_t* first = search.first_match( );

			const bool found = first && first->m_index == 2 && first->m_page == 0 && first->m_section_index == 1 &&
			                   first->m_item == 12 && !search.match( 0 ) && search.match( 2 ) == first &&
			                   std::strcmp( first->m_description, "How bright the game is." ) == 0;
			run_search( search, pages, "Decimal" );
			const settings::search_result_t* digits = search.first_match( );
			const bool                       listed = digits && digits->m_page == -1 &&
			                    digits->m_item == static_cast< std::int32_t >( config.find( "timer_digits" ) ) &&
			                    digits->m_section_index == 0;

			// spaces alone search for nothing; clear ends it.
			const bool blank = run_search( search, pages, "   " ).empty( ) && !search.searching( );
			run_search( search, pages, "hud" );
			search.clear( );
			const bool cleared = !search.searching( ) && *search.result_count( ) == 0;

			return found && listed && blank && cleared;
		}

		// the search over the list's rows and other pages: every word in a label, description, sub-section, name or
		// page label, without case; matches grouped by page and sub-section.
		bool test_settings_search( ) {
			Config config;
			add_settings_fixture( config );
			settings::SettingsModel model( config );
			model.rebuild( );

			// the mods' rows, which the Mods page offers.
			settings::SettingsModel mods( config, true );
			mods.rebuild( );

			settings::search_source_t video{ };
			video.m_entries = &video_entries;
			const settings::search_page_t pages[]{ { "Client", -1, list_source( model ) },
			                                       { "Video", 0, video },
			                                       { "Triggers", 1, {} },
			                                       { "Mods", 2, list_source( mods ) } };

			settings::SettingsSearch search;
			const bool               matched = search_matches_words( search, pages );
			const bool               found   = search_knows_its_matches( search, pages, config );

			// more matches than fit: the first ones, said so.
			settings::search_source_t endless{ };
			endless.m_entries = &endless_entries;
			const settings::search_page_t many[]{ { "Endless", 2, endless } };
			search.run( "same", many, 1 );
			const bool truncated = search.truncated( ) && search.matches( ) == 400 &&
			                       *search.result_count( ) == settings::SettingsSearch::max_results;

			return matched && found && truncated;
		}

		// a key fills the same rows again in place: rows past the results show nothing, only a row that shows
		// something else fades in again, and the same matches change nothing.
		bool test_settings_search_rows( ) {
			settings::search_source_t video{ };
			video.m_entries = &video_entries;
			const settings::search_page_t pages[]{ { "Video", 0, video } };
			settings::SettingsSearch      search;

			const auto turned = [ & ]( std::size_t index ) { return search.results( )[ index ].m_turned; };
			const auto kind   = [ & ]( std::size_t index ) {
                return static_cast< settings::result_kind_t >( search.results( )[ index ].m_kind );
			};

			// "video": the page, Display with two rows, Picture with one.
			search.run( "video", pages, 1 );
			const bool filled = *search.result_count( ) == 6 && search.rows( ) == 6 && search.changed( );
			bool       before[ 6 ]{ };

			for( std::size_t index = 0; index < 6; ++index )
				before[ index ] = turned( index );

			// the same matches: nothing changes.
			search.run( "vid", pages, 1 );
			bool same = !search.changed( ) && *search.result_count( ) == 6;

			for( std::size_t index = 0; index < 6; ++index )
				same = same && turned( index ) == before[ index ];

			// "display": the page, Display and its two rows stay as they
			// were; the rows after them are kept and show nothing.
			search.run( "display", pages, 1 );
			const bool kept   = search.changed( ) && *search.result_count( ) == 4 && search.rows( ) == 6;
			const bool steady = turned( 0 ) == before[ 0 ] && turned( 1 ) == before[ 1 ] &&
			                    turned( 2 ) == before[ 2 ] && turned( 3 ) == before[ 3 ];
			const bool emptied = kind( 4 ) == settings::result_kind_t::none &&
			                     kind( 5 ) == settings::result_kind_t::none && search.results( )[ 5 ].m_index == 5;

			// "brightness": only Brightness under Picture; the second row
			// shows another heading, so it fades in again.
			search.run( "brightness", pages, 1 );
			const bool moved = *search.result_count( ) == 3 && turned( 0 ) == before[ 0 ] &&
			                   turned( 1 ) != before[ 1 ] &&
			                   std::strcmp( search.results( )[ 1 ].m_label, "Picture" ) == 0 &&
			                   kind( 3 ) == settings::result_kind_t::none && search.rows( ) == 6;

			// ending the search keeps the rows, all showing nothing; the
			// next one fills them again and fades every row in.
			search.clear( );
			bool cleared = !search.searching( ) && *search.result_count( ) == 0 && search.rows( ) == 6;

			for( std::size_t index = 0; index < 6; ++index )
				cleared = cleared && kind( index ) == settings::result_kind_t::none;

			search.run( "video", pages, 1 );
			const bool again = search.changed( ) && *search.result_count( ) == 6 &&
			                   kind( 0 ) == settings::result_kind_t::page && search.first_match( ) == search.match( 2 );

			return filled && same && kept && steady && emptied && moved && cleared && again;
		}

		// the screen's row of a setting: 1 on, 0 off, -1 not shown.
		int row_on( settings::SettingsScreen& screen, setting_id_t setting ) {
			const settings::row_t* row = row_of( screen.model( ), setting );
			if( !row )
				return -1;

			return row->m_on ? 1 : 0;
		}

		// a setting changed while Settings is closed isn't worked into the
		// list until something reads it: opening, or a search from a page.
		// while it shows, at once.
		bool test_settings_closed_changes( ) {
			Ui     ui;
			Config config;
			add_settings_fixture( config );
			settings::SettingsScreen screen( config, ui );

			const setting_id_t timer = config.find( "timer_visible" );
			if( !screen.install( ) || !screen.open( ) || !screen.model( ).reveal( timer ) )
				return false;

			config.set_toggle( timer, false );
			const bool live = row_on( screen, timer ) == 0;

			screen.close( );
			config.set_toggle( timer, true );
			const bool kept   = row_on( screen, timer ) == 0;
			const bool opened = screen.open( ) && row_on( screen, timer ) == 1;

			screen.close( );
			config.set_toggle( timer, false );
			screen.set_query( "timer" );
			const bool searched = row_on( screen, timer ) == 0;

			return live && kept && opened && searched;
		}

		// the result a page was asked to show.
		struct shown_result_t {
			std::int32_t m_section{ -2 };
			std::int32_t m_item{ -2 };
		};

		bool show_result( void* context, std::int32_t section, std::int32_t item ) {
			*static_cast< shown_result_t* >( context ) = { section, item };
			return true;
		}

		// Settings open with the made-up Video page as one of its own.
		struct video_settings_t {
			shown_result_t           m_shown;
			Ui                       m_ui;
			Config                   m_config;
			settings::SettingsScreen m_screen{ m_config, m_ui };

			bool open( ) {
				settings::search_source_t video{ };
				video.m_entries = &video_entries;
				video.m_show    = show_result;
				video.m_context = &m_shown;
				add_settings_fixture( m_config );

				return m_screen.install( ) && m_screen.add_page( "video", "Video", "game_options_video" ) &&
				       m_screen.add_search_source( "video", video ) && !m_screen.add_search_source( "nowhere", video ) &&
				       m_screen.open( );
			}

			// a key pressed in the search field: the field's event, then the screen's.
			void press( std::int32_t key ) {
				m_screen.search_key( key );
				m_screen.key( key );
			}
		};

		// the screen's search: a match on the list opens its section with the row highlighted, one on a page asks the
		// page to show it; Escape clears a search before it leaves.
		bool test_settings_search_screen( ) {
			video_settings_t video;
			if( !video.open( ) )
				return false;

			auto& [ shown, ui, config, screen ] = video;

			const std::int32_t scale = static_cast< std::int32_t >( config.find( "sample_scale" ) );
			screen.set_query( "hud scale" );
			const bool searching = screen.search( ).searching( ) &&
			                       search_outline( screen.search( ) ) == "0:HUD & crosshair|1:HUD|2:HUD scale|";
			const bool opened = !screen.open_result( 0 ) && screen.open_result( 2 ) && !screen.search( ).searching( ) &&
			                    screen.highlight( ) == scale &&
			                    settings_outline( screen.model( ) ) == "0:HUD|2:HUD scale|" &&
			                    screen.model( ).page( ) == 1 && screen.model( ).jump_row( ) == 1;

			// a page's match: its source shows it.
			screen.set_query( "brightness" );
			const bool typed = screen.highlight( ) == -1;
			video.press( ui_key::down );
			const bool waited = screen.search( ).searching( ) && shown.m_item == -2;
			video.press( ui_key::enter );
			const bool paged = shown.m_section == 1 && shown.m_item == 12 && !screen.search( ).searching( );

			// Escape: the search first, then the screen.
			screen.set_query( "timer" );
			screen.key( ui_key::escape );
			const bool cleared = !screen.search( ).searching( ) && ui.showing( settings::SettingsScreen::screen_id );
			screen.key( ui_key::escape );
			const bool left = !ui.showing( settings::SettingsScreen::screen_id );

			// opening the list again starts without a search or a highlight.
			screen.set_query( "hud" );
			screen.open( );
			const bool fresh = !screen.search( ).searching( ) && screen.highlight( ) == -1;

			return searching && opened && typed && waited && paged && cleared && left && fresh;
		}

		// Up and Down go through the matches, past the headings, and Enter opens the one they are on: in the field, and
		// on the screen while a search is on. typing starts at the first match again.
		bool test_settings_search_keys( ) {
			video_settings_t video;
			if( !video.open( ) )
				return false;

			settings::SettingsScreen&       screen = video.m_screen;
			const settings::SettingsSearch& search = screen.search( );

			// by their commands' names: Resolution under Display, Brightness under Picture.
			screen.set_query( "mat_" );
			const bool listed = search_outline( search ) == "0:Video|1:Display|2:Resolution|1:Picture|2:Brightness|" &&
			                    search.chosen( ) == 2;
			video.press( ui_key::up );
			const bool top = search.chosen( ) == 2;
			video.press( ui_key::down );
			const bool next = search.chosen( ) == 4;
			video.press( ui_key::down );
			const bool bottom = search.chosen( ) == 4;

			// typing on, and nothing found.
			screen.set_query( "mat_ " );
			const bool again = search.chosen( ) == 2;
			screen.set_query( "nothing like this" );
			video.press( ui_key::down );
			video.press( ui_key::enter );
			const bool none = search.chosen( ) == -1 && search.searching( ) && video.m_shown.m_item == -2;

			// outside the field.
			screen.set_query( "mat_" );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool opened = video.m_shown.m_item == 12 && !search.searching( ) && search.chosen( ) == -1;

			const bool all = listed && top && next && bottom && again && none && opened;
			if( !all )
				std::printf( "\n  listed=%d top=%d next=%d bottom=%d again=%d none=%d opened=%d\n", listed, top, next,
				             bottom, again, none, opened );

			return all;
		}

		// where the first match of a query is, by its description.
		std::string found_at( settings::SettingsScreen& screen, const char* query ) {
			screen.set_query( query );

			for( std::size_t index = 0; index < screen.search( ).rows( ); ++index ) {
				const settings::search_result_t& result = screen.search( ).results( )[ index ];
				if( result.m_kind == static_cast< std::int32_t >( settings::result_kind_t::match ) )
					return result.m_description;
			}

			return "";
		}

		// a row only Session settings has: the search finds it and says where, and when it shows there.
		bool test_settings_search_session( ) {
			Ui     ui;
			Config config;

			for( const char* name : { "savestate_slot", "bookmark_slot", "guest_bookmarks", "guest_savestates",
			                          "feature_load_delay", "feature_prevent_ehm", "ehm_slot", "ehm_serial",
			                          "trigger_view_every_trigger" } )
				config.add( { name, "client", "Practice", name, "What it does.", setting_type_t::integer, 1.0, 0.0, 9.0,
				              nullptr } );

			settings::SettingsScreen screen( config, ui );
			if( !screen.install( ) || !screen.open( ) )
				return false;

			// each of its rows.
			const std::string practice = "In Session settings, from the pause menu in Practice mode";
			const std::string hosting  = "In Session settings, from the pause menu while you host Practice mode in coop";
			const bool        slots    = found_at( screen, "savestate_slot" ) == practice &&
			                   found_at( screen, "bookmark_slot" ) == practice;
			const bool guests = found_at( screen, "guest_bookmarks" ) == hosting &&
			                    found_at( screen, "guest_savestates" ) == hosting;
			const bool delay =
			    found_at( screen, "feature_load_delay" ) == "In Session settings, from the pause menu in coop";

			// EHM: the prevention shows in every mode, the slot and its serial in Practice only.
			const bool ehm = found_at( screen, "feature_prevent_ehm" ) == "In Session settings, from the pause menu" &&
			                 found_at( screen, "ehm_slot" ) == practice && found_at( screen, "ehm_serial" ) == practice;

			// every map trigger: its row shows while Show triggers is on, and the search says so.
			const bool triggers =
			    found_at( screen, "trigger_view_every_trigger" ) == practice + ", while Show triggers is on";

			// what a row does finds it too, though the search shows where it is.
			const bool described = found_at( screen, "what it does ehm_serial" ) == practice;

			return slots && guests && delay && ehm && triggers && described;
		}

		// a choice row shows its label; step wraps around, set takes an id,
		// and only offered ids are taken. the dropdown's list is the offered
		// entries, and picking one does what stepping to it does.
		bool test_settings_choice( ) {
			constexpr setting_choice_t choices[]{
			    { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };
			setting_info_t info{ "compare_with",
			                     "client",
			                     "Timer",
			                     "Compare against",
			                     "What splits are measured against.",
			                     setting_type_t::choice,
			                     0.0,
			                     0.0,
			                     0.0,
			                     "pb" };
			info.m_choices      = choices;
			info.m_choice_count = 3;

			Config                  config;
			const setting_id_t      compare = config.add( info );
			settings::SettingsModel model( config );
			model.rebuild( );

			const settings::row_t& row   = model.rows( )[ 1 ];
			const bool             shown = row.m_type == static_cast< std::int32_t >( setting_type_t::choice ) &&
			                   std::strcmp( row.m_value, "Personal best" ) == 0 && !row.m_note[ 0 ];
			const bool back = model.step( compare, -1 ) && std::strcmp( config.text( compare ), "none" ) == 0 &&
			                  std::strcmp( row.m_value, "Nothing" ) == 0;
			const bool around = model.step( compare, 1 ) && model.step( compare, 1 ) &&
			                    std::strcmp( config.text( compare ), "sum_of_best" ) == 0 &&
			                    model.current_choice( compare ) == 1;
			const bool picked = model.set_value( compare, "none" ) && !model.set_value( compare, "golds" ) &&
			                    !model.toggle( compare ) && model.reset( compare ) &&
			                    std::strcmp( row.m_value, "Personal best" ) == 0;

			const bool list = model.choice_count( compare ) == 3 && model.choice_label( compare, 1 ) == "Sum of best" &&
			                  model.choice_label( compare, 3 ).empty( ) && model.choice_count( invalid_setting ) == 0;
			const bool chosen = model.choose( compare, 2 ) && std::strcmp( config.text( compare ), "none" ) == 0 &&
			                    std::strcmp( row.m_value, "Nothing" ) == 0 && !model.choose( compare, 3 );

			return shown && back && around && picked && list && chosen;
		}

		// a made-up page behind a dropdown: rows 0 (twenty entries) and 1
		// (none), with the picks it was sent.
		struct dropdown_page_t {
			std::string m_log;
			Dropdown    m_dropdown;

			// row 0 lists twenty names, the thirteenth current.
			static bool fill( void*, std::int32_t owner, Dropdown& dropdown ) {
				const char* names[]{ "Alpha", "Bravo", "Charlie", "Delta", "Echo", "Foxtrot", "Golf",
				                     "Hotel", "India", "Juliett", "Kilo", "Lima", "Mike", "November",
				                     "Oscar", "Papa", "Quebec", "Romeo", "Sierra", "Tango" };

				if( owner != 0 )
					return false;

				for( std::size_t index = 0; index < 20; ++index )
					dropdown.add( names[ index ], index == 12 );

				return true;
			}

			static void picked( void* context, std::int32_t owner, std::size_t index ) {
				static_cast< dropdown_page_t* >( context )->m_log += "pick " + std::to_string( owner ) + " " +
				                                                     std::to_string( index ) + ";";
			}

			dropdown_page_t( ) {
				Dropdown::source_t source{ };
				source.m_fill    = fill;
				source.m_pick    = picked;
				source.m_context = this;
				m_dropdown.set_source( source );
			}
		};

		// opening the list and moving through it.
		bool dropdown_moves( dropdown_page_t& page ) {
			Dropdown& dropdown = page.m_dropdown;

			// it opens on the current entry, scrolled into view.
			const bool none = !dropdown.open( 1 ) && !dropdown.open( -1 ) && !dropdown.showing( ) &&
			                  *dropdown.item_count( ) == 0;
			const bool opened = dropdown.open( 0 ) && dropdown.owner( ) == 0 && dropdown.count( ) == 20 &&
			                    dropdown.highlighted( ) == 12 && dropdown.first( ) == 8 &&
			                    *dropdown.item_count( ) == Dropdown::shown_items && dropdown.items( )[ 4 ].m_current &&
			                    dropdown.items( )[ 4 ].m_highlighted &&
			                    std::strcmp( dropdown.items( )[ 4 ].m_label, "Mike" ) == 0 &&
			                    dropdown.items( )[ 0 ].m_index == 8;

			// Down past the shown entries scrolls; Home and End go to the ends.
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::down, -1, 0 );
			const bool moved = dropdown.highlighted( ) == 16 && dropdown.first( ) == 9 &&
			                   dropdown.items( )[ 7 ].m_highlighted;
			dropdown.captured( ui_key::end, -1, 0 );
			const bool end = dropdown.highlighted( ) == 19 && dropdown.first( ) == 12;
			dropdown.captured( ui_key::home, -1, 0 );
			dropdown.captured( ui_key::up, -1, 0 );
			const bool home = dropdown.highlighted( ) == 0 && dropdown.first( ) == 0;
			dropdown.captured( ui_key::page_down, -1, 0 );
			const bool paged = dropdown.highlighted( ) == Dropdown::shown_items;

			// a letter jumps to the next entry starting with it, wrapping.
			dropdown.captured( ui_key::a + ( 't' - 'a' ), -1, 0 );
			const bool jumped = dropdown.highlighted( ) == 19;
			dropdown.captured( ui_key::a + ( 'k' - 'a' ), -1, 0 );
			const bool wrapped = dropdown.highlighted( ) == 10 && dropdown.first( ) <= 10 &&
			                     dropdown.first( ) + Dropdown::shown_items > 10;
			dropdown.captured( ui_key::digit_0 + 7, -1, 0 );
			const bool no_match = dropdown.highlighted( ) == 10;

			// the wheel scrolls without moving the highlight; the mouse moves it.
			const std::size_t first = dropdown.first( );
			dropdown.captured( 0, -1, 1 );
			const bool wheel = dropdown.first( ) == first + 1 && dropdown.highlighted( ) == 10;
			dropdown.hover( 11 );
			const bool hovered = dropdown.highlighted( ) == 11 && page.m_log.empty( );

			const bool all = none && opened && moved && end && home && paged && jumped && wrapped && no_match &&
			                 wheel && hovered;
			if( !all )
				std::printf( "\n  none=%d opened=%d moved=%d end=%d home=%d paged=%d jumped=%d wrapped=%d no_match=%d "
				             "wheel=%d hovered=%d\n",
				             none, opened, moved, end, home, paged, jumped, wrapped, no_match, wheel, hovered );

			return all;
		}

		// picking and closing, from the list dropdown_moves left open.
		bool dropdown_picks_and_closes( dropdown_page_t& page ) {
			Dropdown& dropdown = page.m_dropdown;

			// Enter picks the highlighted entry and closes the list, which keeps
			// its entries while it fades out.
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = page.m_log == "pick 0 11;" && !dropdown.showing( ) &&
			                    *dropdown.item_count( ) == Dropdown::shown_items;
			page.m_log.clear( );

			// Escape and a click outside close it with nothing picked; keys
			// reach a closed list no more.
			dropdown.open( 0 );
			dropdown.captured( ui_key::escape, -1, 0 );
			const bool escaped = !dropdown.showing( ) && page.m_log.empty( );
			dropdown.open( 0 );
			dropdown.captured( 0, 0, 0 );
			const bool outside = !dropdown.showing( ) && page.m_log.empty( );
			dropdown.captured( ui_key::enter, -1, 0 );
			dropdown.pick( 3 );
			const bool closed = page.m_log.empty( );

			// Space picks too; a click picks the entry under it.
			dropdown.open( 0 );
			dropdown.captured( ui_key::space, -1, 0 );
			dropdown.open( 0 );
			dropdown.pick( 2 );
			const bool space = page.m_log == "pick 0 12;pick 0 2;";

			const bool all = picked && escaped && outside && closed && space;
			if( !all )
				std::printf( "\n  picked=%d escaped=%d outside=%d closed=%d space=%d\n", picked, escaped, outside,
				             closed, space );

			return all;
		}

		// the list opens on the current entry; keys move, jump and pick, Escape and a click
		// outside close it, and the wheel scrolls.
		bool test_dropdown( ) {
			dropdown_page_t page;

			return dropdown_moves( page ) && dropdown_picks_and_closes( page );
		}

		// the settings screen's choice rows open the dropdown over the model:
		// picking applies the entry as stepping does.
		bool test_settings_dropdown( ) {
			constexpr setting_choice_t choices[]{
			    { "pb", "Personal best" }, { "sum_of_best", "Sum of best" }, { "none", "Nothing" } };
			setting_info_t info{ "timer_compare",
			                     "client",
			                     "Timer",
			                     "Compare against",
			                     "What splits are measured against.",
			                     setting_type_t::choice,
			                     0.0,
			                     0.0,
			                     0.0,
			                     "pb" };
			info.m_choices      = choices;
			info.m_choice_count = 3;
			setting_info_t toggle{ "timer_show", "client", "Timer", "Show timer", "Shows the timer.",
			                       setting_type_t::toggle, 1.0, 0.0, 1.0, "" };

			Ui                       ui;
			Config                   config;
			const setting_id_t       compare = config.add( info );
			const setting_id_t       show    = config.add( toggle );
			settings::SettingsScreen screen( config, ui );

			if( !screen.install( ) )
				return false;

			// only the choice row opens it, on the current value.
			Dropdown&  dropdown = screen.dropdown( );
			const bool listed   = !dropdown.open( static_cast< std::int32_t >( show ) ) &&
			                    dropdown.open( static_cast< std::int32_t >( compare ) ) && dropdown.count( ) == 3 &&
			                    dropdown.highlighted( ) == 0 && std::strcmp( dropdown.label( 2 ), "Nothing" ) == 0;
			// picking applies the entry.
			dropdown.captured( ui_key::down, -1, 0 );
			dropdown.captured( ui_key::enter, -1, 0 );
			const bool picked = std::strcmp( config.text( compare ), "sum_of_best" ) == 0 && !dropdown.showing( );

			// typing jumps; Escape leaves the value as it was.
			dropdown.open( static_cast< std::int32_t >( compare ) );
			dropdown.captured( ui_key::a + ( 'n' - 'a' ), -1, 0 );
			const bool jumped = dropdown.highlighted( ) == 2;
			dropdown.captured( ui_key::escape, -1, 0 );
			const bool kept = std::strcmp( config.text( compare ), "sum_of_best" ) == 0 && !dropdown.showing( );

			// leaving the screen closes an open list.
			dropdown.open( static_cast< std::int32_t >( compare ) );
			screen.close( );

			return listed && picked && jumped && kept && !dropdown.showing( );
		}

		constexpr test_t tests[]{
		    { "settings search", test_settings_search },
		    { "settings search keeps its rows", test_settings_search_rows },
		    { "settings closed changes", test_settings_closed_changes },
		    { "settings search screen", test_settings_search_screen },
		    { "settings search keys", test_settings_search_keys },
		    { "settings search session rows", test_settings_search_session },
		    { "settings choice", test_settings_choice },
		    { "dropdown", test_dropdown },
		    { "settings dropdown", test_settings_dropdown },
		};
	}

	test_table_t settings_search_tests( ) noexcept {
		return make_table( tests );
	}
}
