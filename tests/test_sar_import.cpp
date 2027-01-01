#include "config.h"
#include "custom_actions/custom_actions.h"
#include "files.h"
#include "game_options/old_keys.h"
#include "game_options/remembered_cvar.h"
#include "import/sar_apply.h"
#include "import/sar_condition.h"
#include "import/sar_files.h"
#include "import/sar_plan.h"
#include "import/sar_script.h"
#include "import/sar_tables.h"
#include "sar_import_test_support.h"
#include "settings/settings_keys.h"
#include "test_support.h"
#include "tests.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>

namespace p2sr::tests {
	namespace {
		using custom_actions::step_kind_t;
		using sar_import::client_keys;
		using sar_import::condition_holds;
		using sar_import::condition_node_t;
		using sar_import::condition_scope;
		using sar_import::condition_world_t;
		using sar_import::expand_function;
		using sar_import::find_sar_cvar;
		using sar_import::game_file;
		using sar_import::import_state;
		using sar_import::import_state_t;
		using sar_import::keep_binds;
		using sar_import::parse_condition;
		using sar_import::row_range_t;
		using sar_import::sar_cvar_t;
		using sar_import::sar_cvar_value;
		using sar_import::sar_cvars;
		using sar_import::scope_t;
		using sar_import::value_map_t;

		// ---- the reader -------------------------------------------------

		// the functions of a cfg, expanded into the binds and actions they make.
		bool test_function_expansion( ) {
			// arguments, svars and escapes.
			const std::map< std::string, std::string > svars{ { "amount", "0.3" } };
			return expand_function( "a $1 $2; b $+2; c $#", { "x", "y", "z" }, svars ) == "a x y; b y z; c 3" &&
			       expand_function( "say $'hi$'; cost $$5; $-x $amount", { }, svars ) == "say \"hi\"; cost $5; x 0.3";
		}

		// a cfg's conditions, resolved by what they ask.
		bool test_conditions( ) {
			// a condition holds, and names the maps and mode it is scoped to.
			condition_node_t                           node;
			const std::map< std::string, std::string > svars{ { "category", "sp_cm" }, { "mode", "1" } };
			const std::map< std::string, std::string > cvars{ { "sv_cheats", "0" } };
			condition_world_t                          world;
			world.m_svars = &svars;
			world.m_cvars = &cvars;
			if( !( parse_condition( "?mode=1 & !#sv_cheats=1 | coop", node ) && condition_holds( node, world ) ) )
				return false;

			if( !parse_condition( "(map=a|map=b) & cm", node ) )
				return false;

			scope_t scope;
			if( !( condition_scope( node, world, scope ) && scope.m_maps.size( ) == 2 &&
			       scope.m_where == settings::only_in::challenge_mode ) )
				return false;

			if( !( parse_condition( "!coop", node ) && condition_scope( node, world, scope ) &&
			       scope.m_maps.empty( ) && scope.m_where == settings::only_in::single_player ) )
				return false;

			return !parse_condition( "(cm", node );
		}

		// ---- plans from fixtures ----------------------------------------

		// srconfigs as published: its README's scroll binds and a few of
		// its toggles bound, as a runner has them in config.cfg.
		bool test_srconfigs( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ]        = "+scrollup";
			bench->m_game.m_binds[ sdk::MOUSE_WHEEL_DOWN ]      = "+scrolldown";
			bench->m_game.m_binds[ settings::key_named( "F" ) ] = "fullbright_toggle";
			bench->m_game.m_binds[ settings::key_named( "G" ) ] = "useswap_toggle";
			bench->m_game.m_binds[ settings::key_named( "B" ) ] = "dialogue_toggle";
			bench->m_game.m_binds[ settings::key_named( "R" ) ] = "do_reset";
			bench->m_game.m_binds[ settings::key_named( "Z" ) ] = "+slowwalk 50";
			bench->m_game.m_binds[ settings::key_named( "X" ) ] = "toggleduck";
			bench->m_game.m_binds[ settings::key_named( "W" ) ] = "+forward";
			bench->m_game.m_binds[ settings::key_named( "V" ) ] = "viewsnap_next";
			bench->m_game.m_binds[ settings::key_named( "N" ) ] = "viewsnap_prev";
			bench->m_game.m_binds[ settings::key_named( "M" ) ] = "reset_sens";
			const plan_t plan                                   = bench->plan( "srconfigs" );

			// the scroll wheel jumps; use-swap's toggle sends both wheel keys to Use.
			const action_plan_t* useswap = action_of( plan, "Use-swap" );

			const bool binds = bound( plan, "MWHEELUP", "+jump" ) && bound( plan, "MWHEELDOWN", "+jump" ) &&
			                   bound( plan, "F", "p2sr_toggle fullbright" ) && bound( plan, "G", "+p2sr_action 7" ) &&
			                   bound( plan, "B", "p2sr_toggle feature_dialogue_mute" ) &&
			                   bound( plan, "R", "p2sr_restart" ) && bound( plan, "Z", "+p2sr_hold slow_walk" ) &&
			                   bound( plan, "X", "+p2sr_action 7" ) && !bind_of( plan, "W" ) && useswap &&
			                   useswap->m_action.m_mode == custom_actions::mode_t::toggle && useswap->m_action.m_steps.size( ) == 1 &&
			                   useswap->m_action.m_steps[ 0 ].m_kind == step_kind_t::key_remap &&
			                   useswap->m_action.m_steps[ 0 ].m_row == "MWHEELUP" &&
			                   useswap->m_action.m_steps[ 0 ].m_value == "+use" && action_of( plan, "Toggle duck" );

			// its settings: the SAR rows it sets, fullbright_amount (srconfigs' 0.1, now off the default), the slow
			// walk speed in the bind; its own machinery collapses to one line. srconfigs' defaults for its svars
			// change nothing; the rows the client has on already (Keep partners, Auto demos) stay as they are.
			const bool settings =
			    changed( plan, "feature_prevent_ehm", "1" ) && changed( plan, "feature_no_focus_sleep", "1" ) &&
			    changed( plan, "slow_walk_speed", "50" ) && changed( plan, "fullbright_brightness", "0.1" ) &&
			    changed( plan, "viewsnap_divider", "400" ) &&
			    changed( plan, "viewsnap_route_sp_a3_crazy_box", "viewsnap_crazy_box=hard" ) &&
			    bound( plan, "V", "p2sr_snap next" ) && bound( plan, "N", "p2sr_snap prev" ) &&
			    bound( plan, "M", "p2sr_snap reset" ) && changed( plan, "viewsnap_auto_arm", "0" ) &&
			    !skipped( plan, "viewsnap_next" ) && plan.m_settings.size( ) == 7 &&
			    skipped( plan, "srconfigs' own setup" ) && plan.m_triggers.empty( ) && plan.m_places.empty( );

			// applied, the rows and binds are there; Undo puts them back.
			const setting_id_t divider = bench->m_config.find( "viewsnap_divider" );
			applied_t          result;
			std::string        error;

			const bool undo = apply_plan( plan, bench->targets( ), result, error ) &&
			                  bench->m_game.m_binds[ settings::key_named( "V" ) ] == "p2sr_snap next" &&
			                  bench->m_config.saved( divider ) == 400.0 && undo_import( bench->targets( ), error ) &&
			                  bench->m_game.m_binds[ settings::key_named( "V" ) ] == "viewsnap_next" &&
			                  bench->m_config.saved( divider ) == 500.0;
			if( !( binds && settings && undo ) )
				dump( plan );

			return binds && settings && undo;
		}

		// the action remaps the wheel up to jump, held or toggled as mode says.
		bool remaps( const action_plan_t* action, custom_actions::mode_t mode ) {
			return action && action->m_action.m_mode == mode && action->m_action.m_steps.size( ) == 1 &&
			       action->m_action.m_steps[ 0 ].m_kind == step_kind_t::key_remap &&
			       action->m_action.m_steps[ 0 ].m_row == "MWHEELUP" &&
			       action->m_action.m_steps[ 0 ].m_value == "+jump";
		}

		// an alias that rebinds a key while held or switched on is a custom
		// action that remaps it; one that leaves the key on another bind isn't.
		bool test_rebind_aliases( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "rebind" );

			// held and toggled rebinds are remaps; one onto another bind isn't.
			const bool result = remaps( action_of( plan, "jumpscript" ), custom_actions::mode_t::hold ) &&
			                    remaps( action_of( plan, "wheeljump" ), custom_actions::mode_t::toggle ) &&
			                    !action_of( plan, "+stuck" ) && skipped( plan, "+stuck" ) &&
			                    bound( plan, "MOUSE4", "+p2sr_action 7" ) && bound( plan, "J", "+p2sr_action 7" ) &&
			                    !bind_of( plan, "MWHEELUP" );
			if( !result )
				dump( plan );

			return result;
		}

		// Slow walk is a key held on Keys & mouse. srconfigs' hold comes
		// over as that key with its speed; its switch, and an alias that
		// switches the speeds, come over as the held key, and the review says so.
		bool test_slow_walk_import( ) {
			// srconfigs' held key and its switch.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "Z" ) ] = "+slowwalk 50";
			bench->m_game.m_binds[ settings::key_named( "C" ) ] = "slowwalk_toggle";
			const plan_t         plan                           = bench->plan( "srconfigs" );
			const bind_change_t* held                           = bind_of( plan, "Z" );
			const bind_change_t* switched                       = bind_of( plan, "C" );
			const bool           srconfigs                      = bound( plan, "Z", "+p2sr_hold slow_walk" ) &&
			                       bound( plan, "C", "+p2sr_hold slow_walk" ) &&
			                       held->m_what == "Slow walk \xC2\xB7 On while held" &&
			                       switched->m_what.find( "no switch" ) != std::string::npos &&
			                       changed( plan, "slow_walk_speed", "50" ) && !setting_of( plan, "slow_walk" );

			const plan_t game  = bench->plan( "game" );
			const bool   alias = bound( game, "K", "+p2sr_hold slow_walk" ) &&
			                   bind_of( game, "K" )->m_what.find( "no switch" ) != std::string::npos;

			const bool result = srconfigs && alias;
			if( !result ) {
				dump( plan );
				dump( game );
			}

			return result;
		}

		// a bind through srconfigs' cm_only is a custom action that works only in challenge mode.
		bool test_cm_only_bind( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "J" ) ] = "cm_only fullbright_toggle";
			const plan_t plan                                   = bench->plan( "srconfigs" );

			// the key runs the action, and the action keeps the place.
			const action_plan_t* fullbright = action_of( plan, "Fullbright" );
			const bool           result     = own_key( plan, "J" ) && fullbright &&
			                    fullbright->m_action.m_place.m_where == settings::only_in::challenge_mode;
			if( !result )
				dump( plan );

			return result;
		}

		// the plan has one action on Duck, held, only in where.
		bool ducks_only_in( const plan_t& plan, settings::condition_t where ) {
			const action_plan_t* duck = action_of( plan, "Duck" );
			return duck && plan.m_actions.size( ) == 1 && duck->m_action.m_place.m_where == where &&
			       duck->m_action.m_mode == custom_actions::mode_t::press && duck->m_action.m_steps.size( ) == 1 &&
			       duck->m_action.m_steps[ 0 ].m_row == "+duck";
		}

		// a game action behind srconfigs' cm_only and its kind is a custom action for that place, nested ones for both.
		bool test_only_in_game_actions( ) {
			namespace only_in = settings::only_in;

			struct case_t {
				const char*           m_bind;
				settings::condition_t m_where;
			};

			constexpr case_t cases[]{
			    { "+cm_only duck", only_in::challenge_mode },
			    { "cm_only +duck", only_in::challenge_mode },
			    { "+non_cm_only duck", only_in::fullgame },
			    { "+cat_only coop_cm duck", only_in::challenge_mode | only_in::coop },
			    { "cm_only cat_only coop_cm +duck", only_in::challenge_mode | only_in::coop },
			};

			bool result = true;

			for( const case_t& each : cases ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "J" ) ] = each.m_bind;
				const plan_t plan                                   = bench->plan( "srconfigs" );

				if( own_key( plan, "J" ) && ducks_only_in( plan, each.m_where ) )
					continue;

				std::printf( "\n  %s", each.m_bind );
				dump( plan );
				result = false;
			}

			return result;
		}

		// what a place can't hold is listed, never dropped.
		bool test_only_in_left_out( ) {
			bool result = true;

			for( const char* bind : { "cm_only say hi", "+cm_only \"duck; use\"", "+non_cat_only fullgame duck",
			                          "+cat_only workshop duck", "+cm_only" } ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "J" ) ] = bind;
				const plan_t plan                                   = bench->plan( "srconfigs" );

				if( !bind_of( plan, "J" ) && skipped( plan, bind ) )
					continue;

				std::printf( "\n  %s", bind );
				dump( plan );
				result = false;
			}

			return result;
		}

		// the plan has an action that restarts in challenge mode only, worded for people.
		bool restarts_in_cm( const plan_t& plan ) {
			const action_plan_t* restart = action_of( plan, "Restart" );
			return restart && restart->m_action.m_place.m_where == settings::only_in::challenge_mode &&
			       restart->m_action.m_mode == custom_actions::mode_t::press &&
			       restart->m_action.m_steps.size( ) == 1 && restart->m_action.m_steps[ 0 ].m_row == "p2sr_restart" &&
			       restart->m_summary.find( "p2sr_" ) == std::string::npos;
		}

		// every way runners bind a restart is the client's Restart, once on a key; what only looks like one stays.
		bool test_restart_binds( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "restart" );

			// the command by itself, and beside others.
			const bool commands = bound( plan, "A", "p2sr_restart" ) && bound( plan, "B", "p2sr_restart" ) &&
			                      bind_of( plan, "B" )->m_what == "Restart" &&
			                      bound( plan, "C", "say again; p2sr_restart" ) &&
			                      bind_of( plan, "C" )->m_what == "Restart";

			// inside the player's aliases and functions, their own do_reset among them.
			const bool aliases = bound( plan, "D", "sv_cheats 0; p2sr_restart" ) &&
			                     bound( plan, "E", "sv_cheats 0; p2sr_restart" ) &&
			                     bound( plan, "F", "p2sr_restart" ) && bound( plan, "G", "p2sr_restart" ) &&
			                     bound( plan, "H", "p2sr_restart" );

			// the timescale's own switch, whose speed goes to the client's row.
			const bool timescale = bound( plan, "N", "p2sr_timescale" ) &&
			                       changed( plan, "practice_timescale", "0.25" );

			// in challenge mode only; J asks for it twice.
			const bool places = restarts_in_cm( plan ) && own_key( plan, "I" ) && own_key( plan, "J" ) &&
			                    !skipped( plan, "Key J" );

			const bool others = !bind_of( plan, "K" ) && !bind_of( plan, "L" ) && !bind_of( plan, "M" );

			// the review says which key restarts only the level.
			const bool told = !plan.m_notes.empty( ) && plan.m_notes[ 0 ] == game_options::restart_moved_text;

			if( !( commands && aliases && timescale && places && others && told ) )
				dump( plan );

			return commands && aliases && timescale && places && others && told;
		}

		// srconfigs' cm_only do_reset restarts in challenge mode only, as its README binds it, also when none of
		// srconfigs' files were read.
		bool test_cm_only_restart( ) {
			for( const char* folder : { "srconfigs", "game" } ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "R" ) ] = "cm_only do_reset; cat_only amc stopvideos";
				const plan_t plan                                   = bench->plan( folder );

				// the other command stays on the key.
				const bind_change_t* bind = bind_of( plan, "R" );
				const bool           rest = bind && bind->m_own_key && bind_text( *bind, 7 ) == "cat_only amc stopvideos" &&
				                  skipped( plan, "cat_only amc stopvideos" );

				if( !rest || !restarts_in_cm( plan ) ) {
					std::printf( "\n  %s", folder );
					dump( plan );
					return false;
				}
			}

			return true;
		}

		// the game's and SAR's commands the client has its own for.
		bool test_client_commands( ) {
			struct case_t {
				const char* m_bind;
				const char* m_becomes;  // null: it stays
			};

			constexpr case_t cases[]{
			    { "restart", "p2sr_restart" },
			    { "sar_teleport_setpos", "p2sr_mark" },
			    { "sar_teleport", "p2sr_goto" },
			    { "sar_chat", "say" },
			    { "incrementvar in_forceuser 0 1 1", "p2sr_switch_robot" },
			    { "toggle in_forceuser", "p2sr_switch_robot" },
			    { "toggle host_timescale 1 0.25", "p2sr_timescale" },
			    { "toggle cl_fov 90 110", "p2sr_setting_switch cl_fov 90 110" },
			    { "toggle sar_disable_weapon_sway", "p2sr_toggle feature_no_weapon_sway" },
			    { "toggle host_timescale 0.5 0.25", nullptr },
			    { "toggle sv_cheats", nullptr },
			    { "toggle sar_hud_velocity", nullptr },
			    { "sar_teleport noportals", nullptr },
			};

			for( const case_t& each : cases ) {
				auto bench = make_bench( );
				if( !bench )
					return false;

				bench->m_game.m_binds[ settings::key_named( "R" ) ] = each.m_bind;
				const plan_t plan                                   = bench->plan( "game" );

				if( !( each.m_becomes ? bound( plan, "R", each.m_becomes ) : !bind_of( plan, "R" ) ) ) {
					std::printf( "\n  %s", each.m_bind );
					dump( plan );
					return false;
				}
			}

			return true;
		}

		// the import names a command as its row on Keys & mouse does.
		bool test_client_key_labels( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			std::map< std::string, std::string > labels;
			for( const auto& row : bench->m_options.key_commands( ) )
				labels[ row.m_command ] = row.m_label;

			for( const auto& key : client_keys ) {
				if( labels[ key.m_command ] != key.m_label ) {
					std::printf( "\n  %s isn't called %s\n", key.m_command, key.m_label );
					return false;
				}
			}

			return true;
		}

		// an alias that asks where you play is left out with why, never imported as if it worked everywhere.
		bool test_places_in_aliases( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "places" );

			const bool left_out = !bind_of( plan, "Z" ) && skipped( plan, "+fullgame_duck" ) && !bind_of( plan, "X" ) &&
			                      skipped( plan, "coop_text" ) && !bind_of( plan, "V" ) && skipped( plan, "greet" );

			const bool nested = own_key( plan, "N" ) &&
			                    ducks_only_in( plan, settings::only_in::challenge_mode | settings::only_in::coop );

			if( !( left_out && nested ) )
				dump( plan );

			return left_out && nested;
		}

		// a cfg written by hand: its binds, settings, actions and what is left out.
		bool test_handmade( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "handmade" );

			// the binds, and the one custom action.
			const action_plan_t* crouch = action_of( plan, "Duck" );
			const bool           binds  = bound( plan, "F", "p2sr_toggle fullbright" ) &&
			                   bound( plan, "SHIFT", "+p2sr_hold slow_walk" ) &&
			                   bound( plan, "V", "p2sr_setting_switch cl_fov 90 110" ) &&
			                   bound( plan, "MWHEELUP", "+jump" ) && bound( plan, "MWHEELDOWN", "+jump" ) &&
			                   own_key( plan, "C" ) && !bind_of( plan, "E" ) && !bind_of( plan, "Q" ) &&
			                   !bind_of( plan, "H" ) && skipped( plan, "sar_hud_velocity 0" );
			const bool action = plan.m_actions.size( ) == 1 && crouch == &plan.m_actions[ 0 ] &&
			                    crouch->m_action.m_place.m_where == settings::only_in::challenge_mode &&
			                    crouch->m_action.m_steps.size( ) == 1 &&
			                    crouch->m_action.m_steps[ 0 ].m_kind == step_kind_t::game_action;

			// the file re-binds its keys at every start: the review says the client keeps the import's.
			const bool note =
			    bind_of( plan, "F" ) && bind_of( plan, "F" )->m_file == "binds.cfg" && plan.m_notes.size( ) == 1 &&
			    plan.m_notes[ 0 ] ==
			        "binds.cfg sets these keys at every start; the client keeps your imported binds.";

			const bool settings = changed( plan, "feature_prevent_ehm", "1" ) &&
			                      changed( plan, "feature_no_viewmodel_shadow", "1" ) &&
			                      changed( plan, "fullbright_brightness", "0.2" ) &&
			                      changed( plan, "slow_walk_speed", "90" ) &&
			                      !setting_of( plan, "feature_no_weapon_sway" ) && !setting_of( plan, "sensitivity" ) &&
			                      !setting_of( plan, "fps_max" ) && plan.m_kept == 2 &&
			                      skipped( plan, "sar_hud_velocity 1" ) && skipped( plan, "sar_ghost_enable" );

			// sar_on_load: the FPS cap on one map (its kept setting), the
			// shadows' value on two maps, weapon sway on only in challenge mode
			// (off elsewhere), the shadows in coop's full game (amc).
			const bool rules =
			    plan.m_places.size( ) == 4 && plan.m_places[ 0 ].m_step.m_row == "game_options.fps_max" &&
			    plan.m_places[ 0 ].m_step.m_value == "60" &&
			    plan.m_places[ 0 ].m_place.m_maps == std::vector< std::string >{ "sp_a2_bts6" } &&
			    !plan.m_places[ 0 ].m_normal_off && plan.m_places[ 1 ].m_step.m_row == "feature_no_viewmodel_shadow" &&
			    plan.m_places[ 1 ].m_step.m_value == "0" &&
			    plan.m_places[ 1 ].m_place.m_where == settings::only_in::anywhere &&
			    plan.m_places[ 1 ].m_place.m_maps == std::vector< std::string >{ "sp_a2_bts6", "sp_a2_bts5" } &&
			    !plan.m_places[ 1 ].m_normal_off && plan.m_places[ 2 ].m_step.m_row == "feature_no_weapon_sway" &&
			    plan.m_places[ 2 ].m_step.m_value == "1" &&
			    plan.m_places[ 2 ].m_place.m_where == settings::only_in::challenge_mode &&
			    plan.m_places[ 2 ].m_place.m_maps.empty( ) && plan.m_places[ 2 ].m_normal_off &&
			    plan.m_places[ 3 ].m_step.m_row == "feature_no_viewmodel_shadow" &&
			    plan.m_places[ 3 ].m_place.m_where == ( settings::only_in::coop | settings::only_in::fullgame ) &&
			    !skipped( plan, "fps_max 60" );

			const bool trigger_sets = plan.m_triggers.size( ) == 1 && plan.m_triggers[ 0 ].m_name == "Container" &&
			                          plan.m_triggers[ 0 ].m_rules.size( ) == 2;
			if( !( binds && action && note && settings && rules && trigger_sets ) )
				dump( plan );

			return binds && action && note && settings && rules && trigger_sets;
		}

		// files that run each other are read once.
		bool test_exec_cycle( ) {
			// every file of a folder that runs itself in a loop.
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "cycle", true );

			// every file once; the loop and the missing file listed; config.cfg never read.
			bool loop = false;

			for( const skip_t& skip : plan.m_skipped )
				loop = loop || ( skip.m_what == "exec a.cfg" && skip.m_reason.find( "loop" ) != std::string::npos );

			const bool files = plan.m_files.size( ) >= 4 && loop && skipped( plan, "exec gone.cfg" ) &&
			                   !skipped( plan, "missing" );
			const bool settings = changed( plan, "feature_no_focus_sleep", "1" ) &&
			                      skipped( plan, "sar_always_transmit_heavy_ents" ) &&
			                      !setting_of( plan, "feature_prevent_ehm" );

			// practice.cfg, which the player runs by hand, is read once chosen
			// and not by default: only autoexec.cfg starts chosen.
			const bool by_hand = bound( plan, "X", "+duck" ) && !bound( bench->plan( "cycle" ), "X", "+duck" );
			if( !( files && settings && by_hand ) )
				dump( plan );

			return files && settings && by_hand;
		}

		// every SAR cvar the client has a row for, each to its row's value:
		// a setting or a game option, a number kept in its row's range, a
		// choice value by value.
		bool test_every_cvar( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			// the client blocks all of a demo's commands by default; a player turned it off.
			bool         passed = bench->m_config.set_text( bench->m_config.find( "demo_commands_block" ), "off" );
			const plan_t plan   = bench->plan( "every" );

			const setting_change_t* fov     = setting_of( plan, "cl_fov" );
			const bool              options = fov && fov->m_step.m_kind == step_kind_t::option && fov->m_step.m_value == "110" &&
			                     changed( plan, "cl_viewmodelfov", "90" );
			const bool rows =
			    changed( plan, "feature_prevent_ehm", "1" ) && changed( plan, "feature_no_focus_sleep", "1" ) &&
			    changed( plan, "feature_keep_steam_logon", "0" ) && changed( plan, "feature_no_weapon_sway", "1" ) &&
			    changed( plan, "feature_no_viewmodel_shadow", "1" ) &&
			    changed( plan, "feature_frametime_uncap", "0" ) && changed( plan, "performance_loading", "0" ) &&
			    changed( plan, "feature_auto_demos", "0" ) && changed( plan, "demo_commands_block", "all" ) &&
			    changed( plan, "feature_no_minor_angle_decay", "0" ) &&
			    changed( plan, "feature_no_small_angle_decay", "0" ) && plan.m_settings.size( ) == 13;
			const bool skips = skipped( plan, "cl_crosshairsize 4" ) && skipped( plan, "cl_crosshairalpha 128" ) &&
			                   skipped( plan, "sar_crosshair_mode 1" ) && skipped( plan, "sar_hud_position 1" ) &&
			                   skipped( plan, "sar_tas_playback_rate 2" ) && skipped( plan, "sar_patch_bhop 1" ) &&
			                   plan.m_kept == 0;

			// the values that set nothing, and the kinds on their own.
			const row_range_t fov_range{ 45.0, 140.0, true };
			std::string       value;
			const bool        kinds =
			    !sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "0", fov_range, value ) &&
			    sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "120.4", fov_range, value ) && value == "120" &&
			    sar_cvar_value( *find_sar_cvar( "sar_force_fov" ), "20", fov_range, value ) && value == "45" &&
			    sar_cvar_value( *find_sar_cvar( "sar_demo_blacklist_all" ), "1", { }, value ) && value == "all" &&
			    sar_cvar_value( *find_sar_cvar( "sar_fast_load_preset" ), "none", { }, value ) && value == "0" &&
			    // the load delay is a coop session's own, never saved: the import leaves it.
			    find_sar_cvar( "sar_load_delay" )->m_map == value_map_t::skip &&
			    !sar_cvar_value( *find_sar_cvar( "sar_demo_blacklist_all" ), "0", { }, value );

			if( !( passed && options && rows && skips && kinds ) )
				dump( plan );

			return passed && options && rows && skips && kinds;
		}

		// every SAR row names what SAR says it does, and every skip why.
		bool test_cvar_table( ) {
			for( const sar_cvar_t& row : sar_cvars ) {
				const bool skip = row.m_map == value_map_t::skip;

				const bool valid = row.m_source && row.m_source[ 0 ] &&
				                   ( skip ? row.m_note && !row.m_setting : row.m_setting && !row.m_note ) &&
				                   ( row.m_map == value_map_t::choice ) == ( row.m_values != nullptr );
				if( !valid ) {
					std::printf( "\n  %s\n", row.m_cvar );
					return false;
				}
			}

			return true;
		}

		// which files of a game folder are listed, and who runs which.
		bool test_file_list( ) {
			// autoexec.cfg, the files it runs under it (each once, the loop
			// cut), then the file run by hand.
			const std::vector< cfg_file_t > files = find_cfg_files( fixture_path( "fixtures/sar_import/cycle" ) );

			const bool chain = files.size( ) == 4 && files[ 0 ].m_name == "autoexec.cfg" &&
			                   files[ 0 ].m_parent.empty( ) && files[ 1 ].m_name == "a.cfg" &&
			                   files[ 1 ].m_parent == "autoexec.cfg" && files[ 1 ].m_note == "Run by autoexec.cfg" &&
			                   files[ 2 ].m_name == "b.cfg" && files[ 2 ].m_parent == "autoexec.cfg" &&
			                   files[ 2 ].m_runner == "a.cfg" && files[ 2 ].m_note == "Run by a.cfg" &&
			                   files[ 3 ].m_name == "practice.cfg" && files[ 3 ].m_parent.empty( ) &&
			                   files[ 3 ].m_runner.empty( ) && files[ 0 ].m_chosen && !files[ 3 ].m_chosen;
			if( !chain ) {
				for( const cfg_file_t& file : files )
					std::printf( "\n  file %s (%s)", file.m_name.c_str( ), file.m_parent.c_str( ) );

				std::printf( "\n" );
			}

			return chain && game_file( "config.cfg" ) && game_file( "VALVE.RC" ) && !game_file( "extra.cfg" );
		}

		// ---- apply and undo ---------------------------------------------

		// the sar_on_load rules are the rows' values by place, after the row's own; weapon sway is off outside
		// challenge mode.
		bool places_applied( bench_t& bench, const applied_t& result ) {
			const setting_id_t                         shadow  = bench.m_config.find( "feature_no_viewmodel_shadow" );
			const setting_id_t                         sway    = bench.m_config.find( "feature_no_weapon_sway" );
			const setting_id_t                         fps     = bench.m_config.find( "game_options.fps_max" );
			const std::vector< settings::exception_t > shadows = bench.m_rows.places( shadow );
			const std::vector< settings::exception_t > sways   = bench.m_rows.places( sway );
			const std::vector< settings::exception_t > caps    = bench.m_rows.places( fps );

			if( !( result.m_places == 4 && shadows.size( ) == 2 && shadows[ 0 ].m_value == 0.0 &&
			       shadows[ 0 ].m_place.m_maps.size( ) == 2 &&
			       shadows[ 1 ].m_place.m_where == ( settings::only_in::coop | settings::only_in::fullgame ) &&
			       bench.m_config.saved( shadow ) == 1.0 && sways.size( ) == 1 && sways[ 0 ].m_value == 1.0 &&
			       sways[ 0 ].m_place.m_where == settings::only_in::challenge_mode && bench.m_config.saved( sway ) == 0.0 &&
			       caps.size( ) == 1 && caps[ 0 ].m_value == 60.0 ) )
				return false;

			return true;
		}

		// Apply writes the rows and binds, Undo puts them back.
		bool test_apply_undo( ) {
			// a bench with two binds of the player's, and what it looks like before.
			auto bench = make_bench( );
			if( !bench )
				return false;

			bench->m_game.m_binds[ settings::key_named( "F" ) ]        = "impulse 101";
			bench->m_game.m_binds[ settings::key_named( "E" ) ]        = "+use";
			const std::map< std::int32_t, std::string > binds_before   = bench->m_game.m_binds;
			const std::map< std::string, float >        vars_before    = bench->m_game.m_variables;
			const std::string                           config_before  = settings_text( *bench );
			const std::size_t                           actions_before = bench->m_actions.actions( ).size( );
			const std::string                           trigger_file   = triggers::user_path( bench->m_user_data.c_str( ), "sp_a1_intro1" );

			// apply the hand-made plan.
			const plan_t plan = bench->plan( "handmade" );
			applied_t    result;
			std::string  error;
			bool         passed = apply_plan( plan, bench->targets( ), result, error ) && result.m_failed.empty( ) &&
			              can_undo( bench->m_user_data );

			// applied: the binds, a setting, the action and the trigger file are there.
			std::string text;
			passed = passed && bench->m_game.m_binds[ settings::key_named( "F" ) ] == "p2sr_toggle fullbright" &&
			         bench->m_game.m_binds[ sdk::MOUSE_WHEEL_UP ] == "+jump" &&
			         bench->m_config.saved( bench->m_config.find( "feature_prevent_ehm" ) ) == 1.0 &&
			         bench->m_actions.actions( ).size( ) == actions_before + 1 && read_file( trigger_file, text ) &&
			         result.m_binds == plan.m_binds.size( );

			// the action for a place has its key itself.
			passed = passed && bench->m_game.m_binds[ settings::key_named( "C" ) ].empty( ) &&
			         bench->m_actions.actions( ).back( ).m_keys == std::vector< std::int32_t >{ settings::key_named( "C" ) };

			passed = passed && places_applied( *bench, result );

			if( !passed ) {
				for( const std::string& failed : result.m_failed )
					std::printf( "\n  refused: %s", failed.c_str( ) );

				std::printf( "\n  apply: %s\n", error.c_str( ) );
				dump( plan );

				return false;
			}

			const setting_id_t shadow = bench->m_config.find( "feature_no_viewmodel_shadow" );
			const setting_id_t sway   = bench->m_config.find( "feature_no_weapon_sway" );

			// a second import keeps the first's values for Undo, and adds no place twice.
			passed = apply_plan( plan, bench->targets( ), result, error ) && bench->m_rows.places( sway ).size( ) == 1;

			// nor does a key run the actions of both.
			std::size_t on_c{ };
			for( const custom_actions::action_t& action : bench->m_actions.actions( ) )
				on_c += action.m_keys == std::vector< std::int32_t >{ settings::key_named( "C" ) } ? 1 : 0;

			passed = passed && on_c == 1;
			passed = passed && undo_import( bench->targets( ), error ) && !can_undo( bench->m_user_data );

			const bool same = bench->m_game.m_binds == binds_before && bench->m_game.m_variables == vars_before &&
			                  settings_text( *bench ) == config_before &&
			                  bench->m_actions.actions( ).size( ) == actions_before &&
			                  bench->m_rows.places( sway ).empty( ) && bench->m_rows.places( shadow ).empty( ) &&
			                  bench->m_rows.places( bench->m_config.find( "game_options.fps_max" ) ).empty( ) &&
			                  !read_file( trigger_file, text );
			if( !same ) {
				for( const auto& [ code, bind ] : bench->m_game.m_binds )
					std::printf( "\n  bind %s: %s", settings::engine_key_name( code ), bind.c_str( ) );

				std::printf( "\n" );
			}

			return passed && same;
		}

		// a cfg that binds imported keys again at the next start: the client
		// binds them back, leaves a key the player changed since alone, and
		// stops once the import is undone.
		bool test_kept_binds( ) {
			auto bench = make_bench( );
			if( !bench )
				return false;

			const plan_t plan = bench->plan( "handmade" );
			applied_t    result;
			std::string  error;
			bool         passed = apply_plan( plan, bench->targets( ), result, error );

			// one imported bind undone by the game, another changed by the player.
			const std::int32_t   f     = settings::key_named( "F" );
			const std::int32_t   v     = settings::key_named( "V" );
			const import_state_t state = import_state( bench->m_user_data );
			const std::size_t    filed = static_cast< std::size_t >(
                std::count_if( plan.m_binds.begin( ), plan.m_binds.end( ),
			                      []( const bind_change_t& change ) { return !change.m_file.empty( ); } ) );
			bench->m_game.m_binds[ f ] = bind_of( plan, "F" )->m_before;
			bench->m_game.m_binds[ v ] = "echo mine";
			const bool kept            = passed && state.m_undo && state.m_time > 0 && filed > 1 && state.m_keep.size( ) == filed &&
			                  keep_binds( state.m_keep, bench->targets( ) ) == 1 &&
			                  bench->m_game.m_binds[ f ] == "p2sr_toggle fullbright" && bench->m_game.m_binds[ v ] == "echo mine";

			bench->m_game.m_binds[ f ]  = bind_of( plan, "F" )->m_before;
			const bool           undone = undo_import( bench->targets( ), error );
			const import_state_t after  = import_state( bench->m_user_data );

			if( !kept )
				std::printf( "\n  kept %zu of %zu binds\n", state.m_keep.size( ), filed );

			return kept && undone && !after.m_undo && after.m_keep.empty( );
		}

		constexpr test_t tests[]{
		    { "sar import function expansion", &test_function_expansion },
		    { "sar import conditions", &test_conditions },
		    { "sar import srconfigs", &test_srconfigs },
		    { "sar import cm_only bind", &test_cm_only_bind },
		    { "sar import only in game actions", &test_only_in_game_actions },
		    { "sar import only in left out", &test_only_in_left_out },
		    { "sar import restart binds", &test_restart_binds },
		    { "sar import cm_only restart", &test_cm_only_restart },
		    { "sar import client commands", &test_client_commands },
		    { "sar import client key labels", &test_client_key_labels },
		    { "sar import places in aliases", &test_places_in_aliases },
		    { "sar import hand-made autoexec", &test_handmade },
		    { "sar import rebinding aliases", &test_rebind_aliases },
		    { "sar import slow walk key", &test_slow_walk_import },
		    { "sar import exec cycle", &test_exec_cycle },
		    { "sar import every cvar", &test_every_cvar },
		    { "sar import cvar table", &test_cvar_table },
		    { "sar import file list", &test_file_list },
		    { "sar import apply undo", &test_apply_undo },
		    { "sar import kept binds", &test_kept_binds },
		};
	}

	const add_tests_t add{ tests };
}
