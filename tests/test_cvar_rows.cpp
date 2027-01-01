#include "client.h"
#include "config.h"
#include "console_commands.h"
#include "demos/demo_stamps.h"
#include "fake_cvars.h"
#include "fixes.h"
#include "game_options/cvar_rows.h"
#include "game_options/game_options_model.h"
#include "game_options/old_keys.h"
#include "game_options/portal_funnel.h"
#include "game_options/remembered_cvar.h"
#include "game_options_test_support.h"
#include "loading/load_screen_delays.h"
#include "report_test_support.h"
#include "run/run_mode.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "test_support.h"
#include "tests.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::tests {
	namespace {
		using game_options::cvar_sources_t;

		using game_options::CvarRows;

		using game_options::funnel_now;

		using game_options::funnel_t;

		using game_options::kept_option_t;

		using game_options::kept_options;

		using game_options::remembered_fov;

		using game_options::remembered_fps_max;

		using game_options::remembered_motion_blur;

		using game_options::remembered_portal_pvs;

		using game_options::remembered_save_screenshot;

		using game_options::remembered_viewmodel_fov;

		using game_options::RememberedCvar;

		// the FOV: nothing to restore at first, only values in range are kept, under a hidden setting.
		bool fov_is_remembered( Config& config, RememberedCvar& fov ) {
			char line[ 32 ]{ };

			if( fov.restore_command( line, sizeof( line ) ) || fov.remember( 105.0f ) || fov.cvar( ) ||
			    !fov.install( config, remembered_fov ) )
				return false;

			const bool empty = !fov.restore_command( line, sizeof( line ) ) && fov.remembered( ) == 0.0f &&
			                   std::strcmp( fov.cvar( ), "cl_fov" ) == 0;
			const bool ranged = !fov.remember( 30.0f ) && !fov.remember( 200.0f ) && fov.remembered( ) == 0.0f;
			const bool kept   = fov.remember( 105.0f ) && !fov.remember( 105.0f ) &&
			                  fov.restore_command( line, sizeof( line ) ) && std::strcmp( line, "cl_fov 105" ) == 0;
			const bool cramped = !fov.restore_command( line, 4 );
			const bool hidden  = std::strchr( remembered_fov.m_setting, '.' ) != nullptr &&
			                    config.find( remembered_fov.m_setting ) != invalid_setting;
			const bool twice = fov.install( config, remembered_fov ) && fov.remembered( ) == 105.0f;

			if( !( empty && ranged && kept && cramped && hidden && twice ) )
				std::printf( "  empty=%d ranged=%d kept=%d cramped=%d hidden=%d twice=%d\n", empty, ranged, kept,
				             cramped, hidden, twice );

			return empty && ranged && kept && cramped && hidden && twice;
		}

		// the portal gun's FOV has its own hidden setting, cvar and range.
		bool viewmodel_fov_is_remembered( Config& config, RememberedCvar& viewmodel, const RememberedCvar& fov ) {
			char line[ 32 ]{ };

			// the portal gun's: its own hidden setting, cvar and range (40 to 90).
			const bool gun = viewmodel.install( config, remembered_viewmodel_fov ) && viewmodel.remembered( ) == 0.0f &&
			                 !viewmodel.remember( 105.0f ) && !viewmodel.remember( 35.0f ) &&
			                 viewmodel.remember( 70.0f ) && viewmodel.restore_command( line, sizeof( line ) ) &&
			                 std::strcmp( line, "cl_viewmodelfov 70" ) == 0 &&
			                 std::strchr( remembered_viewmodel_fov.m_setting, '.' ) != nullptr &&
			                 fov.remembered( ) == 105.0f;

			return gun;
		}

		// the FPS cap the same way, never held back by a feature row.
		bool fps_cap_is_remembered( Config& config, RememberedCvar& fps ) {
			char line[ 32 ]{ };

			// the FPS cap the same way, from 30 to 999: load_uncap's 0
			// during a load is never kept. it needs no hold row.
			const bool cap = fps.install( config, remembered_fps_max ) && !fps.remember( 0.0f ) &&
			                 !fps.remember( 29.0f ) && !fps.remember( 1000.0f ) && fps.remember( 144.0f ) &&
			                 fps.restore_command( line, sizeof( line ) ) && std::strcmp( line, "fps_max 144" ) == 0 &&
			                 std::strchr( remembered_fps_max.m_setting, '.' ) != nullptr;
			bool unheld = false;

			for( const kept_option_t& option : kept_options )
				unheld = unheld || ( option.m_option == &remembered_fps_max && !option.m_hold );

			if( !( cap && unheld ) )
				std::printf( "  cap=%d unheld=%d\n", cap, unheld );

			return cap && unheld;
		}

		// the next start restores all three.
		bool remembered_after_reload( const char* path ) {
			char line[ 32 ]{ };

			Config         config;
			RememberedCvar fov;
			RememberedCvar viewmodel;
			RememberedCvar fps;

			return config.load( path ) && fov.install( config, remembered_fov ) && fov.remembered( ) == 105.0f &&
			       fov.restore_command( line, sizeof( line ) ) && std::strcmp( line, "cl_fov 105" ) == 0 &&
			       viewmodel.install( config, remembered_viewmodel_fov ) && viewmodel.remembered( ) == 70.0f &&
			       fps.install( config, remembered_fps_max ) && fps.remembered( ) == 144.0f;
		}

		// the FOVs and FPS cap kept in the client's own config: nothing to restore at first, only values
		// in the row's range are kept, and they are there after the config loads again.
		bool test_remembered_options( ) {
			TempFolder folder{ "remembered_options" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar fov;
				RememberedCvar viewmodel;
				RememberedCvar fps;

				const bool view = fov_is_remembered( config, fov );
				const bool gun  = viewmodel_fov_is_remembered( config, viewmodel, fov );
				const bool cap  = fps_cap_is_remembered( config, fps );

				if( !( view && gun && cap ) ) {
					std::printf( "  fov=%d gun=%d cap=%d\n", view, gun, cap );

					return false;
				}

				// the Client's save, at its next save point.
				config.save( );
			}

			return remembered_after_reload( folder.path( ) );
		}

		// motion blur: nothing is set until the row was used, and off is a value. only the row changes it, and the next start
		// has it.
		bool test_motion_blur_stays( ) {
			TempFolder folder{ "motion_blur" };
			char       line[ 64 ]{ };
			{
				Config         config;
				RememberedCvar blur;

				if( !config.load( folder.path( ) ) || !blur.install( config, remembered_motion_blur ) || !blur.owned( ) ||
				    blur.restore_command( line, sizeof( line ) ) )
					return false;

				if( !blur.remember( 0.0f ) || blur.remember( 0.0f ) || blur.remember( -1.0f ) )
					return false;

				config.save( );
			}

			Config         config;
			RememberedCvar blur;

			return config.load( folder.path( ) ) && blur.install( config, remembered_motion_blur ) &&
			       blur.restore_command( line, sizeof( line ) ) &&
			       std::strcmp( line, "mat_motion_blur_enabled 0" ) == 0 && blur.remember( 1.0f ) &&
			       blur.restore_command( line, sizeof( line ) ) && std::strcmp( line, "mat_motion_blur_enabled 1" ) == 0;
		}

		// with nothing saved both are off and say so; only 0 and 1 are kept.
		bool owned_options_start_off( Config& config, RememberedCvar& pvs, RememberedCvar& shot ) {
			char line[ 64 ]{ };

			const bool fresh = pvs.install( config, remembered_portal_pvs ) &&
			                   shot.install( config, remembered_save_screenshot ) && pvs.owned( ) && shot.owned( ) &&
			                   pvs.remembered( ) == 0.0f && shot.remembered( ) == 0.0f &&
			                   pvs.restore_command( line, sizeof( line ) ) &&
			                   std::strcmp( line, "r_portal_use_pvs_optimization 0" ) == 0 &&
			                   shot.restore_command( line, sizeof( line ) ) &&
			                   std::strcmp( line, "save_screenshot 0" ) == 0;

			const bool kept = !pvs.remember( 2.0f ) && pvs.remember( 1.0f ) &&
			                  pvs.restore_command( line, sizeof( line ) ) &&
			                  std::strcmp( line, "r_portal_use_pvs_optimization 1" ) == 0 && shot.remember( 1.0f ) &&
			                  shot.remember( 0.0f ) && shot.restore_command( line, sizeof( line ) ) &&
			                  std::strcmp( line, "save_screenshot 0" ) == 0;

			return fresh && kept;
		}

		// both rows are Video toggles that send the cvar, whatever the game held.
		bool owned_rows_toggle( ) {
			fake_game_t      game = sample_game( );
			GameOptionsModel model( game.sources( ) );
			model.refresh( );
			const bool rows = value_row( model, "Portal visibility" ).m_on &&
			                  value_row( model, "Screenshots with saves" ).m_on &&
			                  model.toggle( model.find( "r_portal_use_pvs_optimization" ) ) &&
			                  game.m_variables[ "r_portal_use_pvs_optimization" ] == 0.0f &&
			                  model.toggle( model.find( "save_screenshot" ) ) &&
			                  game.m_variables[ "save_screenshot" ] == 0.0f;

			return rows;
		}

		// how many of the two no feature row holds back.
		int unheld_owned_options( ) {
			int held = 0;

			for( const kept_option_t& option : kept_options ) {
				if( ( option.m_option == &remembered_portal_pvs || option.m_option == &remembered_save_screenshot ) &&
				    !option.m_hold )
					++held;
			}

			return held;
		}

		// the portal visibility and save screenshot rows are Video toggles
		// the client owns: off with nothing saved (the game's own 1 is not kept),
		// the "set it off" command is always there, and only a row changes them.
		bool test_owned_options( ) {
			TempFolder folder{ "owned_options" };
			{
				Config config;

				if( !config.load( folder.path( ) ) )
					return false;

				RememberedCvar pvs;
				RememberedCvar shot;

				if( !owned_options_start_off( config, pvs, shot ) )
					return false;

				config.save( );
			}

			// the next start has both values.
			Config         config;
			RememberedCvar pvs;
			RememberedCvar shot;
			const bool     restart = config.load( folder.path( ) ) && pvs.install( config, remembered_portal_pvs ) &&
			                     shot.install( config, remembered_save_screenshot ) && pvs.remembered( ) == 1.0f &&
			                     shot.remembered( ) == 0.0f;

			const bool rows = owned_rows_toggle( );
			const int  held = unheld_owned_options( );

			// say which part failed.
			if( !( restart && rows && held == 2 ) )
				std::printf( "  restart=%d rows=%d held=%d\n", restart, rows, held );

			return restart && rows && held == 2;
		}

		// slow walk, fullbright and the funnel: the rows set the game's cvars
		// only while they differ from the default, and the player's own values come
		// back when a row goes off and when the game quits.
		struct cvar_game_t {
			fake_game_t m_game{ };
			cvar_game_t( ) {
				m_game.m_variables = { { "cl_forwardspeed", 150.0f },
				                       { "cl_backspeed", 160.0f },
				                       { "cl_sidespeed", 170.0f },
				                       { "mat_ambient_light_r", 0.02f },
				                       { "mat_ambient_light_g", 0.03f },
				                       { "mat_ambient_light_b", 0.04f },
				                       { "sv_player_funnel_into_portals", 1.0f } };
			}

			// the fake game's variables as sources.
			cvar_sources_t sources( ) {
				const sources_t game = m_game.sources( );
				return { &m_game, game.m_variable, game.m_command };
			}

			// one variable.
			float value( const char* name ) {
				return m_game.m_variables[ name ];
			}
		};

		// the rows: the rules' range, the defaults, and the pages they show on.
		bool cvar_rows_declared( const Config& config ) {
			// the slow walk and fullbright rows.
			const setting_id_t slow  = config.find( CvarRows::slow_walk_setting );
			const setting_id_t speed = config.find( CvarRows::slow_speed_setting );
			const setting_id_t level = config.find( CvarRows::brightness_setting );

			const setting_info_t* speed_info = config.info( speed );
			const setting_info_t* level_info = config.info( level );

			const bool rows = speed_info && speed_info->m_maximum == 175.0 && speed_info->m_minimum == 0.0 &&
			                  config.integer( speed ) == 84 && level_info && level_info->m_maximum == 1.0 &&
			                  std::fabs( config.decimal( level ) - 0.05f ) < 1e-6f &&
			                  settings::shown_page( *config.info( slow ) ) == settings::controls_page &&
			                  settings::shown_page( *level_info ) == settings::video_page;

			return rows;
		}

		// slow walk sets the three speeds while on and off the game's own, then gives the player's back.
		bool slow_walk_sets_speeds( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			const setting_id_t slow  = config.find( CvarRows::slow_walk_setting );
			const setting_id_t speed = config.find( CvarRows::slow_speed_setting );

			// before the game ran its config nothing is sent.
			const bool quiet = config.set_toggle( slow, true ) && game.m_game.m_log.empty( );

			// ready: the rows set what they hold; the game's values were the player's.
			cvars.set_ready( );
			const bool slowed = game.value( "cl_forwardspeed" ) == 84.0f && game.value( "cl_backspeed" ) == 84.0f &&
			                    game.value( "cl_sidespeed" ) == 84.0f && game.value( "mat_ambient_light_r" ) == 0.02f;

			// the speed follows its row; at the game's own speed nothing differs.
			const bool moved  = config.set_integer( speed, 60 ) && game.value( "cl_sidespeed" ) == 60.0f;
			const bool normal = config.set_integer( speed, 175 ) && game.value( "cl_forwardspeed" ) == 150.0f &&
			                    game.value( "cl_backspeed" ) == 160.0f && game.value( "cl_sidespeed" ) == 170.0f;
			const bool slowed2 = config.set_integer( speed, 84 ) && game.value( "cl_forwardspeed" ) == 84.0f;

			// off: the player's own values, not the game's stock ones.
			const bool off = config.set_toggle( slow, false ) && game.value( "cl_forwardspeed" ) == 150.0f &&
			                 game.value( "cl_backspeed" ) == 160.0f && game.value( "cl_sidespeed" ) == 170.0f;

			if( !( quiet && slowed && moved && normal && slowed2 && off ) )
				std::printf( "  quiet=%d slowed=%d moved=%d normal=%d slowed2=%d off=%d\n", quiet, slowed, moved,
				             normal, slowed2, off );

			return quiet && slowed && moved && normal && slowed2 && off;
		}

		// fullbright sets the three ambient lights and puts each back; a level start sets the rows' again.
		bool fullbright_and_level_start( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			const setting_id_t slow   = config.find( CvarRows::slow_walk_setting );
			const setting_id_t bright = config.find( CvarRows::fullbright_setting );
			const setting_id_t level  = config.find( CvarRows::brightness_setting );

			// fullbright sets the three ambient lights together, and puts each back.
			const bool lit = config.set_toggle( bright, true ) && game.value( "mat_ambient_light_r" ) == 0.05f &&
			                 game.value( "mat_ambient_light_g" ) == 0.05f &&
			                 game.value( "mat_ambient_light_b" ) == 0.05f;
			const bool dim  = config.set_decimal( level, 0.5f ) && game.value( "mat_ambient_light_b" ) == 0.5f;
			const bool dark = config.set_toggle( bright, false ) && game.value( "mat_ambient_light_r" ) == 0.02f &&
			                  game.value( "mat_ambient_light_g" ) == 0.03f &&
			                  game.value( "mat_ambient_light_b" ) == 0.04f;

			// the game's config may set them again; a level start sets the rows' own.
			config.set_toggle( slow, true );
			game.m_game.m_variables[ "cl_forwardspeed" ] = 175.0f;
			cvars.on_level_start( { } );
			const bool again = game.value( "cl_forwardspeed" ) == 84.0f;

			if( !( lit && dim && dark && again ) )
				std::printf( "  lit=%d dim=%d dark=%d again=%d\n", lit, dim, dark, again );

			return lit && dim && dark && again;
		}

		// the funnel's rule, and the cvar following it.
		bool funnel_follows_rule( CvarRows& cvars, cvar_game_t& game ) {
			const auto funnel = [ & ]( ) { return game.value( "sv_player_funnel_into_portals" ); };

			// the funnel is off in Practice mode and a challenge mode run only, and back on at once.
			const bool funnel_rule = funnel_now( 0, run_mode_t::practice, false ) == funnel_t::forced_off &&
			                         funnel_now( 0, run_mode_t::run, false ) == funnel_t::kept_on &&
			                         funnel_now( 0, run_mode_t::run, true ) == funnel_t::forced_off &&
			                         funnel_now( 1, run_mode_t::practice, false ) == funnel_t::untouched &&
			                         funnel_now( 1, run_mode_t::run, false ) == funnel_t::kept_on &&
			                         funnel_now( 1, run_mode_t::run, true ) == funnel_t::untouched;
			cvars.set_funnel( funnel_t::forced_off );
			const bool funnel_off_now = funnel( ) == 0.0f;
			cvars.set_funnel( funnel_t::kept_on );
			const bool funnel_on_again = funnel( ) == 1.0f;
			cvars.set_funnel( funnel_t::untouched );

			// a player who has it off has it on in a fullgame run, also when a level sets it again, and off after it.
			game.m_game.m_variables[ "sv_player_funnel_into_portals" ] = 0.0f;
			cvars.set_funnel( funnel_t::kept_on );
			bool own_value = funnel( ) == 1.0f;

			game.m_game.m_variables[ "sv_player_funnel_into_portals" ] = 0.0f;
			cvars.on_level_start( { } );
			own_value = own_value && funnel( ) == 1.0f;

			cvars.set_funnel( funnel_t::untouched );
			own_value = own_value && funnel( ) == 0.0f;

			game.m_game.m_variables[ "sv_player_funnel_into_portals" ] = 1.0f;

			if( !( funnel_rule && funnel_off_now && funnel_on_again && own_value ) )
				std::printf( "  funnel=%d/%d/%d/%d\n", funnel_rule, funnel_off_now, funnel_on_again, own_value );

			return funnel_rule && funnel_off_now && funnel_on_again && own_value;
		}

		// quitting gives every player's value back, so config.cfg keeps none.
		bool quit_restores_values( Config& config, CvarRows& cvars, cvar_game_t& game ) {
			config.set_toggle( config.find( CvarRows::fullbright_setting ), true );
			cvars.set_funnel( funnel_t::forced_off );
			cvars.restore( );
			const bool quit = game.value( "cl_forwardspeed" ) == 150.0f && game.value( "cl_sidespeed" ) == 170.0f &&
			                  game.value( "mat_ambient_light_g" ) == 0.03f &&
			                  game.value( "sv_player_funnel_into_portals" ) == 1.0f;

			return quit;
		}

		bool test_cvar_rows( ) {
			TempFolder  folder{ "cvar_rows" };
			Config      config;
			cvar_game_t game;
			CvarRows    cvars;

			// install the cvar rows.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) )
				return false;

			const bool rows   = cvar_rows_declared( config );
			const bool speeds = slow_walk_sets_speeds( config, cvars, game );
			const bool lights = fullbright_and_level_start( config, cvars, game );
			const bool funnel = funnel_follows_rule( cvars, game );
			const bool quit   = quit_restores_values( config, cvars, game );
			cvars.remove( );

			// say which part failed.
			if( !( rows && speeds && lights && funnel && quit ) )
				std::printf( "  rows=%d speeds=%d lights=%d funnel=%d quit=%d\n", rows, speeds, lights, funnel, quit );

			return rows && speeds && lights && funnel && quit;
		}

		// Slow walk is a key held on Keys & mouse, under Movement, bound as the row's hold. the old switch's keys
		// move there, aren't listed again as setting binds, and a switch left on goes off.
		bool test_slow_walk_key( ) {
			fake_game_t game                           = sample_game( );
			game.m_binds[ settings::key_named( "k" ) ] = "p2sr_setting_toggle slow_walk; +duck";
			game.m_binds[ settings::key_named( "z" ) ] = "+p2sr_hold slow_walk";
			const sources_t sources                    = game.sources( );
			const bool      moved                      = move_old_commands( sources ) == 1 &&
			                   game.m_binds[ settings::key_named( "k" ) ] == "+p2sr_hold slow_walk; +duck";

			// the Keys & mouse model.
			GameOptionsModel model( sources );
			model.refresh( );
			const std::size_t   walk  = model.find( "+p2sr_hold slow_walk" );
			const option_row_t* row   = row_of( model, "Slow walk" );
			const bool          shown = walk < GameOptionsModel::option_count( ) && row &&
			                   row->m_kind == static_cast< std::int32_t >( option_kind_t::key ) &&
			                   row->m_key_count == 2 && model.setting_bind_count( ) == 0 &&
			                   model.add_setting_bind( "+p2sr_hold slow_walk" ) == walk &&
			                   model.setting_bind_count( ) == 0;
			const bool captured = model.remove_key( walk, settings::key_named( "z" ) ) && model.begin_capture( walk ) &&
			                      model.capture_key( settings::key_named( "x" ) ) &&
			                      game.m_binds[ settings::key_named( "x" ) ] == "+p2sr_hold slow_walk";

			// a config for the key.
			TempFolder  folder{ "slow_walk_key" };
			Config      config;
			cvar_game_t cvar_game;
			CvarRows    cvars;
			const bool  loaded = config.load( folder.path( ) ) &&
			                    config.add( { CvarRows::slow_walk_setting, "client", "Movement", "Slow walk", "Old.",
			                                  setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } ) != invalid_setting &&
			                    config.set_toggle( config.find( CvarRows::slow_walk_setting ), true );
			const bool switched_off = loaded && cvars.install( config, cvar_game.sources( ) ) &&
			                          !config.toggle( config.find( CvarRows::slow_walk_setting ) );
			cvars.remove( );

			// every step held.
			const bool passed = moved && shown && captured && switched_off;
			if( !passed )
				std::printf( "  moved=%d shown=%d captured=%d switched_off=%d\n", moved, shown, captured,
				             switched_off );

			return passed;
		}

		run_mode_t mode_of( void* context ) {
			return *static_cast< run_mode_t* >( context );
		}

		// where the player is: gameplay_conditions_free decides what follows.
		void move_player( settings::FeatureSettings& rows, bool coop, bool challenge_mode, bool practice ) {
			const settings::play_t play{ true, coop, true, false, challenge_mode, practice };
			rows.set_context( settings::possible_conditions( play ), coop ? "mp_coop_doors" : "sp_a1_intro3",
			                  settings::gameplay_conditions_free( play ) );
		}

		// whether slow walk is applied.
		bool walking( cvar_game_t& game ) {
			return game.value( "cl_forwardspeed" ) == 84.0f;
		}

		// a place acts on the map loads that leave gameplay conditions free, and no others.
		bool places_act_on_free_loads( Config& config, settings::FeatureSettings& rows, CvarRows& cvars,
		                               cvar_game_t& game ) {
			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );
			const setting_id_t sp   = config.find( CvarRows::slow_speed_setting );

			// the row on, before it has a place.
			config.set_toggle( slow, true );
			rows.rows_added( );

			// on only in coop, as "Only in" had it.
			const bool limited = rows.add_only_in( slow, settings::only_in::coop ) &&
			                     rows.add_only_in( sp, settings::only_in::coop ) && rows.places( slow ).size( ) == 1;
			cvars.set_ready( );

			// at the menu no place holds; a coop map in Practice turns it on.
			const bool at_menu = !walking( game );
			move_player( rows, true, false, true );
			const bool start = at_menu && walking( game );

			// a fullgame load in a run, single player: the row stays as it was.
			move_player( rows, false, false, false );
			const bool fullgame_kept = walking( game ) && config.toggle( slow );

			// a challenge mode load, before the attempt: the place acts.
			move_player( rows, false, true, false );
			const bool cm_acts = !walking( game ) && !config.toggle( slow );

			// fullgame again in a run: the coop map doesn't turn it back on, nor does leaving.
			move_player( rows, true, false, false );
			const bool fullgame_coop = !walking( game );
			move_player( rows, false, false, false );
			const bool fullgame_sp = !walking( game );

			const bool passed = limited && start && fullgame_kept && cm_acts && fullgame_coop && fullgame_sp;
			if( !passed )
				std::printf( "  limited=%d start=%d fullgame_kept=%d cm_acts=%d coop=%d sp=%d\n", limited, start,
				             fullgame_kept, cm_acts, fullgame_coop, fullgame_sp );

			return passed;
		}

		// a key press always works, and Practice mode follows the places freely.
		bool holds_and_practice_act( settings::FeatureSettings& rows, cvar_game_t& game, setting_id_t slow ) {
			// a key press is fine: a hold turns it on, its release back.
			const bool pressed  = rows.hold( slow, settings::hold_t::on ) && walking( game );
			const bool released = rows.hold( slow, settings::hold_t::none ) && !walking( game );

			// Practice mode follows its places freely.
			move_player( rows, true, false, true );
			const bool practice_on = walking( game );
			move_player( rows, false, false, true );
			const bool practice_off = !walking( game );

			if( !( pressed && released && practice_on && practice_off ) )
				std::printf( "  pressed=%d released=%d practice=%d/%d\n", pressed, released, practice_on,
				             practice_off );

			return pressed && released && practice_on && practice_off;
		}

		// the funnel stays on in a fullgame run, and its row is locked there.
		bool funnel_stays_on_in_runs( Config& config, settings::FeatureSettings& rows, CvarRows& cvars,
		                              cvar_game_t& game, run_mode_t& mode ) {
			int funnel{ 1 };

			// the funnel is never off in a fullgame run: a place that turns the row off
			// still leaves the game's own, and Practice mode switches it off.
			funnel = 0;
			cvars.set_funnel( game_options::funnel_now( funnel, mode, false ) );
			const bool funnel_kept = game.value( "sv_player_funnel_into_portals" ) == 1.0f;
			mode                   = run_mode_t::practice;
			cvars.set_funnel( game_options::funnel_now( funnel, mode, false ) );
			const bool funnel_practice = game.value( "sv_player_funnel_into_portals" ) == 0.0f;
			mode                       = run_mode_t::run;
			cvars.set_funnel( game_options::funnel_now( funnel, mode, false ) );
			const bool funnel_run = game.value( "sv_player_funnel_into_portals" ) == 1.0f;

			// the funnel row is practice only in the feature table: locked in a run
			// without a run exception, and it says why.
			char       note[ 160 ]{ };
			const bool locked =
			    feature_info( game_options::PortalFunnel::which( ) ).m_run_status == run_status_t::practice_only &&
			    feature_info( game_options::PortalFunnel::which( ) ).m_default == 1 &&
			    rows.row_state( config.find( "feature_funnel_into_portals" ), note,
			                    sizeof( note ) );

			if( !( funnel_kept && funnel_practice && funnel_run && locked ) )
				std::printf( "  funnel=%d/%d/%d locked=%d\n", funnel_kept, funnel_practice, funnel_run, locked );

			return funnel_kept && funnel_practice && funnel_run && locked;
		}

		// slow walk is a held key with no row of its own, and its speed is set with nothing else on.
		bool slow_walk_is_a_held_key( Config& config, settings::FeatureSettings& rows ) {
			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );
			const setting_id_t sp   = config.find( CvarRows::slow_speed_setting );
			char               note[ 160 ]{ };

			rows.set_places( slow, { } );
			rows.set_places( sp, { } );
			config.set_toggle( slow, false );
			const bool dependent = !settings::SettingsModel::listed( *config.info( slow ) ) &&
			                       settings::SettingsModel::listed( *config.info( sp ) ) &&
			                       !rows.row_state( sp, note, sizeof( note ) );

			return dependent;
		}

		// in a run a row's place doesn't change slow walk on its own
		// at a map load, except in challenge mode before the attempt; a key press
		// always works. The funnel stays on in a run, whatever a place says.
		bool test_cvar_rows_conditions_in_runs( ) {
			TempFolder  folder{ "cvar_rows_conditions" };
			Config      config;
			cvar_game_t game;
			CvarRows    cvars;
			run_mode_t  mode = run_mode_t::run;

			// rows in a given mode.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context   = &mode;
			sources.m_apply     = apply_nothing;
			sources.m_available = always_available;
			sources.m_mode      = mode_of;
			settings::FeatureSettings rows;

			// install both.
			if( !config.load( folder.path( ) ) || !cvars.install( config, game.sources( ) ) ||
			    !rows.install( config, sources ) )
				return false;

			const setting_id_t slow = config.find( CvarRows::slow_walk_setting );

			// each subject in turn.
			const bool places = places_act_on_free_loads( config, rows, cvars, game );
			const bool holds  = holds_and_practice_act( rows, game, slow );
			const bool funnel = funnel_stays_on_in_runs( config, rows, cvars, game, mode );
			const bool held   = slow_walk_is_a_held_key( config, rows );

			// remove.
			cvars.remove( );
			rows.remove( );

			// say which part failed.
			if( !( places && holds && funnel && held ) )
				std::printf( "  places=%d holds=%d funnel=%d held=%d\n", places, holds, funnel, held );

			return places && holds && funnel && held;
		}

		// where a run is: its mode, and whether it is challenge mode.
		struct run_place_t {
			run_mode_t m_mode;
			bool       m_challenge_mode;
		};

		run_mode_t place_mode( void* context ) {
			return static_cast< run_place_t* >( context )->m_mode;
		}

		bool funnel_allowed_there( void* context, feature_t which ) {
			return which == game_options::PortalFunnel::which( ) &&
			       game_options::funnel_run_allowed( static_cast< run_place_t* >( context )->m_challenge_mode );
		}

		// the row is free in a challenge mode run only, and no other practice_only row is.
		bool funnel_row_unlocks( Config& config, settings::FeatureSettings& rows, run_place_t& place ) {
			// the funnel row.
			const setting_id_t funnel = config.find( "feature_funnel_into_portals" );

			// the row: free in a challenge mode run, locked with a note in a fullgame one.
			char       note[ 160 ]{ };
			const bool cm_free         = !rows.row_state( funnel, note, sizeof( note ) );
			place.m_challenge_mode     = false;
			const bool fullgame_locked = rows.row_state( funnel, note, sizeof( note ) ) &&
			                             std::strstr( note, "full game run keeps the funnel on" );

			// no other practice_only row gets the exception.
			place.m_challenge_mode   = true;
			const bool others_locked = rows.row_state( config.find( "feature_trigger_view" ), note, sizeof( note ) );

			if( !( cm_free && fullgame_locked && others_locked ) )
				std::printf( "  cm_free=%d fullgame_locked=%d others=%d\n", cm_free, fullgame_locked, others_locked );

			return cm_free && fullgame_locked && others_locked;
		}

		// the badge: the funnel off in a run is legal, as before.
		bool funnel_off_badge_legal( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };

			// every feature at its default and available,
			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				values[ index ]    = feature_rows( )[ index ].m_default;
				available[ index ] = true;
			}

			// and the funnel off.
			values[ static_cast< std::size_t >( game_options::PortalFunnel::which( ) ) ] = 0;

			const run_mode::badge_t badge = run_mode::make_badge( run_mode_t::run, values, available, false, false,
			                                                      run_mode::game_setup_t{ } );
			const bool              legal = badge.m_level == run_mode::badge_level_t::legal;

			return legal;
		}

		// the demo records it allowed in a challenge mode run, practice only elsewhere.
		bool funnel_demo_stamped( ) {
			char text[ 64 ]{ };
			demos::feature_text( text, sizeof( text ), game_options::PortalFunnel::which( ), { 0, true, false, true } );
			const bool stamp_cm = std::strcmp( text, "0 off allowed" ) == 0;
			demos::feature_text( text, sizeof( text ), game_options::PortalFunnel::which( ), { 0, true, false, false } );
			const bool stamp_fullgame = std::strcmp( text, "0 off practice_only" ) == 0;

			if( !( stamp_cm && stamp_fullgame ) )
				std::printf( "  stamp=%d/%d\n", stamp_cm, stamp_fullgame );

			return stamp_cm && stamp_fullgame;
		}

		// a challenge mode run may switch the funnel off, a fullgame run
		// keeps it on. The row unlocks only where Run mode allows it, the badge
		// stays legal, and the demo records the row as allowed there.
		bool test_funnel_in_challenge_mode_runs( ) {
			TempFolder  folder{ "funnel_cm_runs" };
			Config      config;
			run_place_t place{ run_mode_t::run, true };

			// rows by place.
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context     = &place;
			sources.m_apply       = apply_nothing;
			sources.m_available   = always_available;
			sources.m_mode        = place_mode;
			sources.m_run_allowed = funnel_allowed_there;

			// the rows.
			settings::FeatureSettings rows;

			// load and install.
			if( !config.load( folder.path( ) ) || !rows.install( config, sources ) )
				return false;

			const bool row   = funnel_row_unlocks( config, rows, place );
			const bool legal = funnel_off_badge_legal( );
			const bool stamp = funnel_demo_stamped( );
			rows.remove( );

			// say which part failed.
			if( !( row && legal && stamp ) )
				std::printf( "  row=%d legal=%d stamp=%d\n", row, legal, stamp );

			return row && legal && stamp;
		}

		// what a registry says under a name of its own.
		struct reported_registry_t {
			ConsoleCommandRegistry m_commands;

			void report( Report& report ) const {
				m_commands.report( report, "bridge" );
			}
		};

		// a demo has the flags that are really off, of the engine's part and of the fixes', while the values stay.
		bool test_access_reports( ) {
			constexpr int hidden_flags{ sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN };
			sdk::ConVar   fade  = fake_variable( load_screen_delay_cvars[ 0 ], 1.0f, hidden_flags | sdk::FCVAR_ARCHIVE );
			sdk::ConVar   speed = fake_variable( "cl_forwardspeed", 175.0f, sdk::FCVAR_CHEAT );
			sdk::ConVar   open  = fake_variable( "cl_viewmodelfov", 50.0f, sdk::FCVAR_ARCHIVE );

			sdk::ICvar* const engine  = fake_cvar_t::start( );
			fake_cvar_t::m_registered = { &fade, &speed, &open };

			Client                  client;
			const Fixes&            fixes   = client.get< Fixes >( );
			ConsoleCommandRegistry& loading = client.get< Fixes >( ).commands( );
			reported_registry_t     bridge;

			// no console yet, and then nothing changed.
			const bool unavailable = states_of( bridge )[ "bridge" ] == "unavailable";
			const bool connected   = bridge.m_commands.connect( engine ) && loading.connect( engine );
			const bool none        = states_of( bridge )[ "bridge" ] == "none" && states_of( fixes )[ "cvar_access_fixes" ] == "none";

			// the loading screen's first cvar is there and its second isn't: the first one's flags stay off.
			const bool partial = loading.remove_flags( load_screen_delay_cvars[ 0 ], hidden_flags ) &&
			                     !loading.remove_flags( load_screen_delay_cvars[ 1 ], hidden_flags );
			const bool loads = states_of( fixes )[ "cvar_access_fixes" ] == "changed ui_loadingscreen_fadein_time=18" &&
			                   states_of( bridge )[ "bridge" ] == "none";

			// only the flags it had count, and a variable that had none of them isn't named.
			bridge.m_commands.remove_flags( "cl_forwardspeed", sdk::FCVAR_CHEAT | hidden_flags );
			bridge.m_commands.remove_flags( "cl_viewmodelfov", sdk::FCVAR_DEVELOPMENTONLY );
			const bool engine_part = states_of( bridge )[ "bridge" ] == "changed cl_forwardspeed=16384";

			// whether the config saves a variable isn't access to it.
			fade.m_nFlags &= ~sdk::FCVAR_ARCHIVE;
			speed.m_nFlags |= sdk::FCVAR_ARCHIVE;
			const bool saving = states_of( fixes )[ "cvar_access_fixes" ] == "changed ui_loadingscreen_fadein_time=18" &&
			                    states_of( bridge )[ "bridge" ] == "changed cl_forwardspeed=16384";

			// one part puts its flags back, and the other's stay off.
			bridge.m_commands.disconnect( );
			const bool restored = states_of( bridge )[ "bridge" ] == "restored" && speed.m_nFlags == sdk::FCVAR_CHEAT &&
			                      states_of( fixes )[ "cvar_access_fixes" ] == "changed ui_loadingscreen_fadein_time=18";

			loading.disconnect( );
			const bool all = states_of( fixes )[ "cvar_access_fixes" ] == "restored" && fade.GetFloat( ) == 1.0f;

			return unavailable && connected && none && partial && loads && engine_part && saving && restored && all;
		}

		constexpr test_t tests[]{
		    { "cvar access reports", test_access_reports },
		    { "game options funnel in challenge mode runs", test_funnel_in_challenge_mode_runs },
		    { "game options remembered fov and fps cap", test_remembered_options },
		    { "game options motion blur stays", test_motion_blur_stays },
		    { "game options owned portal visibility and save screenshot", test_owned_options },
		    { "game options slow walk, fullbright and funnel cvars", test_cvar_rows },
		    { "game options slow walk is a held key on Keys & mouse", test_slow_walk_key },
		    { "game options places can't change gameplay rows in a run", test_cvar_rows_conditions_in_runs },
		};
	}

	const add_tests_t add{ tests };
}
