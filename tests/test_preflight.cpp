#include "engine/engine_vgui.h"
#include "fake_game/run_mode_test_support.h"
#include "fake_object.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "private_member.h"
#include "run/preflight.h"
#include "run/preflight_screen.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using preflight::fix_t;
		using preflight::line_t;
		using preflight::PreflightScreen;
		using run_mode::reason_bit;
		using run_mode::reason_t;

		// the check's lines and its focus, which only its document reads.
		std::array< line_t, preflight::max_lines > PreflightScreen::* g_lines{ };
		std::size_t PreflightScreen::* g_count{ };
		std::int32_t PreflightScreen::* g_focus{ };

		// what the game's pause goes through, and whether the client's pause menu is up.
		sdk::IEngineVGui* PauseTakeover::*         g_engine_vgui{ };
		Hook< void( sdk::CBaseModPanel* panel ) >* g_menu_hook{ };
		bool pause::PauseScreen::* g_menu_up{ };

		// a Run mode setup with every row installed, at its default, and fps_max at 1000 for the rules reason. no row
		// is pending approval, so the fixes reason gives the line for what it can't name.
		preflight::setup_t stock_setup( std::uint32_t reasons ) {
			preflight::setup_t setup{ };
			const bool         rules = ( reasons & reason_bit( reason_t::rules ) ) != 0;

			setup.m_badge  = { reasons ? run_mode::badge_level_t::unverified : run_mode::badge_level_t::legal, "Run",
			                  reasons, rules ? 1u : 0u, 0u };
			setup.m_mode   = run_mode_t::run;
			setup.m_values = default_features( );
			setup.m_available.fill( true );
			setup.m_rule_starts.fill( std::nanf( "" ) );

			for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
				const run_mode::rule_t& rule = run_mode::rules[ index ];
				setup.m_rule_values[ index ] = rule.m_kind == run_mode::rule_kind_t::range ? rule.m_min : rule.m_value;
			}

			if( rules )
				setup.m_rule_values[ 0 ] = 1000.0f;

			return setup;
		}

		std::size_t lines_for( const preflight::setup_t& setup, line_t ( &lines )[ preflight::max_lines ] ) {
			return preflight::build_lines( setup, lines, preflight::max_lines );
		}

		// whether an attempt with this reason doesn't count. Practice earlier in it isn't among the counting reasons:
		// the timers remember it themselves.
		bool stops_counting( reason_t reason ) {
			return reason == reason_t::practice_earlier || run_mode::counting_reasons( reason_bit( reason ) ) != 0;
		}

		// every line of one reason has a title, a note, its place, and a fix or a note on when it clears (but the
		// fixes' line for what it can't name), and says whether it stops an attempt counting.
		bool reason_has_usable_line( reason_t reason ) {
			line_t            lines[ preflight::max_lines ]{ };
			const std::size_t count  = lines_for( stock_setup( reason_bit( reason ) ), lines );
			bool              usable = count > 0;

			for( std::size_t at = 0; at < count; ++at ) {
				usable = usable && ( lines[ at ].m_can_fix || lines[ at ].m_when[ 0 ] || reason == reason_t::fixes ) &&
				         lines[ at ].m_title[ 0 ] && lines[ at ].m_note[ 0 ];
				usable = usable && lines[ at ].m_counts == stops_counting( reason ) &&
				         lines[ at ].m_index == static_cast< std::int32_t >( at );
			}

			return usable;
		}

		// the fix on the first line a reason gives.
		fix_t fix_of( reason_t reason ) {
			line_t lines[ preflight::max_lines ]{ };

			if( !lines_for( stock_setup( reason_bit( reason ) ), lines ) )
				return fix_t::none;

			return static_cast< fix_t >( lines[ 0 ].m_fix );
		}

		// every reason the badge can give is a line, with its own fix.
		bool test_every_reason( ) {
			for( std::size_t index = 0; index < static_cast< std::size_t >( reason_t::count ); ++index ) {
				const bool usable = reason_has_usable_line( static_cast< reason_t >( index ) );

				if( !usable )
					std::printf( "[preflight] reason %zu has no usable line\n", index );

				if( !usable )
					return false;
			}

			// each reason's own fix.
			return fix_of( reason_t::practice ) == fix_t::run_mode &&
			       fix_of( reason_t::cheats ) == fix_t::cheats && fix_of( reason_t::timescale ) == fix_t::timescale &&
			       fix_of( reason_t::game_unknown ) == fix_t::none && fix_of( reason_t::plugins ) == fix_t::none &&
			       fix_of( reason_t::mods ) == fix_t::mods_off && fix_of( reason_t::content_mods ) == fix_t::mods_off &&
			       fix_of( reason_t::fixes ) == fix_t::none && fix_of( reason_t::modpacks ) == fix_t::modpacks_off &&
			       fix_of( reason_t::test_mode ) == fix_t::none && fix_of( reason_t::development ) == fix_t::none &&
			       fix_of( reason_t::rules ) == fix_t::rule_value;
		}

		// instant savestates' line counts and holds a start; its button restarts for runs where the badge offers that,
		// else it waits for the next start.
		bool test_instant_line( ) {
			// a restart is offered.
			preflight::setup_t setup = stock_setup( reason_bit( reason_t::instant_savestates ) );
			setup.m_badge.m_restart  = run_mode::restart_offer_t::for_runs;
			line_t            lines[ preflight::max_lines ]{ };
			const std::size_t count   = lines_for( setup, lines );
			const bool        offered = count == 1 && static_cast< fix_t >( lines[ 0 ].m_fix ) == fix_t::restart &&
			                     lines[ 0 ].m_can_fix && lines[ 0 ].m_counts && lines[ 0 ].m_holds &&
			                     text_is( lines[ 0 ].m_title, "Instant savestates on" ) &&
			                     text_is( lines[ 0 ].m_button, "Restart for runs" ) &&
			                     preflight::problem_key( lines, count ) != 0;

			// none is offered.
			setup.m_badge.m_restart = run_mode::restart_offer_t::none;
			const std::size_t waits = lines_for( setup, lines );

			return offered && waits == 1 && !lines[ 0 ].m_can_fix && text_is( lines[ 0 ].m_when, "Next start" );
		}

		// each setting outside the rules is a line of its own whose button sets the nearest allowed value; test mode's
		// line is there but never holds a start.
		bool test_rule_lines( ) {
			static_assert( run_mode::rules[ 0 ].m_max == 999.0f && run_mode::rules[ 1 ].m_max == 140.0f,
			               "fps_max, then cl_fov" );
			// fps_max at 1000 and cl_fov at 150 are both outside.
			preflight::setup_t setup = stock_setup( reason_bit( reason_t::rules ) );
			setup.m_badge.m_rules    = 3u;
			setup.m_rule_values[ 1 ] = 150.0f;
			line_t            lines[ preflight::max_lines ]{ };
			const std::size_t count = lines_for( setup, lines );
			const bool        rules = count == 2 && text_is( lines[ 0 ].m_title, "fps_max is outside the rules" ) &&
			                   text_is( lines[ 0 ].m_note, "The rules allow 30\xE2\x80\x93"
			                                               "999, so no attempt counts." ) &&
			                   text_is( lines[ 0 ].m_button, "Set to 999" ) && lines[ 0 ].m_rule == 0 &&
			                   lines[ 0 ].m_value == 999.0f && lines[ 0 ].m_counts && lines[ 0 ].m_can_fix &&
			                   text_is( lines[ 1 ].m_title, "cl_fov is outside the rules" ) &&
			                   text_is( lines[ 1 ].m_button, "Set to 140" ) && lines[ 1 ].m_value == 140.0f;

			// test mode alone holds no start; beside practice, the key is practice's.
			if( !rules )
				return false;

			line_t            tested[ preflight::max_lines ]{ };
			line_t            practice[ preflight::max_lines ]{ };
			const std::size_t alone   = lines_for( stock_setup( reason_bit( reason_t::test_mode ) ), tested );
			const bool        no_hold = alone == 1 && !tested[ 0 ].m_holds && !tested[ 0 ].m_can_fix &&
			                     preflight::problem_key( tested, alone ) == 0;
			if( !no_hold )
				return false;

			const std::size_t both      = lines_for( stock_setup( reason_bit( reason_t::test_mode ) | reason_bit( reason_t::practice ) ),
			                                         tested );
			const std::size_t practices = lines_for( stock_setup( reason_bit( reason_t::practice ) ), practice );
			const bool        same_key =
			    both == 2 && preflight::problem_key( tested, both ) == preflight::problem_key( practice, practices ) &&
			    preflight::problem_key( practice, practices ) != 0;

			return same_key;
		}

		// the index of a rules[] entry by name.
		std::size_t rule_named( const char* name ) {
			for( std::size_t index = 0; index < run_mode::rule_count; ++index ) {
				if( std::strcmp( run_mode::rules[ index ].m_name, name ) == 0 )
					return index;
			}

			return run_mode::rule_count;
		}

		// a banned change goes back to the game's own value, one that isn't a number to the game's default; the
		// tickrate and a setting outside earlier in the run have no button, only when they clear.
		bool test_rule_kinds( ) {
			// three settings outside now, and one earlier in the run.
			const std::size_t  rate       = rule_named( "rate" );
			const std::size_t  sense      = rule_named( "sensitivity" );
			const std::size_t  tick       = run_mode::tickrate_rule( );
			const std::size_t  interp     = rule_named( "cl_interp" );
			preflight::setup_t setup      = stock_setup( reason_bit( reason_t::rules ) );
			setup.m_badge.m_rules         = ( 1u << rate ) | ( 1u << sense ) | ( 1u << tick );
			setup.m_badge.m_rules_earlier = 1u << interp;
			setup.m_rule_values[ rate ]   = 50000.0f;
			setup.m_rule_starts[ rate ]   = 30000.0f;
			setup.m_rule_values[ sense ]  = std::nanf( "" );
			setup.m_rule_values[ tick ]   = 100.0f;
			line_t lines[ preflight::max_lines ]{ };

			const std::size_t count = lines_for( setup, lines );

			if( count != 4 )
				return false;

			const line_t& sensitivity = lines[ 0 ];
			const line_t& earlier     = lines[ 1 ];
			const line_t& rates       = lines[ 2 ];
			const line_t& ticks       = lines[ 3 ];

			// what each line says and does.
			const bool passed =
			    text_is( sensitivity.m_title, "sensitivity isn't a number" ) &&
			    text_is( sensitivity.m_button, "Set to 3" ) && sensitivity.m_value == 3.0f &&
			    text_is( earlier.m_title, "cl_interp changed in this run" ) && !earlier.m_can_fix &&
			    text_is( earlier.m_when, "Next attempt" ) && earlier.m_counts &&
			    text_is( rates.m_title, "rate was changed" ) &&
			    text_is( rates.m_note, "The rules ban changing it from the game's 30000, so no attempt counts." ) &&
			    text_is( rates.m_button, "Set to 30000" ) && rates.m_value == 30000.0f &&
			    static_cast< fix_t >( rates.m_fix ) == fix_t::rule_value &&
			    text_is( ticks.m_title, "Tickrate changed" ) && !ticks.m_can_fix &&
			    text_is( ticks.m_when, "Next start" ) &&
			    text_is(
			        ticks.m_note,
			        "The game runs at 100 ticks a second; the rules keep it at 60. Start the game without -tickrate." );

			if( !passed )
				std::printf( "  [%s|%s] [%s] [%s|%s|%s] [%s|%s]\n", sensitivity.m_title, sensitivity.m_button,
				             earlier.m_title, rates.m_title, rates.m_note, rates.m_button, ticks.m_title,
				             ticks.m_note );

			return passed;
		}

		// a legal setup has no lines; the counting reasons come first, in the badge's order.
		bool test_legal_and_order( ) {
			line_t lines[ preflight::max_lines ]{ };

			if( lines_for( stock_setup( 0 ), lines ) != 0 )
				return false;

			// a modpack Run mode doesn't allow is named; the attempt still counts.
			preflight::setup_t setup = stock_setup( reason_bit( reason_t::modpacks ) | reason_bit( reason_t::practice ) |
			                                        reason_bit( reason_t::fixes ) | reason_bit( reason_t::cheats ) );
			copy_text( setup.m_modpack, "textures" );
			const std::size_t count = lines_for( setup, lines );

			return count == 4 && text_is( lines[ 0 ].m_title, "Practice mode" ) &&
			       text_is( lines[ 1 ].m_title, "Cheats are on" ) && lines[ 0 ].m_counts && lines[ 1 ].m_counts &&
			       text_is( lines[ 2 ].m_title, "Unverified modpack loaded" ) && !lines[ 2 ].m_counts &&
			       text_is( lines[ 2 ].m_note, "textures changes files outside the allowed textures and isn't "
			                                   "approved. The run shows as unverified. Times still count." ) &&
			       text_is( lines[ 3 ].m_title, "Unverified fixes on" ) && !lines[ 3 ].m_counts;
		}

		// "Unverified fixes on" splits into each pending row with its own switch, and a line for what it can't name. no
		// row is pending now, so even with every row on it is that line.
		bool test_fixes_split( ) {
			// every row at its maximum.
			preflight::setup_t setup = stock_setup( reason_bit( reason_t::fixes ) );

			for( std::size_t index = 0; index < feature_count( ); ++index )
				setup.m_values[ index ] = feature_rows( )[ index ].m_maximum;

			line_t      lines[ preflight::max_lines ]{ };
			std::size_t count = lines_for( setup, lines );

			if( count != 1 || !text_is( lines[ 0 ].m_title, "Unverified fixes on" ) || lines[ 0 ].m_feature != -1 )
				return false;

			// every row at its default.
			setup = stock_setup( reason_bit( reason_t::fixes ) );
			count = lines_for( setup, lines );

			if( count != 1 || !text_is( lines[ 0 ].m_title, "Unverified fixes on" ) || lines[ 0 ].m_can_fix ||
			    lines[ 0 ].m_feature != -1 )
				return false;

			// in practice mode practice_only rows don't count as pending.
			setup = stock_setup( reason_bit( reason_t::practice ) );
			count = lines_for( setup, lines );

			return count == 1 && text_is( lines[ 0 ].m_button, "Switch to Run" );
		}

		// a fix that holds a while says until when, in place of its button.
		bool test_waiting( ) {
			preflight::setup_t setup = stock_setup( reason_bit( reason_t::mods ) | reason_bit( reason_t::modpacks ) );
			line_t             lines[ preflight::max_lines ]{ };
			std::size_t        count = lines_for( setup, lines );

			// both can be fixed now.
			if( count != 2 || !lines[ 0 ].m_can_fix || !lines[ 1 ].m_can_fix || lines[ 0 ].m_when[ 0 ] )
				return false;

			// both were fixed and are still loaded.
			setup.m_mods_next_off    = true;
			setup.m_modpacks_leaving = true;
			count                    = lines_for( setup, lines );

			if( count != 2 || lines[ 0 ].m_can_fix || !text_is( lines[ 0 ].m_when, "Next start" ) ||
			    !text_is( lines[ 0 ].m_title, "Unverified mods loaded" ) || lines[ 1 ].m_can_fix ||
			    !text_is( lines[ 1 ].m_when, "Leaving the map" ) )
				return false;

			// a content mod alone is said and doesn't keep the run from counting; with a native one it is one line.
			line_t            content[ preflight::max_lines ]{ };
			const std::size_t alone = lines_for( stock_setup( reason_bit( reason_t::content_mods ) ), content );

			if( alone != 1 || content[ 0 ].m_counts || !content[ 0 ].m_can_fix )
				return false;

			if( lines_for( stock_setup( reason_bit( reason_t::content_mods ) | reason_bit( reason_t::mods ) ), content ) != 1 ||
			    !content[ 0 ].m_counts )
				return false;

			// too little room drops the rest, never writes past it.
			line_t one[ 1 ]{ };

			return preflight::build_lines( setup, one, 1 ) == 1 && preflight::build_lines( setup, nullptr, 4 ) == 0;
		}

		void stock_menu_opens( sdk::CBaseModPanel* ) {
		}

		// the check in a client in Run mode, over a game that is paused.
		struct rig_t : run_rig_t {
			PreflightScreen&            m_screen{ m_client.get< PreflightScreen >( ) };
			fake_object_t               m_game_ui;
			std::size_t                 m_listeners{ };  // to frames, with the check closed
			std::vector< std::string >& m_commands{ m_game.m_commands };

			~rig_t( ) {
				g_menu_hook->remove( );
			}

			bool start( ) {
				auto* const engine_vgui = reinterpret_cast< sdk::IEngineVGui* >( &m_game_ui );

				*( &engine_vgui->IsGameUIVisible ).m_slot       = reinterpret_cast< void* >( &note0< 2 > );
				m_client.get< PauseTakeover >( ).*g_engine_vgui = engine_vgui;
				pause( true );

				if( !install( ) )
					return false;

				m_listeners = m_events.listener_count( event_t::frame );
				m_screen.ScreenBase::install( );

				return m_screen.installed( );
			}

			// the game stands still with its UI up, or runs.
			void pause( bool paused ) {
				m_game_ui.m_results[ 2 ] = reinterpret_cast< void* >( std::uintptr_t{ paused } );
			}

			// the client opens its menus in place of the game's, so that it can pause it.
			bool can_pause( ) {
				void** const entry = &m_game_ui.m_table[ 0 ];
				*entry             = reinterpret_cast< void* >( &note0< 0 > );

				return g_menu_hook->install_in_object< &stock_menu_opens >( { entry }, Module::containing( *entry ) );
			}

			// the console sets it, which the badge shows a frame later at the latest.
			void set( const char* variable, const char* value ) {
				m_game.set_variable( variable, value );
				m_client.frame( );
			}

			bool listens( ) const {
				return m_events.listener_count( event_t::frame ) > m_listeners;
			}

			std::size_t lines( ) const {
				return m_screen.*g_count;
			}

			const line_t& line( std::size_t index ) const {
				return ( m_screen.*g_lines )[ index ];
			}

			std::int32_t focus( ) const {
				return m_screen.*g_focus;
			}
		};

		// it opens on the first line with a fix, splits the lines into the two lists, and Enter fixes the focused one;
		// the line follows the setup the fix changed.
		bool test_screen_fixes( ) {
			rig_t rig;
			rig.m_game.m_server_plugins         = true;
			rig.m_game.m_variables[ "fps_max" ] = "1000";

			if( !rig.start( ) || rig.listens( ) )
				return false;

			// it listens only while open.
			rig.set_mode( run_mode_t::practice );
			PreflightScreen& screen = rig.m_screen;
			const bool       opened = screen.open( ) && screen.showing( ) &&
			                    rig.m_client.ui( ).showing( screen.name( ) ) && rig.listens( );

			// practice (fix), plugins (next start), fps_max (fix).
			const bool lines = rig.lines( ) == 3 && rig.focus( ) == 0 && !rig.line( 1 ).m_can_fix;

			// Enter switches to Run.
			screen.key( ui_key::enter );
			const bool run = rig.m_client.client( ).mode( ) == run_mode_t::run && rig.lines( ) == 2 &&
			                 text_is( rig.line( 0 ).m_title, "A server plugin is loaded" ) && rig.focus( ) == 1;

			// down from the last fix stays; up skips the plugin line, which has none.
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			const bool stays = rig.focus( ) == 1;

			// fps_max's fix, and lines without one do nothing.
			const bool fixed = screen.fix( 1 ) && rig.m_commands == std::vector< std::string >{ "fps_max 999" };
			rig.set( "fps_max", "999" );
			const bool none = rig.lines( ) == 1 && !screen.fix( 0 ) && !screen.fix( 7 ) && rig.m_commands.size( ) == 1;

			// the last line with a fix goes: nothing has the focus.
			rig.set_mode( run_mode_t::practice );
			screen.key( ui_key::up );
			screen.key( ui_key::enter );
			const bool no_focus = rig.lines( ) == 1 && rig.focus( ) == -1;

			// nothing left: legal.
			rig.m_game.m_server_plugins = false;
			rig.m_events.dispatch( map_loaded_event_t{ "" } );
			const bool legal = screen.showing( ) && rig.lines( ) == 0;

			// Escape closes it, and removed it opens no more.
			screen.key( ui_key::escape );
			const bool closed = !screen.showing( ) && !rig.m_client.ui( ).showing( screen.name( ) ) && !rig.listens( );
			screen.remove( );

			return opened && lines && run && stays && fixed && none && no_focus && legal && closed && !screen.open( );
		}

		// a setting outside the rules: its fix sets the nearest allowed value in the console, and the line goes.
		bool test_screen_rule_fix( ) {
			rig_t rig;
			rig.m_game.m_variables[ "fps_max" ] = "1000";

			if( !rig.start( ) )
				return false;

			// one rule line, then its fix.
			const bool opened = rig.m_screen.open( ) && rig.lines( ) == 1 && rig.focus( ) == 0;
			const bool fixed  = rig.m_screen.fix( 0 ) && rig.m_commands == std::vector< std::string >{ "fps_max 999" };
			rig.set( "fps_max", "999" );

			return opened && fixed && rig.lines( ) == 0;
		}

		// from the menus a map starting closes it; over the pause menu the game resuming or the map ending does.
		bool test_screen_closes( ) {
			rig_t rig;

			if( !rig.start( ) )
				return false;

			// in the menus it stays until a map starts.
			PreflightScreen& screen = rig.m_screen;
			screen.open( );
			rig.frames( 1 );
			const bool menu_stays = screen.showing( );
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.frames( 1 );
			const bool started = !screen.showing( ) && !rig.listens( );

			// over the pause menu it stays until the game resumes.
			screen.open( );
			rig.frames( 1 );
			const bool paused_stays = screen.showing( );
			rig.pause( false );
			rig.frames( 1 );
			const bool resumed = !screen.showing( );

			// or until the map ends.
			rig.pause( true );
			screen.open( );
			rig.m_state.m_loading = true;
			rig.frames( 1 );
			const bool ended = !screen.showing( ) && !rig.listens( );

			return menu_stays && started && paused_stays && resumed && ended;
		}

		// the same problems give the same key, none gives 0; check_first asks only in Run mode with problems, not again
		// for the set played anyway, and again once the set changed or came back after a start without any.
		bool test_repeat_rule( ) {
			line_t cheats[ preflight::max_lines ]{ };
			line_t again[ preflight::max_lines ]{ };
			line_t both[ preflight::max_lines ]{ };

			// cheats, cheats again, and cheats with modpacks.
			const std::size_t one  = lines_for( stock_setup( reason_bit( reason_t::cheats ) ), cheats );
			const std::size_t same = lines_for( stock_setup( reason_bit( reason_t::cheats ) ), again );
			const std::size_t two  = lines_for( stock_setup( reason_bit( reason_t::cheats ) | reason_bit( reason_t::modpacks ) ),
			                                    both );

			// the keys.
			const std::uint64_t key = preflight::problem_key( cheats, one );

			if( key == 0 || key != preflight::problem_key( again, same ) ||
			    key == preflight::problem_key( both, two ) || preflight::problem_key( cheats, 0 ) != 0 ||
			    preflight::problem_key( nullptr, 3 ) != 0 )
				return false;

			// Practice never asks; Run asks once per set.
			std::uint64_t accepted{ };
			const bool    practice = !preflight::check_first( run_mode_t::practice, key, accepted );
			const bool    first    = preflight::check_first( run_mode_t::run, key, accepted );
			accepted               = key;

			const bool repeat  = !preflight::check_first( run_mode_t::run, key, accepted );
			const bool changed = preflight::check_first( run_mode_t::run, preflight::problem_key( both, two ),
			                                             accepted );
			const bool clean   = !preflight::check_first( run_mode_t::run, 0, accepted ) && accepted == 0;
			const bool back    = preflight::check_first( run_mode_t::run, key, accepted );

			return practice && first && repeat && changed && clean && back;
		}

		// the starts that ran.
		std::string g_started;

		bool run_start( void*, const char* target, const char* ) {
			g_started += std::string{ target } + ";";
			return true;
		}

		preflight::start_t chamber( const char* map ) {
			return { &run_start, nullptr, map, nullptr };
		}

		// the rig with cheats on.
		bool start_gate( rig_t& rig ) {
			g_started.clear( );
			rig.m_game.m_variables[ "sv_cheats" ] = "1";

			return rig.start( );
		}

		// a Run-mode chamber start with a problem waits behind the check; Play anyway, after the fixes, starts it, and
		// the next start with the same problem goes ahead at once.
		bool test_start_held( ) {
			rig_t rig;

			if( !start_gate( rig ) )
				return false;

			// the start is held.
			PreflightScreen& screen = rig.m_screen;
			const bool       held   = screen.start( chamber( "sp_a1_intro2" ) ) && screen.holding( ) && screen.showing( ) &&
			                  g_started.empty( ) && rig.m_commands.empty( );

			// Turn cheats off, then Play anyway's stop below it.
			const bool focus = rig.focus( ) == 0;
			screen.key( ui_key::down );
			const bool play_stop = rig.focus( ) == PreflightScreen::play_focus;
			screen.key( ui_key::down );
			const bool stays = rig.focus( ) == PreflightScreen::play_focus;
			screen.key( ui_key::enter );
			const bool played = g_started == "sp_a1_intro2;" && !screen.showing( ) && !screen.holding( );

			// a quick restart with the same problem: no check.
			const bool repeat = screen.start( chamber( "sp_a1_intro2" ) ) && !screen.showing( ) &&
			                    g_started == "sp_a1_intro2;sp_a1_intro2;";

			// another problem joins: the check again.
			rig.m_run_mode.set_unapproved_modpack( "textures" );
			const bool changed = screen.start( chamber( "sp_a1_intro3" ) ) && screen.holding( ) && screen.showing( );

			return held && focus && play_stop && stays && played && repeat && changed;
		}

		// no check for a Practice-mode start, a start with no problems, or once the problems are fixed and Play takes
		// the start; Cancel drops it.
		bool test_start_not_held( ) {
			rig_t rig;

			if( !start_gate( rig ) )
				return false;

			// Practice mode.
			PreflightScreen& screen = rig.m_screen;
			rig.set_mode( run_mode_t::practice );
			const bool practice = screen.start( chamber( "sp_a1_intro2" ) ) && !screen.showing( ) &&
			                      g_started == "sp_a1_intro2;";

			// no problems.
			rig.set_mode( run_mode_t::run );
			rig.set( "sv_cheats", "0" );
			const bool clean = screen.start( chamber( "sp_a1_intro3" ) ) && !screen.showing( ) &&
			                   g_started == "sp_a1_intro2;sp_a1_intro3;";

			// Cancel: nothing starts, and the next start asks again.
			rig.set( "sv_cheats", "1" );
			screen.start( chamber( "sp_a1_intro4" ) );
			screen.key( ui_key::escape );
			const bool cancelled = !screen.showing( ) && !screen.holding( ) && g_started == "sp_a1_intro2;sp_a1_intro3;";
			const bool asks      = screen.start( chamber( "sp_a1_intro4" ) ) && screen.holding( );

			// fixed on the screen, where the console takes a moment.
			screen.key( ui_key::enter );
			rig.set( "sv_cheats", "0" );
			const bool fixed = rig.m_commands == std::vector< std::string >{ "sv_cheats 0" } && rig.lines( ) == 0;

			// the switch to Run clears the last line at once: the focus goes to Play, which starts it and forgets the set.
			rig.set_mode( run_mode_t::practice );
			screen.key( ui_key::enter );
			const bool on_play = rig.lines( ) == 0 && rig.focus( ) == PreflightScreen::play_focus;
			screen.key( ui_key::enter );
			const bool played = g_started == "sp_a1_intro2;sp_a1_intro3;sp_a1_intro4;" && !screen.showing( );
			rig.set( "sv_cheats", "1" );
			const bool again = screen.start( chamber( "sp_a1_intro4" ) ) && screen.holding( );

			return practice && clean && cancelled && asks && fixed && on_play && played && again;
		}

		// a restart in a running map: the game pauses under the check and runs again on Cancel or Play anyway; over the
		// pause menu it doesn't pause again; when it can't pause, the restart runs.
		bool test_start_in_map( ) {
			rig_t rig;

			if( !start_gate( rig ) || !rig.can_pause( ) )
				return false;

			// the restart is held and pauses the game.
			PreflightScreen& screen = rig.m_screen;
			copy_text( rig.m_state.m_map, "sp_a1_intro2" );
			rig.pause( false );
			const bool held = screen.start( chamber( "restart" ) ) && screen.holding_game( ) &&
			                  rig.m_commands == std::vector< std::string >{ "gameui_activate" };

			// the pause comes a frame later; until then it stays.
			rig.frames( 1 );
			const bool waits = screen.showing( );
			rig.pause( true );
			rig.frames( 1 );
			screen.key( ui_key::escape );
			const std::vector< std::string > paused_once{ "gameui_activate", "gameui_hide" };
			const bool                       cancelled = !screen.showing( ) && rig.m_commands == paused_once && g_started.empty( );

			// over the pause menu: no pause of its own, Play anyway starts it.
			bool& menu_up     = rig.m_client.get< pause::PauseScreen >( ).*g_menu_up;
			menu_up           = true;
			const bool menu   = screen.start( chamber( "restart" ) ) && screen.holding( ) && !screen.holding_game( );
			const bool played = screen.play( ) && g_started == "restart;" && rig.m_commands == paused_once;

			// a changed set where the game can't pause: the restart runs.
			menu_up = false;
			rig.pause( false );
			g_menu_hook->remove( );
			rig.m_run_mode.set_unapproved_modpack( "textures" );
			const bool runs = screen.start( chamber( "restart" ) ) && !screen.showing( ) && g_started == "restart;restart;";

			return held && waits && cancelled && menu && played && runs;
		}

		struct clear_case_t {
			reason_t m_reason;
			bool     m_run_goes_on;
			bool     m_development_on;
			bool     m_session_marked;
			bool     m_holds;
		};

		// the case's one line counts, and holds the start or not; it is printed when not.
		bool holds_as_expected( const clear_case_t& entry ) {
			preflight::setup_t setup = stock_setup( reason_bit( entry.m_reason ) );

			// for rules, a setting that was outside earlier and none now.
			if( entry.m_reason == reason_t::rules ) {
				setup.m_badge.m_rules         = 0;
				setup.m_badge.m_rules_earlier = 1;
			}

			setup.m_run_goes_on    = entry.m_run_goes_on;
			setup.m_development_on = entry.m_development_on;
			setup.m_session_marked = entry.m_session_marked;

			line_t            lines[ preflight::max_lines ]{ };
			const std::size_t count = lines_for( setup, lines );

			const bool right = count == 1 && lines[ 0 ].m_counts &&
			                   ( preflight::problem_key( lines, count ) != 0 ) == entry.m_holds;

			if( !right )
				std::printf( "  %s: goes on %d, development %d, session %d\n", lines[ 0 ].m_title, entry.m_run_goes_on,
				             entry.m_development_on, entry.m_session_marked );

			return right;
		}

		// a line about the run so far holds a start only when the start goes on with the run, a development command is
		// still on or the coop session keeps its own cheat mark. the lines are listed either way.
		bool test_cleared_by_start( ) {
			const clear_case_t cases[]{
			    { reason_t::cheats_earlier, false, false, false, false },
			    { reason_t::cheats_earlier, true, false, false, true },
			    { reason_t::cheats_earlier, false, true, false, false },
			    { reason_t::cheats_earlier, false, false, true, true },
			    { reason_t::timescale_earlier, false, true, true, false },
			    { reason_t::timescale_earlier, true, false, false, true },
			    { reason_t::practice_earlier, false, true, true, false },
			    { reason_t::practice_earlier, true, false, false, true },
			    { reason_t::rules, false, true, true, false },
			    { reason_t::rules, true, false, false, true },
			    { reason_t::development, false, false, true, false },
			    { reason_t::development, true, false, false, true },
			    { reason_t::development, false, true, false, true },
			    // still there in the new attempt, whatever the start.
			    { reason_t::cheats, false, false, false, true },
			    { reason_t::timescale, false, false, false, true },
			};

			for( const clear_case_t& entry : cases ) {
				const bool right = holds_as_expected( entry );
				if( !right )
					return false;
			}

			// a setting outside the rules now holds beside one that was earlier.
			preflight::setup_t both      = stock_setup( reason_bit( reason_t::rules ) );
			both.m_badge.m_rules_earlier = 2;
			line_t            lines[ preflight::max_lines ]{ };
			const std::size_t count = lines_for( both, lines );

			return count == 2 && lines[ 0 ].m_holds && !lines[ 1 ].m_holds;
		}

		// cheats on earlier: a restart goes straight through while going on with the run waits, and Play anyway counts
		// for the next time too. the check opened by hand lists the line.
		bool test_start_clears( ) {
			rig_t rig;

			if( !start_gate( rig ) )
				return false;

			// an attempt is played with cheats on, they go off, and the chamber loads again.
			rig.m_game.enter( "sp_a1_intro3" );
			rig.m_state.m_challenge_mode = true;
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			rig.frames( 1 );
			rig.m_state.m_loading = true;
			rig.set( "sv_cheats", "0" );

			// a restart.
			PreflightScreen& screen    = rig.m_screen;
			const bool       restarted = screen.start( chamber( "restart" ) ) && !screen.showing( ) && g_started == "restart;";
			const bool       listed    = screen.open( ) && rig.lines( ) == 1 &&
			                    text_is( rig.line( 0 ).m_title, "Cheats were on" );
			screen.close( );

			// going on with the run, from a save.
			preflight::start_t goes_on = chamber( "save" );
			goes_on.m_run_goes_on      = true;

			const bool held   = screen.start( goes_on ) && screen.holding( ) && g_started == "restart;";
			const bool played = screen.play( ) && screen.start( goes_on ) && !screen.showing( ) &&
			                    g_started == "restart;save;save;";

			// cheats still on hold the restart.
			rig.set( "sv_cheats", "1" );
			const bool on = screen.start( chamber( "restart" ) ) && screen.holding( );

			return restarted && listed && held && played && on;
		}

		const test_t tests[]{
		    { "preflight every badge reason has a line", &test_every_reason },
		    { "preflight legal setup and line order", &test_legal_and_order },
		    { "preflight unverified fixes split", &test_fixes_split },
		    { "preflight fixes that wait", &test_waiting },
		    { "preflight rules and test mode lines", &test_rule_lines },
		    { "preflight instant savestates line", &test_instant_line },
		    { "preflight rule kinds", &test_rule_kinds },
		    { "preflight screen fixes lines", &test_screen_fixes },
		    { "preflight screen sets a rule back", &test_screen_rule_fix },
		    { "preflight screen closes with the game", &test_screen_closes },
		    { "preflight repeat rule", &test_repeat_rule },
		    { "preflight holds a run start with problems", &test_start_held },
		    { "preflight lets other starts through", &test_start_not_held },
		    { "preflight holds a restart in a map", &test_start_in_map },
		    { "preflight lines a start clears don't hold it", &test_cleared_by_start },
		    { "preflight lets a restart clear earlier cheats", &test_start_clears },
		};
	}

	template struct private_member_t< g_lines, &PreflightScreen::m_lines >;
	template struct private_member_t< g_count, &PreflightScreen::m_count >;
	template struct private_member_t< g_focus, &PreflightScreen::m_focus >;
	template struct private_member_t< g_engine_vgui, &PauseTakeover::m_engine_vgui >;
	template struct private_member_t< g_menu_hook, &PauseTakeover::m_OnGameUIActivated >;
	template struct private_member_t< g_menu_up, &pause::PauseScreen::m_open >;

	const add_tests_t add{ tests };
}
