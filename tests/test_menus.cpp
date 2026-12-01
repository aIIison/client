#include "config.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame_screen/fullgame_screen.h"
#include "game_maps.h"
#include "practice_screen/practice_screen.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>

namespace p2sr::tests {
	namespace {
		constexpr const char* dash = "\xE2\x80\x94";

		// no copy or make under way.
		constexpr fullgame::save_work_t idle{ -1, -1 };

		// every start's save in the client.
		fullgame::run_saves_t all_saves( ) {
			fullgame::run_saves_t saves{ };
			for( fullgame::run_save_t& save : saves )
				save.m_found = true;

			return saves;
		}

		// the start of a Source save of map, as the game writes it: "JSAV",
		// the version, a size, the symbol count and the table's size, the
		// symbol names (an empty one for an unused slot), then GameHeader's
		// record and its mapName field. tail follows it.
		std::string save_bytes( const char* map, const std::string& tail = { } ) {
			const auto u32 = []( std::string& out, std::uint32_t value ) {
				for( int shift = 0; shift < 32; shift += 8 )
					out += static_cast< char >( value >> shift & 0xFF );
			};
			const auto record = [ & ]( std::string& out, std::uint16_t symbol, const std::string& body ) {
				out += static_cast< char >( body.size( ) & 0xFF );
				out += static_cast< char >( body.size( ) >> 8 );
				out += static_cast< char >( symbol & 0xFF );
				out += static_cast< char >( symbol >> 8 );
				out += body;
			};
			// the names sit in hash slots, so GameHeader and mapName aren't the first.
			const std::string table{ "\0comment\0GameHeader\0\0mapName\0", 29 };
			std::string       save{ "JSAV" };
			u32( save, 116 );
			u32( save, 905 );
			u32( save, 5 );
			u32( save, static_cast< std::uint32_t >( table.size( ) ) );
			save += table;
			record( save, 2, std::string( "\x04\0\0\0", 4 ) );
			std::string name{ map };
			name.resize( 128 );
			record( save, 4, name );
			std::string comment{ map };
			comment.resize( 80, ' ' );
			record( save, 1, comment );

			return save + tail;
		}

		void write_bytes( const std::string& path, const std::string& bytes ) {
			std::ofstream{ std::filesystem::u8path( path ), std::ios::binary } << bytes;
		}

		std::size_t game_index( const char* file ) {
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				if( std::strcmp( game_maps( )[ index ].m_file, file ) == 0 )
					return index;
			}

			return game_map_count;
		}

		// every official map once, single player then coop, in play order,
		// each with a name and a chapter; the transition maps sit where the
		// game plays them.
		bool test_game_maps( ) {
			const cm_map_t* maps = game_maps( );
			bool            once = game_map_count == cm_map_count + transition_map_count;
			for( std::size_t index = 0; index < game_map_count; ++index ) {
				once = once && maps[ index ].m_name && maps[ index ].m_name[ 0 ] && maps[ index ].m_chapter > 0 && game_index( maps[ index ].m_file ) == index;
				// single player first, chapters never going back.
				if( index > 0 ) {
					const cm_map_t& before = maps[ index - 1 ];
					once                   = once && ( before.m_mode == maps[ index ].m_mode ? before.m_chapter <= maps[ index ].m_chapter : before.m_mode == cm_mode_t::single_player );
				}
			}
			for( const cm_map_t& map : cm_maps )
				once = once && game_index( map.m_file ) < game_map_count;

			const bool order = game_index( "sp_a1_intro1" ) == 0 && game_index( "sp_a2_bts6" ) == game_index( "sp_a2_bts5" ) + 1 &&
			                   game_index( "sp_a3_00" ) == game_index( "sp_a2_core" ) + 1 && game_index( "sp_a3_00" ) + 1 == game_index( "sp_a3_01" ) &&
			                   game_index( "sp_a5_credits" ) == game_index( "sp_a4_finale4" ) + 1 && game_index( "mp_coop_start" ) == game_index( "sp_a5_credits" ) + 1 &&
			                   game_index( "mp_coop_lobby_3" ) == game_index( "mp_coop_start" ) + 2 && game_index( "mp_coop_credits" ) == game_index( "mp_coop_paint_longjump_intro" ) + 1;
			const bool chapters = maps[ game_index( "sp_a2_bts6" ) ].m_chapter == 5 && maps[ game_index( "sp_a3_00" ) ].m_chapter == 6 &&
			                      maps[ game_index( "mp_coop_start" ) ].m_chapter == 1 && text_is( maps[ game_index( "sp_a3_00" ) ].m_name, "Long Fall" );

			return once && order && chapters;
		}

		// rows per chapter, numbered; a map's chapter and index.
		bool test_practice_rows( ) {
			practice::map_row_t rows[ practice::max_rows ]{ };
			std::size_t         total{ };
			std::size_t         longest{ };
			for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
				const std::size_t count = practice::build_rows( chapter, rows, practice::max_rows );
				total += count;
				longest = count > longest ? count : longest;
			}

			const std::size_t five = practice::build_rows( 4, rows, practice::max_rows );
			const bool        tube = five > 1 && text_is( rows[ five - 2 ].m_file, "sp_a2_bts6" ) && text_is( rows[ five - 2 ].m_name, "Tube Ride" ) &&
			                  text_is( rows[ five - 1 ].m_file, "sp_a2_core" );
			const std::size_t first    = practice::build_rows( 0, rows, practice::max_rows );
			const bool        numbered = first > 1 && text_is( rows[ 0 ].m_number, "01" ) && text_is( rows[ 1 ].m_number, "02" ) && text_is( rows[ 0 ].m_file, "sp_a1_intro1" );

			std::size_t  chapter{ };
			std::int32_t index{ };
			const bool   found = practice::find_map( "mp_coop_doors", chapter, index ) && chapter == 9 && game_maps( )[ index ].m_file == std::string{ "mp_coop_doors" } &&
			                   !practice::find_map( "nope", chapter, index ) && !practice::find_map( nullptr, chapter, index );

			return total == game_map_count && longest <= practice::max_rows && tube && numbered && found;
		}

		// the newest .sav one folder down, by write time; none in an empty
		// or missing folder.
		bool test_newest_save( ) {
			TempFolder folder{ "saves" };
			const bool empty = !fullgame::newest_save( folder.path( ) ).m_found && !fullgame::newest_save( nullptr ).m_found &&
			                   !fullgame::newest_save( folder.file( "missing" ).c_str( ) ).m_found;

			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "1234" ) ), error );
			for( const char* name : { "1234/autosave.sav", "1234/quick.sav", "1234/quick.tga", "top.sav" } )
				std::ofstream{ std::filesystem::u8path( folder.file( name ) ) } << "save";
			const auto now = std::filesystem::file_time_type::clock::now( );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/autosave.sav" ) ), now - std::chrono::minutes{ 10 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "top.sav" ) ), now - std::chrono::minutes{ 20 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.sav" ) ), now - std::chrono::minutes{ 5 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "1234/quick.tga" ) ), now, error );

			const fullgame::save_t save = fullgame::newest_save( folder.path( ) );
			return empty && save.m_found && text_is( save.m_name, "quick" ) && save.m_age_seconds >= 290 && save.m_age_seconds < 600;
		}

		// a fullgame store: Single Player has two finished runs, one with a
		// faster first split, and a reset; Chapter 3 has one finished run.
		struct fullgame_store_t {
			TempFolder m_folder{ "fullgame_menu" };
			Store      m_store;

			~fullgame_store_t( ) {
				m_store.close( );
			}

			void record( const char* id, attempt_result_t result, std::int32_t first, std::int32_t second ) {
				const fullgame::category_t& category = *fullgame::find_category( id, true );
				attempt_t                   attempt{ };
				copy_text( attempt.m_map, category.m_first_map );
				fullgame::store_category( category, attempt.m_category, sizeof( attempt.m_category ) );
				attempt.m_result = result;
				attempt.m_ticks  = second;
				split_t splits[ 2 ]{ { "Chapter 1", first }, { "Chapter 2", second } };
				m_store.record_attempt( attempt, splits, result == attempt_result_t::finished ? 2 : 0 );
			}

			bool fill( ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;
				record( "sp", attempt_result_t::finished, 6000, 10000 );
				record( "sp", attempt_result_t::finished, 5000, 10600 );
				record( "sp", attempt_result_t::reset, 0, 900 );
				record( "sp_ch3", attempt_result_t::finished, 2000, 3000 );
				m_store.close( );
				return m_store.open( m_folder.path( ) );
			}
		};

		const fullgame::category_t* category( const char* id ) {
			return fullgame::find_category( id, true );
		}

		// the ids of a view's category rows, joined by spaces.
		std::string row_ids( const fullgame::menu_view_t& view ) {
			std::string ids;
			for( std::size_t row = 0; row < view.m_category_count; ++row ) {
				ids += row ? " " : "";
				ids += fullgame::categories[ view.m_categories[ row ].m_index ].m_id;
			}

			return ids;
		}

		// speedrun.com's groups: Full game (Single Player SLA last, only
		// with the experimental switch), Chapters (the SLA ones after them,
		// the same way), Courses (coop, then Solo Co-op).
		bool test_menu_groups( ) {
			fullgame_store_t store;
			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t           view{ };
			const fullgame::save_t          save{ };
			const fullgame::run_saves_t     found = all_saves( );
			const fullgame::start_choice_t& start = fullgame::start_choices[ 0 ];
			const auto                      ids   = [ & ]( const char* id, bool experimental ) {
                fullgame::build_menu_view( store.m_store, *category( id ), experimental, start, found, { }, idle, save, view );
                return row_ids( view );
			};

			const bool full = ids( "sp", false ) == "sp coop_amc coop_any coop_all solo" && view.m_group == 0 &&
			                  ids( "coop_any", true ) == "sp coop_amc coop_any coop_all solo sp_sla" && view.m_group == 0 && ids( "sp_sla", true ) == "sp coop_amc coop_any coop_all solo sp_sla";
			const bool chapters = ids( "sp_ch1", false ) == "sp_ch1 sp_ch2 sp_ch3 sp_ch4 sp_ch5 sp_ch6 sp_ch7 sp_ch8 sp_ch9" && view.m_group == 1 &&
			                      ids( "sp_ch9", true ) ==
			                          "sp_ch1 sp_ch2 sp_ch3 sp_ch4 sp_ch5 sp_ch6 sp_ch7 sp_ch8 sp_ch9 sp_sla_ch1 sp_sla_ch2 sp_sla_ch3 sp_sla_ch4 sp_sla_ch5 sp_sla_ch6 sp_sla_ch7 sp_sla_ch8 sp_sla_ch9";
			const bool courses = ids( "solo_c4", false ) == "coop_c1 coop_c2 coop_c3 coop_c4 coop_c5 coop_c6 solo_c1 solo_c2 solo_c3 solo_c4 solo_c5 solo_c6" && view.m_group == 2;

			// every category is in exactly one group.
			std::size_t grouped = 0;
			for( const char* id : { "sp", "sp_ch1", "coop_c1" } ) {
				ids( id, true );
				grouped += view.m_category_count;
			}

			return full && chapters && courses && grouped == fullgame::category_count;
		}

		// each entry's PB, sum of best and attempts come from its own store
		// key; Continue shows the newest save.
		bool test_menu_view( ) {
			fullgame_store_t store;
			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t       view{ };
			fullgame::save_t            save{ };
			const fullgame::run_saves_t found = all_saves( );
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, fullgame::start_choices[ 0 ], found, { }, idle, save, view );
			// Single Player: PB 10000 ticks (2:46.66), golds 5000 + 4000.
			char pb[ 16 ]{ };
			timer::format_time( 10000, pb, sizeof( pb ) );
			char sum[ 16 ]{ };
			timer::format_time( 9000, sum, sizeof( sum ) );
			char row_pb[ 24 ]{ };
			std::snprintf( row_pb, sizeof( row_pb ), "PB %s", pb );
			const bool sp = view.m_category == 0 && view.m_has_pb && text_is( view.m_pb, pb ) && view.m_has_sum_of_best && text_is( view.m_sum_of_best, sum ) &&
			                view.m_attempts == 3 && text_is( view.m_categories[ 0 ].m_pb, row_pb ) && text_is( view.m_categories[ 1 ].m_pb, "No PB yet" ) &&
			                !view.m_has_continue && text_is( view.m_continue, "No save yet" );

			// Chapter 3: its own run only, under fullgame:sp_ch3.
			fullgame::build_menu_view( store.m_store, *category( "sp_ch3" ), false, fullgame::start_choices[ 0 ], found, { }, idle, save, view );
			char chapter_pb[ 16 ]{ };
			timer::format_time( 3000, chapter_pb, sizeof( chapter_pb ) );
			char chapter_row[ 24 ]{ };
			std::snprintf( chapter_row, sizeof( chapter_row ), "PB %s", chapter_pb );
			const bool chapter = text_is( view.m_name, "Chapter 3: The Return" ) && view.m_has_pb && text_is( view.m_pb, chapter_pb ) && view.m_has_sum_of_best &&
			                     text_is( view.m_sum_of_best, chapter_pb ) && view.m_attempts == 1 && text_is( view.m_categories[ 2 ].m_pb, chapter_row ) &&
			                     text_is( view.m_categories[ 1 ].m_pb, "No PB yet" );

			// a coop category has no runs.
			fullgame::build_menu_view( store.m_store, *category( "coop_all" ), true, fullgame::start_choices[ 0 ], found, { }, idle, save, view );
			const bool coop = view.m_category == 3 && !view.m_has_pb && text_is( view.m_pb, dash ) && !view.m_has_sum_of_best && text_is( view.m_sum_of_best, dash ) &&
			                  view.m_attempts == 0;

			save = { true, "quick", 300 };
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, fullgame::start_choices[ 0 ], found, { }, idle, save, view );
			const bool resume = view.m_has_continue && std::strncmp( view.m_continue, "quick \xC2\xB7 ", 8 ) == 0;

			return sp && chapter && coop && resume;
		}

		// the start choice shows for single player's full game and chapter
		// 1 only; a save the client doesn't have is off; each save's row says
		// how it stands and offers the player's own; Solo Co-op can't start yet.
		bool test_menu_starts( ) {
			fullgame_store_t store;
			if( !store.fill( ) )
				return false;

			fullgame::menu_view_t  view{ };
			const fullgame::save_t save{ };
			fullgame::run_saves_t  found = all_saves( );
			found[ 1 ]                   = { };
			found[ 2 ].m_age_seconds     = 3 * 86400;
			fullgame::own_saves_t own{ };
			own[ 1 ]                              = { true, "SAVE/1/containerridesave.sav", 2 * 86400 };
			const fullgame::start_choice_t& vault = *fullgame::find_start_choice( "vault" );
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, vault, found, own, idle, save, view );
			const fullgame::save_row_t& ride  = view.m_saves[ 0 ];
			const fullgame::save_row_t& kept  = view.m_saves[ 1 ];
			const bool                  shown = view.m_start_choice && view.m_start_count == fullgame::start_choice_count && view.m_start == 2 && view.m_starts[ 0 ].m_available &&
			                   !view.m_starts[ 1 ].m_available && view.m_starts[ 2 ].m_available && text_is( view.m_starts[ 1 ].m_name, "Container Ride save" ) && view.m_playable;
			const bool rows = view.m_save_count == 2 && ride.m_index == 1 && !ride.m_ready && ride.m_own && !ride.m_busy &&
			                  text_is( ride.m_status, "Not set up. Your game has one, made 2 days ago." ) && kept.m_index == 2 && kept.m_ready && !kept.m_own &&
			                  text_is( kept.m_status, "Made 3 days ago" ) && text_is( kept.m_name, "Vault save" );

			// a copy under way: its row says so, and both rows wait.
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, vault, found, own, { 1, -1 }, save, view );
			const bool copying = view.m_saves[ 0 ].m_busy && view.m_saves[ 1 ].m_busy && std::strncmp( view.m_saves[ 0 ].m_status, "Copying", 7 ) == 0;
			found[ 2 ]         = { };
			fullgame::build_menu_view( store.m_store, fullgame::categories[ 0 ], false, vault, found, { }, { -1, 2 }, save, view );
			const bool making = view.m_saves[ 1 ].m_busy && std::strncmp( view.m_saves[ 1 ].m_status, "Play the intro", 14 ) == 0 && text_is( view.m_saves[ 0 ].m_status, "Not set up yet. Make one in a new game." );

			fullgame::build_menu_view( store.m_store, *category( "sp_ch1" ), false, vault, found, own, idle, save, view );
			const bool chapter_one = view.m_start_choice;
			fullgame::build_menu_view( store.m_store, *category( "sp_ch2" ), false, vault, found, own, idle, save, view );
			const bool chapter_two = !view.m_start_choice;

			fullgame::build_menu_view( store.m_store, *category( "solo_c2" ), false, vault, found, own, idle, save, view );
			const bool solo = !view.m_playable && text_is( view.m_unavailable, fullgame::solo_unavailable_text );

			return shown && rows && copying && making && chapter_one && chapter_two && solo;
		}

		// a Source save of sp_a1_intro1 passes; another map's is refused as
		// one; anything else isn't a save, a cut one included.
		bool test_save_check( ) {
			const std::string intro = save_bytes( "sp_a1_intro1", std::string( 4096, 'x' ) );
			const std::string upper = save_bytes( "SP_A1_INTRO1" );
			const std::string other = save_bytes( "sp_a1_intro2" );
			const bool        ok    = fullgame::check_save( intro.data( ), intro.size( ) ) == fullgame::save_check_t::ok &&
			                fullgame::check_save( upper.data( ), upper.size( ) ) == fullgame::save_check_t::ok &&
			                fullgame::check_save( other.data( ), other.size( ) ) == fullgame::save_check_t::other_map;

			const std::string text = "not a save at all, just some text";
			std::string       bad  = intro;
			bad[ 0 ]               = 'X';
			std::string table      = intro;
			table[ 16 ]            = static_cast< char >( 0xFF );  // a table past the end
			const bool refused     = fullgame::check_save( text.data( ), text.size( ) ) == fullgame::save_check_t::not_a_save &&
			                     fullgame::check_save( bad.data( ), bad.size( ) ) == fullgame::save_check_t::not_a_save &&
			                     fullgame::check_save( table.data( ), 60 ) == fullgame::save_check_t::not_a_save &&
			                     fullgame::check_save( intro.data( ), 40 ) == fullgame::save_check_t::not_a_save && fullgame::check_save( nullptr, 0 ) == fullgame::save_check_t::not_a_save;

			TempFolder folder{ "save_check" };
			write_bytes( folder.file( "intro.sav" ), intro );
			const bool files = fullgame::check_save_file( folder.file( "intro.sav" ) ) == fullgame::save_check_t::ok &&
			                   fullgame::check_save_file( folder.file( "missing.sav" ) ) == fullgame::save_check_t::unreadable;

			return ok && refused && files;
		}

		// the client's run saves are found by name in its folder, and only
		// when they pass the check; nothing else counts.
		bool test_run_saves( ) {
			TempFolder                  folder{ "run_saves" };
			const fullgame::run_saves_t none = fullgame::find_run_saves( folder.path( ) );
			const fullgame::run_saves_t null = fullgame::find_run_saves( nullptr );
			write_bytes( folder.file( "p2sr_vault.sav" ), save_bytes( "sp_a1_intro1" ) );
			write_bytes( folder.file( "vault.sav" ), save_bytes( "sp_a1_intro1" ) );
			write_bytes( folder.file( "p2sr_containerride.txt" ), save_bytes( "sp_a1_intro1" ) );
			const fullgame::run_saves_t some = fullgame::find_run_saves( folder.path( ) );
			// a file that isn't a save of the first map doesn't count.
			write_bytes( folder.file( "p2sr_containerride.sav" ), "save" );
			write_bytes( folder.file( "p2sr_vault.sav" ), save_bytes( "sp_a2_laser_intro" ) );
			const fullgame::run_saves_t refused = fullgame::find_run_saves( folder.path( ) );

			return none[ 0 ].m_found && !none[ 1 ].m_found && !none[ 2 ].m_found && null[ 0 ].m_found && !null[ 1 ].m_found && !null[ 2 ].m_found && some[ 0 ].m_found &&
			       !some[ 1 ].m_found && some[ 2 ].m_found && some[ 2 ].m_age_seconds < 60 && refused[ 0 ].m_found && !refused[ 1 ].m_found && !refused[ 2 ].m_found;
		}

		// the player's own saves: vault.sav and containerridesave.sav (any
		// case) one folder below the game's save folder, the newest of each;
		// other files and other depths are ignored, and nothing is opened.
		bool test_own_saves( ) {
			TempFolder      folder{ "own_saves" };
			std::error_code error;
			for( const char* sub : { "111", "222", "222/deeper" } )
				std::filesystem::create_directories( std::filesystem::u8path( folder.file( sub ) ), error );
			const fullgame::own_saves_t none = fullgame::find_own_saves( folder.path( ) );

			for( const char* name : { "vault.sav", "111/vault.sav", "222/Vault.SAV", "222/deeper/containerridesave.sav", "111/quick.sav", "111/vault.tga", "111/vault2.sav" } )
				write_bytes( folder.file( name ), "anything" );
			const auto now = std::filesystem::file_time_type::clock::now( );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "111/vault.sav" ) ), now - std::chrono::hours{ 5 }, error );
			std::filesystem::last_write_time( std::filesystem::u8path( folder.file( "222/Vault.SAV" ) ), now - std::chrono::hours{ 2 }, error );
			const fullgame::own_saves_t vault = fullgame::find_own_saves( folder.path( ) );

			write_bytes( folder.file( "111/containerridesave.sav" ), "anything" );
			const fullgame::own_saves_t both = fullgame::find_own_saves( folder.path( ) );

			const bool empty = !none[ 1 ].m_found && !none[ 2 ].m_found && !fullgame::find_own_saves( nullptr )[ 2 ].m_found;
			const bool found = !vault[ 0 ].m_found && !vault[ 1 ].m_found && vault[ 2 ].m_found && vault[ 2 ].m_path == std::filesystem::u8path( folder.file( "222/Vault.SAV" ) ).generic_u8string( ) &&
			                   vault[ 2 ].m_age_seconds >= 7000 && vault[ 2 ].m_age_seconds < 7400;
			const bool ride = both[ 1 ].m_found && both[ 1 ].m_path == std::filesystem::u8path( folder.file( "111/containerridesave.sav" ) ).generic_u8string( );

			return empty && found && ride;
		}

		// Use your save's copy: a save of the first map lands in the client's
		// folder with its time, the source unchanged; anything else is refused
		// and nothing is written.
		bool test_import_save( ) {
			TempFolder        game{ "import_game" };
			TempFolder        client{ "import_client" };
			const std::string run_saves = client.file( "saves" );
			const std::string bytes     = save_bytes( "sp_a1_intro1", std::string( 200000, 's' ) );
			write_bytes( game.file( "vault.sav" ), bytes );
			std::error_code error;
			const auto      made = std::filesystem::file_time_type::clock::now( ) - std::chrono::hours{ 30 };
			std::filesystem::last_write_time( std::filesystem::u8path( game.file( "vault.sav" ) ), made, error );

			const bool  copied = fullgame::import_save( game.file( "vault.sav" ), run_saves.c_str( ), "p2sr_vault" ) == fullgame::import_result_t::copied;
			std::string copy;
			std::string source;
			const bool  same      = read_file( run_saves + "/p2sr_vault.sav", copy ) && read_file( game.file( "vault.sav" ), source ) && copy == bytes && source == bytes;
			const auto  kept      = std::filesystem::last_write_time( std::filesystem::u8path( game.file( "vault.sav" ) ), error );
			const auto  dated     = std::filesystem::last_write_time( std::filesystem::u8path( run_saves + "/p2sr_vault.sav" ), error );
			const bool  untouched = kept == made && dated == made && game.count( "" ) == 1;
			const auto  found     = fullgame::find_run_saves( run_saves.c_str( ) );
			const bool  listed    = found[ 2 ].m_found && found[ 2 ].m_age_seconds >= 30 * 3600 - 60;

			write_bytes( game.file( "other.sav" ), save_bytes( "sp_a1_intro3" ) );
			write_bytes( game.file( "text.sav" ), "hello" );
			const bool refused = fullgame::import_save( game.file( "other.sav" ), run_saves.c_str( ), "p2sr_containerride" ) == fullgame::import_result_t::other_map &&
			                     fullgame::import_save( game.file( "text.sav" ), run_saves.c_str( ), "p2sr_containerride" ) == fullgame::import_result_t::not_a_save &&
			                     fullgame::import_save( game.file( "missing.sav" ), run_saves.c_str( ), "p2sr_containerride" ) == fullgame::import_result_t::unreadable &&
			                     fullgame::import_save( game.file( "vault.sav" ), nullptr, "p2sr_containerride" ) == fullgame::import_result_t::unwritable &&
			                     !std::filesystem::exists( std::filesystem::u8path( run_saves + "/p2sr_containerride.sav" ), error );

			return copied && same && untouched && listed && refused;
		}

		// entity inputs match a rule by target, input and parameter, ignoring case.
		bool test_save_points( ) {
			const fullgame::rule_t& vault = fullgame::save_points[ 2 ];
			const fullgame::rule_t& ride  = fullgame::save_points[ 1 ];
			return fullgame::input_matches( vault, "@glados", "RunScriptCode", "sp_a1_intro1_vault_start()" ) &&
			       fullgame::input_matches( vault, "@GLaDOS", "runscriptcode", "SP_A1_INTRO1_VAULT_START()" ) &&
			       !fullgame::input_matches( vault, "@glados", "RunScriptCode", "GladosRelaxationVaultPowerUp()" ) && !fullgame::input_matches( vault, "@glados", "RunScriptCode", nullptr ) &&
			       fullgame::input_matches( ride, "transition_out_of_container_rl", "Trigger", "" ) && !fullgame::input_matches( ride, "camera_1", "Trigger", "" ) &&
			       !fullgame::input_matches( ride, nullptr, "Trigger", "" );
		}

		// what the fullgame actions were asked.
		struct fullgame_log_t {
			std::string m_log;

			static bool start( void* context, const char* map, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "practice " : "start ";
				log += map;
				log += ';';
				return true;
			}

			static bool load( void* context, const char* save, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "practice load " : "load ";
				log += save;
				log += ';';
				return true;
			}

			static bool lobby( void* context, const char* map, const char* category, bool practice ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += practice ? "lobby practice " : "lobby ";
				log += map;
				log += " (";
				log += category;
				log += ");";
				return true;
			}

			static bool save( void* context, const char* save ) {
				auto& log = static_cast< fullgame_log_t* >( context )->m_log;
				log += "save ";
				log += save;
				log += ';';
				return true;
			}
		};

		// a screen over a store, a config with the timer's settings, the
		// game's and the client's save folders, and a log of its actions.
		struct fullgame_screen_t {
			fullgame_store_t         m_store;
			TempFolder               m_saves{ "fullgame_saves" };
			TempFolder               m_run_saves{ "fullgame_run_saves" };
			Ui                       m_ui;
			Config                   m_config;
			Events                   m_events;
			fullgame_log_t           m_log;
			setting_id_t             m_category{ invalid_setting };
			setting_id_t             m_start{ invalid_setting };
			fullgame::FullgameScreen m_screen;

			~fullgame_screen_t( ) {
				m_screen.remove( );
			}

			bool install( bool lobby = true ) {
				m_category = m_config.add( { fullgame::category_setting, "client", "Fullgame", "Category", "", setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_category } );
				m_start    = m_config.add( { fullgame::start_setting, "client", "Fullgame", "Single player start", "", setting_type_t::text, 0.0, 0.0, 0.0, fullgame::default_start } );
				fullgame::FullgameScreen::sources_t sources{ };
				sources.m_ui        = &m_ui;
				sources.m_store     = &m_store.m_store;
				sources.m_config    = &m_config;
				sources.m_events    = &m_events;
				sources.m_saves     = m_saves.path( );
				sources.m_run_saves = m_run_saves.path( );
				sources.m_actions   = { &fullgame_log_t::start, &fullgame_log_t::load, lobby ? &fullgame_log_t::lobby : nullptr, &fullgame_log_t::save, &m_log };
				return m_store.fill( ) && m_screen.install( sources );
			}

			// the log since the last call.
			std::string take( ) {
				std::string log;
				log.swap( m_log.m_log );
				return log;
			}
		};

		// keys and groups: the screen opens on the timer's category, Left and
		// Right change the group, Up and Down the category (through the
		// timer's setting); Continue only with a save; no frame while closed.
		bool test_fullgame_screen( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) || fixture.m_events.listener_count( event_t::frame ) != 0 )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			Config&                   config = fixture.m_config;
			const bool                opened = screen.open( ) && fixture.m_ui.showing( fullgame::FullgameScreen::screen_id ) && fixture.m_events.listener_count( event_t::frame ) == 1 &&
			                    screen.view( ).m_group == 0 && screen.view( ).m_category == 0;
			const bool greyed = !screen.view( ).m_has_continue && !screen.resume( );

			screen.key( 92 );  // Right: Chapters, its first category
			const bool chapters = text_is( config.text( fixture.m_category ), "sp_ch1" ) && screen.view( ).m_group == 1;
			screen.key( 93 );  // Down: Chapter 2
			screen.key( 93 );  // Down: Chapter 3
			const bool chapter = text_is( config.text( fixture.m_category ), "sp_ch3" ) && screen.view( ).m_category_count == 9;
			screen.key( 92 );  // Right: Courses
			const bool courses = text_is( config.text( fixture.m_category ), "coop_c1" ) && screen.view( ).m_group == 2;
			screen.key( 92 );  // Right: nothing past Courses
			screen.key( 91 );  // Up: nothing above the first
			const bool edges = text_is( config.text( fixture.m_category ), "coop_c1" );
			screen.select_group( 0 );
			screen.key( 81 );  // Escape
			const bool closed = !fixture.m_ui.showing( fullgame::FullgameScreen::screen_id ) && fixture.m_events.listener_count( event_t::frame ) == 0;

			// a save shows up the next time it opens.
			std::ofstream{ std::filesystem::u8path( fixture.m_saves.file( "autosave.sav" ) ) } << "save";
			screen.open( );
			const bool resumable = screen.view( ).m_has_continue && screen.resume( ) && fixture.take( ) == "load autosave;";

			// a running map closes it.
			game_state_t state{ };
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro1" );
			fixture.m_events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool left = !screen.showing( ) && fixture.m_events.listener_count( event_t::frame ) == 0;

			return opened && greyed && chapters && chapter && courses && edges && closed && resumable && left;
		}

		// Play on Single Player with each start: the map or the save, never
		// switching to practice; Practice switches first; a save the client
		// doesn't have can't be chosen and doesn't start; a chapter starts
		// its first map as a run; Solo Co-op says it can't start yet.
		bool test_fullgame_play( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			Config&                   config = fixture.m_config;
			write_bytes( fixture.m_run_saves.file( "p2sr_containerride.sav" ), save_bytes( "sp_a1_intro1" ) );
			screen.open( );

			const bool new_game = screen.play( ) && screen.practice( ) && fixture.take( ) == "start sp_a1_intro1;practice sp_a1_intro1;";
			screen.key( 72 );  // Enter: Play
			const bool enter = fixture.take( ) == "start sp_a1_intro1;";

			const bool container = screen.select_start( 1 ) && text_is( config.text( fixture.m_start ), "container_ride" ) && screen.view( ).m_start == 1 && screen.play( ) &&
			                       screen.practice( ) && fixture.take( ) == "load p2sr_containerride;practice load p2sr_containerride;";

			// no Vault save: the choice is off, and its row isn't ready.
			const bool refused = !screen.select_start( 2 ) && text_is( config.text( fixture.m_start ), "container_ride" ) && !screen.view( ).m_starts[ 2 ].m_available &&
			                     !screen.view( ).m_saves[ 1 ].m_ready && screen.view( ).m_saves[ 0 ].m_ready;

			// chosen before the save went away: Play says so and starts nothing.
			config.set_text( fixture.m_start, "vault" );
			const bool missing = !screen.play( ) && !screen.practice( ) && fixture.take( ).empty( );

			// once it is there, it loads.
			write_bytes( fixture.m_run_saves.file( "p2sr_vault.sav" ), save_bytes( "sp_a1_intro1" ) );
			const bool vault = screen.play( ) && fixture.take( ) == "load p2sr_vault;";

			// a chapter starts on its first map; chapter 1 from the save.
			screen.select_category( static_cast< std::int32_t >( category( "sp_ch3" ) - fullgame::categories ) );
			const bool chapter = screen.play( ) && screen.practice( ) && fixture.take( ) == "start sp_a2_sphere_peek;practice sp_a2_sphere_peek;";
			screen.select_category( static_cast< std::int32_t >( category( "sp_ch1" ) - fullgame::categories ) );
			const bool chapter_one = screen.play( ) && fixture.take( ) == "load p2sr_vault;";

			screen.select_category( static_cast< std::int32_t >( category( "solo" ) - fullgame::categories ) );
			const bool solo = !screen.view( ).m_playable && !screen.play( ) && !screen.practice( ) && fixture.take( ).empty( );

			return new_game && enter && container && refused && missing && vault && chapter && chapter_one && solo;
		}

		// Use your save: the player's vault.sav is copied in on the worker,
		// its row and start choice come on, the start follows it, and the
		// game's file stays as it was; a file that isn't a save is refused.
		bool test_fullgame_use_save( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			std::error_code           error;
			std::filesystem::create_directories( std::filesystem::u8path( fixture.m_saves.file( "1234" ) ), error );
			const std::string bytes = save_bytes( "sp_a1_intro1", std::string( 5000, 'v' ) );
			write_bytes( fixture.m_saves.file( "1234/vault.sav" ), bytes );
			write_bytes( fixture.m_saves.file( "1234/containerridesave.sav" ), "not a save" );
			screen.open( );
			const bool offered = screen.view( ).m_saves[ 1 ].m_own && screen.view( ).m_saves[ 0 ].m_own && !screen.view( ).m_starts[ 2 ].m_available;

			// waits for the worker through the screen's frames.
			game_state_t state{ };
			const auto   settle = [ & ] {
                for( int frame = 0; frame < 500 && screen.copying( ); ++frame ) {
                    fixture.m_events.dispatch( frame_event_t{ 1, 0.01f, &state } );
                    std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );
                }
                return !screen.copying( );
			};

			const bool  started = screen.use_save( 2 ) && screen.copying( ) && screen.view( ).m_saves[ 1 ].m_busy && !screen.use_save( 1 );
			std::string copy;
			std::string source;
			const bool  copied = settle( ) && read_file( fixture.m_run_saves.file( "p2sr_vault.sav" ), copy ) && copy == bytes &&
			                    read_file( fixture.m_saves.file( "1234/vault.sav" ), source ) && source == bytes && screen.view( ).m_starts[ 2 ].m_available &&
			                    screen.view( ).m_saves[ 1 ].m_ready && !screen.view( ).m_saves[ 1 ].m_busy && text_is( fixture.m_config.text( fixture.m_start ), "vault" );

			// the Container Ride file isn't a save: nothing lands, the start stays.
			const bool refused = screen.use_save( 1 ) && settle( ) && !screen.view( ).m_saves[ 0 ].m_ready &&
			                     !std::filesystem::exists( std::filesystem::u8path( fixture.m_run_saves.file( "p2sr_containerride.sav" ) ), error ) &&
			                     text_is( fixture.m_config.text( fixture.m_start ), "vault" );

			// a new game has no save to use; nothing is in the game's folder for it.
			const bool none = !screen.use_save( 0 ) && !screen.use_save( 7 );

			return offered && started && copied && refused && none && fixture.take( ).empty( );
		}

		// Make one: a new game, then the game's own save under the run save's
		// name on the frame after the save point's input; the start follows
		// it, and nothing listens once it's done. The run's own start first,
		// or another map, ends it without a save.
		bool test_fullgame_make_save( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) || !fixture.m_screen.open( ) )
				return false;

			fullgame::FullgameScreen& screen = fixture.m_screen;
			Events&                   events = fixture.m_events;
			game_state_t              state{ };
			const auto                input = [ & ]( const char* target, const char* name, const char* parameter ) {
                events.dispatch( entity_input_event_t{ target, "logic_relay", name, parameter, 100 } );
			};

			const bool started = screen.make_save( 2 ) && fixture.take( ) == "start sp_a1_intro1;" && events.listener_count( event_t::entity_input ) == 1 &&
			                     screen.view( ).m_saves[ 1 ].m_busy && !screen.make_save( 1 ) && !screen.use_save( 1 );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			input( "camera_intro", "TeleportToView", "" );
			input( "@glados", "RunScriptCode", "sp_a1_intro1_vault_start()" );
			const bool waited = fixture.take( ).empty( );
			events.dispatch( frame_event_t{ 1, 0.01f, &state } );
			const bool saved = fixture.take( ) == "save p2sr_vault;" && text_is( fixture.m_config.text( fixture.m_start ), "vault" ) &&
			                   events.listener_count( event_t::entity_input ) == 0 && events.listener_count( event_t::map_loaded ) == 0;
			events.dispatch( frame_event_t{ 2, 0.01f, &state } );
			const bool once = fixture.take( ).empty( );

			// past the point: the Container Ride's own start came first.
			const bool past = screen.make_save( 1 ) && fixture.take( ) == "start sp_a1_intro1;";
			input( "camera_1", "TeleportPlayerToProxy", "" );
			input( "transition_out_of_container_rl", "Trigger", "" );
			events.dispatch( frame_event_t{ 3, 0.01f, &state } );
			const bool stopped = fixture.take( ).empty( ) && events.listener_count( event_t::entity_input ) == 0;

			// another map.
			const bool left = screen.make_save( 1 ) && fixture.take( ) == "start sp_a1_intro1;";
			events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			input( "transition_out_of_container_rl", "Trigger", "" );
			events.dispatch( frame_event_t{ 4, 0.01f, &state } );
			const bool gone = fixture.take( ).empty( ) && events.listener_count( event_t::map_loaded ) == 0;

			return started && waited && saved && once && past && stopped && left && gone && !screen.make_save( 0 );
		}

		// every coop category (full game and course) goes to the coop lobby
		// on the run's map; without the lobby it says so and starts nothing
		// (#390).
		bool test_fullgame_coop_lobby( ) {
			fullgame_screen_t fixture;
			if( !fixture.install( ) || !fixture.m_screen.open( ) )
				return false;

			bool every = true;
			for( const fullgame::category_t& category : fullgame::categories ) {
				if( !category.m_coop || category.m_session != fullgame::session_t::coop )
					continue;
				if( !fixture.m_config.set_text( fixture.m_category, category.m_id ) )
					return false;
				const bool        started  = fixture.m_screen.play( );
				const std::string expected = std::string( "lobby " ) + category.m_first_map + " (" + category.m_name + ");";
				every                      = every && started && fixture.take( ) == expected;
			}

			fixture.m_config.set_text( fixture.m_category, "coop_c2" );
			const bool practice = fixture.m_screen.practice( ) && fixture.take( ) == "lobby practice mp_coop_fling_3 (Course 2: Mass and Velocity);";

			// no lobby: Play on a coop category fails, and nothing starts.
			fullgame_screen_t alone;
			const bool        refused = alone.install( false ) && alone.m_config.set_text( alone.m_category, "coop_amc" ) && !alone.m_screen.play( ) && alone.take( ).empty( );

			return every && practice && refused;
		}

		// what the practice action was asked.
		bool practice_start( void* context, const char* map ) {
			auto& log = *static_cast< std::string* >( context );
			log += map;
			log += ';';
			return true;
		}

		// it opens at the last map, keys move through it, Enter starts it in
		// practice and remembers it; no frame while closed.
		bool test_practice_screen( ) {
			Ui          ui;
			Config      config;
			Events      events;
			std::string log;

			practice::PracticeScreen            screen;
			practice::PracticeScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = { &practice_start, &log };
			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			const setting_id_t last = config.find( practice::PracticeScreen::last_map_setting );
			config.set_text( last, "sp_a2_bts6" );
			const bool opened = screen.open( ) && ui.showing( practice::PracticeScreen::screen_id ) && screen.chapter( ) == 4 &&
			                    screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a2_bts6" ) ) && events.listener_count( event_t::frame ) == 1;
			screen.close( );
			const bool closed = !ui.showing( practice::PracticeScreen::screen_id ) && events.listener_count( event_t::frame ) == 0;

			// Right: the next chapter's first map; Down and Up; Enter starts it.
			screen.open( );
			screen.key( 92 );
			const bool next = screen.chapter( ) == 5 && screen.selected( ) == static_cast< std::int32_t >( game_index( "sp_a3_00" ) );
			screen.key( 93 );
			screen.key( 93 );
			screen.key( 91 );
			screen.key( 72 );
			const bool started = log == "sp_a3_01;" && text_is( config.text( last ), "sp_a3_01" );

			// coop courses are there too; Escape closes it.
			screen.select_chapter( 9 );
			const bool coop = screen.row_count( ) > 0 && text_is( screen.rows( )[ 0 ].m_file, "mp_coop_start" );
			screen.key( 81 );
			const bool escaped = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;

			// the console's start selects the map, open or not.
			const bool console = screen.start_map( "mp_coop_doors" ) && screen.chapter( ) == 9 && !screen.start_map( "nope" ) && log == "sp_a3_01;mp_coop_doors;";

			screen.remove( );
			return opened && closed && next && started && coop && escaped && console;
		}

		constexpr test_t tests[]{
		    { "game maps", test_game_maps },
		    { "practice rows", test_practice_rows },
		    { "newest save", test_newest_save },
		    { "fullgame menu groups", test_menu_groups },
		    { "fullgame menu view", test_menu_view },
		    { "fullgame menu starts", test_menu_starts },
		    { "fullgame run saves", test_run_saves },
		    { "fullgame save check", test_save_check },
		    { "fullgame own saves", test_own_saves },
		    { "fullgame save import", test_import_save },
		    { "fullgame save points", test_save_points },
		    { "fullgame screen", test_fullgame_screen },
		    { "fullgame screen plays and practices", test_fullgame_play },
		    { "fullgame screen starts coop through the lobby", test_fullgame_coop_lobby },
		    { "fullgame screen uses the player's save", test_fullgame_use_save },
		    { "fullgame screen makes a save", test_fullgame_make_save },
		    { "practice screen", test_practice_screen },
		};
	}

	test_table_t menus_tests( ) noexcept {
		return make_table( tests );
	}
}
