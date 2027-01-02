#include "elements/row_window.h"
#include "private_member.h"
#include "sar_import_test_support.h"
#include "screen_input.h"
#include "tests.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>

// the SAR import's review: its search, folds and choices, and what it says when nothing would change.
namespace p2sr::tests {
	namespace {
		using sar_import::review_line_t;
		using sar_import::review_section_t;
		using sar_import::section_count;
		using sar_import::section_t;

		// where the import looks, and what the review shows.
		std::string SarImport::* g_cfg_folder{ };
		plan_t SarImportScreen::*                                 g_plan{ };
		std::array< std::vector< review_line_t >, section_count > SarImportScreen::* g_lists{ };
		std::array< review_section_t, section_count > SarImportScreen::* g_sections{ };
		std::vector< review_line_t > SarImportScreen::* g_rows{ };
		std::int32_t SarImportScreen::* g_row_total{ };
		std::int32_t SarImportScreen::* g_first{ };
		char ( SarImportScreen::*g_summary )[ 200 ]{ };
	}

	template struct private_member_t< g_cfg_folder, &SarImport::m_cfg_folder >;
	template struct private_member_t< g_plan, &SarImportScreen::m_plan >;
	template struct private_member_t< g_lists, &SarImportScreen::m_lists >;
	template struct private_member_t< g_sections, &SarImportScreen::m_sections >;
	template struct private_member_t< g_rows, &SarImportScreen::m_rows >;
	template struct private_member_t< g_row_total, &SarImportScreen::m_row_total >;
	template struct private_member_t< g_first, &SarImportScreen::m_first >;
	template struct private_member_t< g_summary, &SarImportScreen::m_summary >;

	namespace {
		// ---- the review ------------------------------------------

		// the review over a cfg folder, planned and applied in a bench. There is no window here; the screen plans and
		// binds its lines all the same.
		struct review_t {
			bench_t&         m_bench;
			SarImportScreen& m_screen{ m_bench.m_client.get< SarImportScreen >( ) };

			explicit review_t( bench_t& bench ) : m_bench{ bench } {
			}

			bool start( const char* fixture ) {
				return start_in( fixture_path( ( std::string{ "fixtures/sar_import/" } + fixture ).c_str( ) ) );
			}

			// over a cfg folder the test made.
			bool start( const TempFolder& cfg ) {
				return start_in( cfg.path( ) );
			}

			bool start_in( const std::string& cfg ) {
				m_screen.close( );
				m_bench.m_client.get< SarImport >( ).*g_cfg_folder = cfg;

				return m_screen.open( );
			}

			bool apply( ) {
				return m_bench.sent( m_screen.apply( ) );
			}

			// -- what it shows --

			const plan_t& plan( ) const {
				return m_screen.*g_plan;
			}

			const review_section_t& section( section_t section ) const {
				return ( m_screen.*g_sections )[ static_cast< std::size_t >( section ) ];
			}

			const std::vector< review_line_t >& lines( section_t section ) const {
				return ( m_screen.*g_lists )[ static_cast< std::size_t >( section ) ];
			}

			// null past their count.
			const review_line_t* line( section_t section, std::size_t index ) const {
				return index < lines( section ).size( ) ? &lines( section )[ index ] : nullptr;
			}

			// the list's row, one in view or near it.
			const review_line_t& row( std::int32_t index ) const {
				return ( m_screen.*g_rows )[ row_window_slot( index, SarImportScreen::row_capacity ) ];
			}

			const char* summary( ) const {
				return m_screen.*g_summary;
			}

			// the lines of a section that show, and whether each has a mark.
			std::size_t shown( section_t section, bool* marked = nullptr ) const {
				std::size_t count = 0;

				for( const review_line_t& line : lines( section ) ) {
					if( !line.m_shown )
						continue;

					++count;

					if( marked )
						*marked = *marked && ( std::strstr( line.m_title, "class=\"hit\"" ) ||
						                       std::strstr( line.m_main, "class=\"hit\"" ) ||
						                       std::strstr( line.m_sub, "class=\"hit\"" ) ||
						                       std::strstr( line.m_where, "class=\"hit\"" ) );
				}

				return count;
			}

			std::string count( section_t section ) const {
				return this->section( section ).m_count;
			}
		};

		// a cfg folder of its own with these lines in autoexec.cfg.
		bool review_lines( review_t& review, const TempFolder& folder, const char* lines ) {
			return write_file( folder.file( "autoexec.cfg" ), lines ) && review.start( folder );
		}

		// the change is V's.
		bool binds_v( const bind_change_t& change ) {
			return change.m_code == settings::key_named( "V" );
		}

		// V's old bind, fov_flip: found without case, marked where it is.
		bool search_marks_old_bind( review_t& review, const plan_t& plan ) {
			const std::size_t binds = plan.m_binds.size( );

			review.m_screen.search( "FOV" );
			bool              marked = true;
			const std::size_t v      = static_cast< std::size_t >(
                std::find_if( plan.m_binds.begin( ), plan.m_binds.end( ), &binds_v ) - plan.m_binds.begin( ) );
			const bool fov = review.m_screen.matches( section_t::binds ) == 1 &&
			                 review.shown( section_t::binds, &marked ) == 1 && marked &&
			                 review.count( section_t::binds ) == "1 / " + std::to_string( binds ) &&
			                 review.section( section_t::binds ).m_matched &&
			                 std::strstr( review.line( section_t::binds, v )->m_sub,
			                              "Was: <span class=\"hit\">fov</span>_flip" );

			return fov;
		}

		// a file's name: every key binds.cfg binds, and the file with autoexec.cfg, which runs it, open over it.
		bool search_finds_file( review_t& review, const plan_t& plan ) {
			bool marked = true;
			review.m_screen.search( "binds.cfg" );
			const std::size_t from_binds = static_cast< std::size_t >(
			    std::count_if( plan.m_binds.begin( ), plan.m_binds.end( ),
			                   []( const bind_change_t& change ) { return change.m_file == "binds.cfg"; } ) );
			const bool by_file = from_binds > 1 && review.m_screen.matches( section_t::binds ) == from_binds &&
			                     review.shown( section_t::binds, &marked ) == from_binds && marked &&
			                     review.m_screen.matches( section_t::files ) == 1 &&
			                     review.shown( section_t::files ) == 2 &&
			                     review.line( section_t::files, 0 )->m_open;

			return by_file;
		}

		// the values by place read as the row's tag does.
		bool places_read( review_t& review ) {
			const review_line_t* cap  = review.line( section_t::places, 0 );
			const review_line_t* maps = review.line( section_t::places, 1 );
			const review_line_t* cm   = review.line( section_t::places, 2 );
			const review_line_t* amc  = review.line( section_t::places, 3 );

			const bool places = review.lines( section_t::places ).size( ) == 4 && cap && maps && cm && amc &&
			                    std::strstr( cap->m_main, ": 60" ) && std::strstr( maps->m_main, "2 maps: Off" ) &&
			                    std::strstr( maps->m_sub, "sp_a2_bts6" ) && std::strstr( cm->m_main, "CM: On" ) &&
			                    std::strstr( cm->m_main, "Off elsewhere" ) && cm->m_switch &&
			                    std::strstr( amc->m_main, "Full game" );

			if( !places && cap && maps && cm && amc )
				std::printf( "\n  places: [%s] [%s] [%s] [%s] [%s]", cap->m_main, maps->m_main, maps->m_sub, cm->m_main,
				             amc->m_main );

			return places;
		}

		// one search filters every section and counts its matches, marked;
		// an empty one shows everything again.
		bool test_review_search( ) {
			// the review of the hand-made plan.
			auto bench = make_bench( );
			if( !bench )
				return false;

			review_t review{ *bench };

			bool              passed = review.start( "handmade" );
			const plan_t      plan   = review.plan( );
			const std::size_t binds  = plan.m_binds.size( );
			const bool        all    = passed && binds > 2 && review.shown( section_t::binds ) == binds &&
			                 review.count( section_t::binds ) == std::to_string( binds );

			const bool fov     = search_marks_old_bind( review, plan );
			const bool by_file = search_finds_file( review, plan );

			// nothing found: every section counts none and shows none.
			review.m_screen.search( "no such line" );
			bool none = true;

			for( std::size_t section = 0; section < section_count; ++section ) {
				const section_t at = static_cast< section_t >( section );
				none               = none && review.m_screen.matches( at ) == 0 && review.shown( at ) == 0 &&
				       review.count( at ) == "0 / " + std::to_string( review.lines( at ).size( ) );
			}

			review.m_screen.search( "" );
			const bool back = review.shown( section_t::binds ) == binds &&
			                  review.count( section_t::binds ) == std::to_string( binds ) &&
			                  !review.section( section_t::binds ).m_matched;

			const bool places = places_read( review );

			if( !( all && fov && by_file && none && back && places ) ) {
				std::printf( "\n  all %d fov %d file %d none %d back %d places %d\n", all, fov, by_file, none, back,
				             places );
				dump( plan );
			}

			return all && fov && by_file && none && back && places;
		}

		// a file another runs follows that one's switch, and unfolds with it.
		bool files_follow_and_unfold( SarImportScreen& screen, const review_line_t& a, const review_line_t& b ) {
			// a file another runs follows that one's switch.
			const bool follows = a.m_follows && !a.m_switch && a.m_on;
			screen.toggle_file( 0 );
			const bool switched = !a.m_on && !b.m_on;
			screen.toggle_file( 0 );

			screen.fold_line( section_t::files, 1 );
			const bool opened = a.m_open && b.m_shown && a.m_count[ 0 ] == '\0';
			screen.fold_line( section_t::files, 1 );
			const bool closed = !a.m_open && !b.m_shown;

			if( !( follows && switched && opened && closed ) )
				std::printf( "\n  follows %d switched %d opened %d closed %d\n", follows, switched, opened, closed );

			return follows && switched && opened && closed;
		}

		// the keyboard: the first key shows where it is, then moves, switches and unfolds.
		bool keyboard_moves_and_unfolds( review_t& review, const review_line_t& top, const review_line_t& a,
		                                 const review_line_t& b ) {
			SarImportScreen& screen = review.m_screen;

			// the keyboard: the first key shows where it is (Files' heading),
			// Down moves to autoexec.cfg, Space switches it, Right opens a.cfg.
			screen.key( ui_key::down );
			const bool head = review.section( section_t::files ).m_focused;
			screen.key( ui_key::down );
			screen.key( ui_key::space );
			const bool keyed = !top.m_on && top.m_focused && !review.section( section_t::files ).m_focused;
			screen.key( ui_key::space );
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			const bool unfolded = top.m_on && a.m_focused && a.m_open && b.m_shown;

			if( !( head && keyed && unfolded ) )
				std::printf( "\n  head %d keyed %d unfolded %d\n", head, keyed, unfolded );

			return head && keyed && unfolded;
		}

		// sections fold and keep it for the session, Skipped starts folded;
		// files sit under the file that runs them, folded past the first
		// level, and a search opens the ones that hold a match.
		bool test_review_folds( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			review_t review{ *bench };
			if( !review.start( "cycle" ) )
				return false;

			// autoexec.cfg runs a.cfg, which runs b.cfg; practice.cfg is run by hand.
			SarImportScreen&     screen = review.m_screen;
			const review_line_t* top    = review.line( section_t::files, 0 );
			const review_line_t* a      = review.line( section_t::files, 1 );
			const review_line_t* b      = review.line( section_t::files, 2 );

			const review_line_t* hand = review.line( section_t::files, 3 );
			if( !top || !a || !b || !hand )
				return false;

			const bool sections = review.section( section_t::files ).m_open &&
			                      review.section( section_t::binds ).m_open &&
			                      !review.section( section_t::skipped ).m_open;
			const bool tree = top->m_branch && top->m_open && top->m_depth == 0 && top->m_switch && a->m_depth == 1 &&
			                  a->m_branch && !a->m_open && a->m_shown && std::string{ a->m_count } == "1 file" &&
			                  b->m_depth == 2 && !b->m_shown && hand->m_depth == 0 && hand->m_shown && hand->m_switch;

			const bool files = files_follow_and_unfold( screen, *a, *b );

			// kept when the screen opens again; a search opens a.cfg to
			// its match and doesn't change what the player folded.
			screen.fold_section( section_t::binds );
			screen.fold_section( section_t::skipped );
			screen.close( );
			screen.open( );
			const bool kept = !review.section( section_t::binds ).m_open &&
			                  review.section( section_t::skipped ).m_open && !a->m_open;
			screen.search( "b.cfg" );
			const bool searched = a->m_open && b->m_shown && top->m_shown && !hand->m_shown &&
			                      review.count( section_t::files ) == "1 / 4";

			// Escape empties the search first.
			screen.key( ui_key::escape );
			const bool after = !a->m_open && !b->m_shown && hand->m_shown && !review.section( section_t::binds ).m_open;

			const bool keys = keyboard_moves_and_unfolds( review, *top, *a, *b );

			if( !( sections && tree && kept && searched && after ) )
				std::printf( "\n  sections %d tree %d kept %d searched %d after %d\n", sections, tree, kept, searched,
				             after );

			return sections && tree && files && kept && searched && after && keys;
		}

		// the index of the first line that is says yes to.
		template < typename T, typename F >
		std::int32_t index_where( const std::vector< T >& lines, F is ) {
			return static_cast< std::int32_t >( std::find_if( lines.begin( ), lines.end( ), is ) - lines.begin( ) );
		}

		// the change is F's.
		bool binds_f( const bind_change_t& change ) {
			return change.m_code == settings::key_named( "F" );
		}

		// the change is Prevent EHM's.
		bool sets_prevent_ehm( const setting_change_t& change ) {
			return change.m_step.m_row == "feature_prevent_ehm";
		}

		// the change is a key that starts a custom action.
		bool starts_action( const bind_change_t& change ) {
			return change.m_action >= 0;
		}

		// lines switched off leave what Apply gets; the key that starts a custom action leaves with it.
		bool lines_leave_apply( review_t& review, const plan_t& plan, std::int32_t f, std::int32_t ehm, std::int32_t started ) {
			// F and the setting out: the footer counts follow.
			review.m_screen.toggle_line( section_t::binds, f );
			review.m_screen.toggle_line( section_t::settings, ehm );
			plan_t     chosen = review.m_screen.chosen( );
			const bool out    = chosen.m_binds.size( ) == plan.m_binds.size( ) - 1 && !bind_of( chosen, "F" ) &&
			                 chosen.m_settings.size( ) == plan.m_settings.size( ) - 1 &&
			                 !setting_of( chosen, "feature_prevent_ehm" ) &&
			                 chosen.m_actions.size( ) == plan.m_actions.size( ) &&
			                 !review.line( section_t::binds, static_cast< std::size_t >( f ) )->m_on;

			// the custom action out: the key that starts it follows, and its
			// own switch can't put it back alone.
			const std::int32_t action = plan.m_binds[ static_cast< std::size_t >( started ) ].m_action;
			review.m_screen.toggle_line( section_t::actions, action );
			review.m_screen.toggle_line( section_t::binds, started );
			chosen                       = review.m_screen.chosen( );
			const review_line_t* by      = review.line( section_t::binds, static_cast< std::size_t >( started ) );
			const bool           follows = chosen.m_actions.size( ) == plan.m_actions.size( ) - 1 &&
			                     chosen.m_binds.size( ) == plan.m_binds.size( ) - 2 && by->m_follows && !by->m_on;
			review.m_screen.toggle_line( section_t::actions, action );
			chosen          = review.m_screen.chosen( );
			const bool back = chosen.m_actions.size( ) == plan.m_actions.size( ) &&
			                  chosen.m_binds.size( ) == plan.m_binds.size( ) - 1 && by->m_on && !by->m_follows;

			if( !( out && follows && back ) ) {
				std::printf( "\n  out %d follows %d back %d\n", out, follows, back );
				dump( chosen );
			}

			return out && follows && back;
		}

		// a line switched off stays out of Apply, and only it: a key whose
		// custom action is left out goes with it. Undo still puts back all
		// that was applied.
		bool test_review_choices( ) {
			// a bench with binds of the player's, and what it looks like before.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_keys[ settings::key_named( "F" ) ]        = "impulse 101";
			bench->m_game.m_keys[ settings::key_named( "E" ) ]        = "+use";
			const std::map< std::int32_t, std::string > binds_before  = bench->m_game.m_keys;
			const std::map< std::string, std::string >  vars_before   = bench->m_game.m_variables;
			const std::string                           config_before = settings_text( *bench );

			const double ehm_before = bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) );
			review_t     review{ *bench };
			bool         passed = review.start( "handmade" );

			const plan_t plan = review.plan( );
			// the lines to leave out: F's bind, a setting and the key that starts the action.
			const std::int32_t f       = index_where( plan.m_binds, &binds_f );
			const std::int32_t ehm     = index_where( plan.m_settings, &sets_prevent_ehm );
			const std::int32_t started = index_where( plan.m_binds, &starts_action );

			if( !passed || f >= static_cast< std::int32_t >( plan.m_binds.size( ) ) ||
			    ehm >= static_cast< std::int32_t >( plan.m_settings.size( ) ) ||
			    started >= static_cast< std::int32_t >( plan.m_binds.size( ) ) ) {
				dump( plan );
				return false;
			}

			const bool chosen_lines = lines_leave_apply( review, plan, f, ehm, started );

			// applied without them; Undo puts everything back.
			std::string error;
			const bool  applied = review.apply( ) &&
			                     bench->m_game.m_keys[ settings::key_named( "F" ) ] == "impulse 101" &&
			                     bench->m_game.m_keys[ sdk::MOUSE_WHEEL_UP ] == "+jump" &&
			                     bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) ) == ehm_before &&
			                     can_undo( bench->m_user_data );

			const bool undone = bench->undo( error ) && bench->m_game.m_keys == binds_before &&
			                    bench->m_game.m_variables == vars_before && settings_text( *bench ) == config_before;
			if( !( applied && undone ) ) {
				std::printf( "\n  applied %d undone %d: %s\n", applied, undone, error.c_str( ) );
				dump( review.m_screen.chosen( ) );
			}

			return chosen_lines && applied && undone;
		}

		// -- the aliases to bring ------------------------------------------

		// what the aliases' test reads: one alias a key runs, and more no key runs.
		constexpr const char* alias_lines{ "alias wide \"wide_fov\"\n"
		                                   "alias wide_fov \"cl_fov 100\"\n"
		                                   "bind f wide\n"
		                                   "alias fov_on \"cl_fov 120; alias fov_flip fov_off\"\n"
		                                   "alias fov_off \"cl_fov 90; alias fov_flip fov_on\"\n"
		                                   "alias fov_flip fov_on\n"
		                                   "sar_alias +zoom \"cl_fov 45\"\n"
		                                   "sar_alias -zoom \"cl_fov 90\"\n"
		                                   "alias narrow \"cl_fov 70\"\n"
		                                   "alias narrow_and_say \"narrow; say hi\"\n"
		                                   "alias greet \"say hi\"\n"
		                                   "sar_function set_fov \"cl_fov $1\"\n" };

		// the custom action sets the field of view to a value, in a mode.
		bool sets_fov( const plan_t& plan, const char* name, custom_actions::mode_t mode, const char* value ) {
			const action_plan_t* action = action_of( plan, name );

			return action && action->m_action.m_mode == mode && action->m_action.m_steps.size( ) == 1 &&
			       action->m_action.m_steps[ 0 ].m_value == value;
		}

		// only the aliases a key runs, or the others too: each a custom action without a key, once, with what it runs
		// inside it. Undo takes them away again.
		bool test_review_aliases( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const TempFolder folder{ "sar_aliases" };
			review_t         review{ *bench };
			if( !review_lines( review, folder, alias_lines ) )
				return false;

			const plan_t bound = review.plan( );
			const bool   few   = bind_of( bound, "F" ) && bound.m_binds.size( ) == 1;

			review.m_screen.key( ui_key::a );
			const plan_t all  = review.plan( );
			const bool   more = all.m_binds.size( ) == 1 && all.m_actions.size( ) == bound.m_actions.size( ) + 3 &&
			                  sets_fov( all, "fov_flip", custom_actions::mode_t::toggle, "120" ) &&
			                  sets_fov( all, "zoom", custom_actions::mode_t::hold, "45" ) &&
			                  sets_fov( all, "narrow", custom_actions::mode_t::press, "70" ) &&
			                  skipped( all, "narrow_and_say" ) && skipped( all, "set_fov" ) && !skipped( all, "greet" );

			// typed in the search field it is a letter, and the choice stays for the session.
			review.m_screen.search_key( ui_key::a );
			review.m_screen.key( ui_key::a );
			review.m_screen.close( );
			review.m_screen.open( );
			const bool stays = review.plan( ).m_actions.size( ) == all.m_actions.size( );

			std::string error;
			const bool  applied = review.apply( ) &&
			                     bench->m_actions.actions( ).size( ) == all.m_actions.size( ) &&
			                     bench->undo( error ) && bench->m_actions.actions( ).empty( );

			if( !( few && more && stays && applied ) ) {
				std::printf( "\n  few %d more %d stays %d applied %d %s\n", few, more, stays, applied, error.c_str( ) );
				dump( all );
			}

			return few && more && stays && applied;
		}

		// -- the list's rows ------------------------------------------

		// a long setup: only the rows round the view are bound, and the cursor takes them along.
		bool test_review_rows( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const TempFolder folder{ "sar_rows" };
			std::string      lines;

			for( std::size_t index = 0; index < 300; ++index )
				lines += "sar_on_flags" + std::to_string( index ) + " 1\n";

			review_t review{ *bench };
			if( !review_lines( review, folder, lines.c_str( ) ) )
				return false;

			// Files, its file, Skipped: folded until Show skipped opens it.
			SarImportScreen&    screen    = review.m_screen;
			const std::int32_t& rows      = screen.*g_row_total;
			const std::int32_t& first_row = screen.*g_first;
			const bool          folded    = rows == 3 && first_row == 0 && review.row( 0 ).m_heading &&
			                    review.row( 2 ).m_heading && std::string{ review.row( 2 ).m_count } == "300";
			screen.show_skipped( );
			const bool opened = rows == 303 && review.row( 3 ).m_row == 3 && review.row( 3 ).m_focused;

			// the last row, then back up; a scroll binds what comes into view.
			screen.key( ui_key::end );
			const bool last = review.row( 302 ).m_row == 302 && review.row( 302 ).m_focused &&
			                  first_row == 303 - SarImportScreen::row_capacity;
			screen.scroll( 100 );
			const bool scrolled = first_row == 100 && review.row( 110 ).m_row == 110 && !review.row( 110 ).m_focused;
			screen.key( ui_key::home );
			const bool first = first_row == 0 && review.row( 0 ).m_focused;

			// a row that shows another line turns, one that scrolled doesn't.
			const std::int32_t turn = review.row( 1 ).m_turn;
			screen.key( ui_key::down );
			const bool still = review.row( 1 ).m_turn == turn;
			screen.fold_section( section_t::files );
			const bool turned = review.row( 1 ).m_turn == turn + 1 && review.row( 1 ).m_heading;

			if( !( folded && opened && last && scrolled && first && still && turned ) )
				std::printf( "\n  folded %d opened %d last %d scrolled %d first %d still %d turned %d (%d rows, first %d)\n",
				             folded, opened, last, scrolled, first, still, turned, rows, first_row );

			return folded && opened && last && scrolled && first && still && turned;
		}

		// -- why nothing changes ------------------------------------------

		// the review's footer, and a file's line under its name.
		bool footer_is( const review_t& review, const char* text ) {
			const bool same = std::strcmp( review.summary( ), text ) == 0;
			if( !same )
				std::printf( "\n  footer: %s", review.summary( ) );

			return same;
		}

		bool file_says( const review_t& review, const char* name, const char* text ) {
			for( const review_line_t& line : review.lines( section_t::files ) ) {
				if( std::strcmp( line.m_title, name ) != 0 )
					continue;

				const bool said = std::strstr( line.m_main, text ) != nullptr;
				if( !said )
					std::printf( "\n  %s: %s", name, line.m_main );

				return said;
			}

			return false;
		}

		// the same setup a second time, one the client can't take over, and both in one.
		bool test_why_nothing( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			// taken over once, it is all there.
			const TempFolder once{ "sar_once" };
			review_t         twice{ *bench };
			const bool       first = review_lines( twice, once, "sar_prevent_ehm 1\n" ) &&
			                   footer_is( twice, "0 key binds \xC2\xB7 1 setting \xC2\xB7 0 custom actions \xC2\xB7 0 trigger sets" ) &&
			                   file_says( twice, "autoexec.cfg", "Runs at every start" ) && twice.apply( );
			const bool again = twice.m_screen.open( ) && twice.plan( ).empty( ) &&
			                   footer_is( twice, "Nothing to change: the client has all of it already" ) &&
			                   file_says( twice, "autoexec.cfg", "the client has all of it already" );

			// nothing like it in the client: it is one click away, a search or not.
			const TempFolder lost{ "sar_lost" };
			review_t         none{ *bench };
			const bool       refused = review_lines( none, lost, "sar_on_flags \"say gg\"\n" ) &&
			                     footer_is( none, "Nothing to change: none of it can come over" ) &&
			                     file_says( none, "autoexec.cfg", "none of it can come over" ) &&
			                     !none.section( section_t::skipped ).m_open;

			none.m_screen.search( "nowhere" );
			none.m_screen.show_skipped( );
			const review_line_t* skipped = none.line( section_t::skipped, 0 );
			const bool           shown   = none.section( section_t::skipped ).m_open && skipped &&
			                   skipped->m_shown && skipped->m_focused;

			// both, and a file with nothing for the client.
			const TempFolder mixed{ "sar_mixed" };
			review_t         both{ *bench };
			const bool       counted = review_lines( both, mixed, "sar_prevent_ehm 1\nsar_on_flags \"say gg\"\n" ) &&
			                     footer_is( both, "Nothing to change: 1 already the same, 1 can't come over" );

			const TempFolder plain{ "sar_plain" };
			review_t         other{ *bench };
			const bool       nothing = review_lines( other, plain, "cl_fov 90\n" ) &&
			                     footer_is( other, "Nothing to change: nothing in it for the client" );

			other.m_screen.toggle_file( 0 );
			const bool off = footer_is( other, "No file is switched on" );

			return first && again && refused && shown && counted && nothing && off;
		}

		// srconfigs unpacked next to its own folder too: with every file on, the copies change nothing about the plan.
		bool test_loose_copies( ) {
			// a cfg folder with srconfigs, and one with the same and loose copies, with a player's line ends.
			namespace fs = std::filesystem;
			const TempFolder folder{ "sar_copies" };
			const fs::path   cfg{ fs::u8path( folder.path( ) ) };
			std::error_code  error;
			fs::copy( fs::u8path( fixture_path( "fixtures/sar_import/srconfigs" ) ), cfg, fs::copy_options::recursive, error );

			for( const char* name : { "aliases.cfg", "cm_ghost.cfg", "con_filter.cfg", "mkcats.cfg", "srconfigs.cfg", "viewsnap.cfg" } ) {
				std::string text;
				if( !read_file( ( cfg / "srconfigs" / name ).u8string( ), text ) )
					return false;

				// one line end more is still the same file.
				text.insert( text.find( '\n' ), "\r" );
				if( !write_file( folder.file( name ), text ) )
					return false;
			}

			// the words srconfigs gives a player's keys.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_keys[ sdk::MOUSE_WHEEL_UP ]        = "+scrollup";
			bench->m_game.m_keys[ settings::key_named( "F" ) ] = "fullbright_toggle";
			bench->m_game.m_keys[ settings::key_named( "G" ) ] = "useswap_toggle";
			bench->m_game.m_keys[ settings::key_named( "V" ) ] = "viewsnap_next";
			const plan_t alone                                 = bench->plan( "srconfigs" );

			// every file on.
			review_t review{ *bench };
			if( !review.start( folder ) )
				return false;

			for( std::size_t index = 0; index < review.lines( section_t::files ).size( ); ++index ) {
				const review_line_t* line = review.line( section_t::files, index );
				if( line->m_switch && !line->m_on )
					review.m_screen.toggle_file( static_cast< std::int32_t >( index ) );
			}

			const plan_t& plan = review.plan( );
			const bool    same = plan.m_binds.size( ) == alone.m_binds.size( ) && bound( plan, "MWHEELUP", "+jump" ) &&
			                  bound( plan, "F", "p2sr_toggle fullbright" ) && bound( plan, "V", "p2sr_snap next" ) &&
			                  action_of( plan, "Use-swap" ) && plan.m_settings.size( ) == alone.m_settings.size( ) &&
			                  plan.m_actions.size( ) == alone.m_actions.size( ) &&
			                  plan.m_skipped.size( ) == alone.m_skipped.size( );
			if( !same ) {
				dump( alone );
				dump( plan );
			}

			const char* own  = "srconfigs' own setup, which the client does itself";
			const bool  told = file_says( review, "aliases.cfg", own ) && file_says( review, "mkcats.cfg", own );

			// taken over, only srconfigs' own part is left.
			const bool done = review.apply( ) && review.m_screen.open( ) && review.plan( ).empty( ) &&
			                  std::strstr( review.summary( ), "Nothing to change: " ) &&
			                  std::strstr( review.summary( ), "already the same" ) &&
			                  std::strstr( review.summary( ), "the rest is srconfigs' own setup" );
			if( !done )
				std::printf( "\n  footer: %s", review.summary( ) );

			return same && told && done;
		}

		constexpr test_t tests[]{
		    { "sar import review search", &test_review_search },
		    { "sar import review folds", &test_review_folds },
		    { "sar import review line choices", &test_review_choices },
		    { "sar import review aliases", &test_review_aliases },
		    { "sar import review rows", &test_review_rows },
		    { "sar import why nothing changes", &test_why_nothing },
		    { "sar import loose srconfigs copies", &test_loose_copies },
		};
	}

	const add_tests_t add{ tests };
}
