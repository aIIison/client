#include "bridge/debug_commands.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "console/test_commands.h"
#include "console_commands.h"
#include "coop/coop_spawn.h"
#include "events.h"
#include "fake_command.h"
#include "feature_table.h"
#include "hud/hud_status.h"
#include "hud_test_support.h"
#include "latency/frame_limiter.h"
#include "menus/screen_shared.h"
#include "modpacks/modpacks.h"
#include "practice/practice_rows.h"
#include "run/run_mode.h"
#include "run_mode_test_support.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"
#include "ui.h"
#include "update_check/semver.h"
#include "version.h"
#include "visuals/viewmodel_shadow.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <system_error>

namespace p2sr::tests {
	namespace {
		using run_mode::counting_reasons;
		using run_mode::game_setup_t;
		using run_mode::level_class;
		using run_mode::make_badge;
		using run_mode::parse_mode;
		using run_mode::reason_bit;
		using run_mode::reason_t;
		using run_mode::reason_text;
		using run_mode::require_practice;
		using run_mode::restart_offer_t;
		using run_mode::same_badge;
		using run_mode::setup_run_status;

		bool shows_legal( const badge_t& badge ) {
			return shows( badge, badge_level_t::legal, "Run is legal" );
		}

		// the game's own settings (sv_cheats, host_timescale, plugins) and what each makes of the badge.
		bool game_setting_badges( const feature_values_t& values ) {
			const feature_flags_t available = all_available( );
			const badge_t         plugins   = make_badge( run_mode_t::run, values, available, false, false,
			                                              { false, false, true, false } );
			const badge_t         cheats    = make_badge( run_mode_t::run, values, available, true, false,
			                                              { true, false, true, false } );
			const badge_t         timescale = make_badge( run_mode_t::run, values, available, false, false,
			                                              { false, true, false, false } );
			const badge_t         unknown   = make_badge( run_mode_t::run, values, available, false, false,
			                                              { false, false, false, true } );
			const badge_t         cheating  = make_badge( run_mode_t::practice, values, available, false, false,
			                                              { true, false, false, false } );

			// a plugin alone, and cheats with a plugin and a mod.
			if( !shows( plugins, badge_level_t::unverified, "Unverified plugins" ) ||
			    !shows_not_legal( cheats ) || !cheats.has( reason_t::cheats ) || !cheats.has( reason_t::plugins ) ||
			    !cheats.has( reason_t::mods ) )
				return false;

			// timescale, and settings that can't be read.
			if( !shows_not_legal( timescale ) || !timescale.has( reason_t::timescale ) ||
			    !shows( unknown, badge_level_t::unverified, "Run is unverified" ) ||
			    !unknown.has( reason_t::game_unknown ) )
				return false;

			return shows( cheating, badge_level_t::practice, "Practice" ) && cheating.has( reason_t::cheats );
		}

		// set back, but on earlier in the run: still not legal, with its own reason; on now, the live reason alone.
		bool earlier_setting_badges( const feature_values_t& values ) {
			const feature_flags_t available = all_available( );
			const badge_t         earlier   = make_badge( run_mode_t::run, values, available, false, false,
			                                              { false, false, false, false, { true, true } } );
			const badge_t         again     = make_badge( run_mode_t::run, values, available, false, false,
			                                              { true, false, false, false, { true, false } } );

			return shows_not_legal( earlier ) && earlier.has( reason_t::cheats_earlier ) &&
			       earlier.has( reason_t::timescale_earlier ) && !earlier.has( reason_t::cheats ) &&
			       counting_reasons( earlier.m_reasons ) == earlier.m_reasons && again.has( reason_t::cheats ) &&
			       !again.has( reason_t::cheats_earlier ) &&
			       std::strcmp( reason_text( reason_t::cheats_earlier ), "sv_cheats was on in this run" ) == 0;
		}

		// not legal for Practice earlier in the run and nothing else. it only shows: it isn't one of the reasons that
		// keep a run from being stored.
		bool shows_earlier_practice( const badge_t& badge ) {
			return shows_not_legal( badge ) &&
			       badge.m_reasons == reason_bit( reason_t::practice_earlier ) &&
			       counting_reasons( badge.m_reasons ) == 0;
		}

		// every badge text, and the reasons behind it.
		bool test_badge_texts( ) {
			const feature_flags_t available = all_available( );
			feature_values_t      values{ };
			const game_setup_t    clean{ };

			const badge_t legal = make_badge( run_mode_t::run, values, available, false, false, clean );
			const badge_t mods  = make_badge( run_mode_t::run, values, available, true, false, clean );

			// no row is pending approval, so nothing here says "fixes not verified".
			const badge_t practice = make_badge( run_mode_t::practice, values, available, true, false, clean );

			// legal, with mods and in practice.
			if( !shows_legal( legal ) || legal.m_reasons != 0 ||
			    !shows( mods, badge_level_t::unverified, "Unverified mods" ) ||
			    !mods.has( reason_t::mods ) || mods.has( reason_t::fixes ) ||
			    !shows( practice, badge_level_t::practice, "Practice" ) || !practice.has( reason_t::practice ) ||
			    !practice.has( reason_t::mods ) )
				return false;

			// no shadows on the portal gun is allowed.
			values[ static_cast< std::size_t >( ViewmodelShadow::which( ) ) ] = 1;

			if( !shows_legal( make_badge( run_mode_t::run, values, available, false, false, clean ) ) )
				return false;

			// the game's own settings, now and earlier in the run.
			values.fill( 0 );

			if( !game_setting_badges( values ) || !earlier_setting_badges( values ) )
				return false;

			// Practice earlier in the run.
			game_setup_t practised{ };
			practised.m_history.m_practice = true;

			if( !shows_earlier_practice( make_badge( run_mode_t::run, values, available, false, false, practised ) ) )
				return false;

			// the reasons' texts, and when two badges are the same.
			return std::strcmp( reason_text( reason_t::fixes ), "Unverified fixes on" ) == 0 &&
			       std::strcmp( reason_text( reason_t::mods ), "Unverified mods loaded" ) == 0 &&
			       same_badge( legal, make_badge( run_mode_t::run, values, available, false, false, clean ) ) &&
			       !same_badge( legal, mods );
		}

		// every practice_only row is off in run mode and on in practice, so none of them can make a run's badge say
		// practice.
		bool test_practice_rows( ) {
			const feature_flags_t available = all_available( );
			feature_values_t      values{ };
			std::size_t           rows{ };

			for( std::size_t index = 0; index < feature_count( ); ++index ) {
				if( feature_rows( )[ index ].m_run_status != run_status_t::practice_only )
					continue;

				// off in run mode, on in practice.
				const auto which = static_cast< feature_t >( index );

				if( feature_active( which, 1, true, run_mode_t::run ) ||
				    !feature_active( which, 1, true, run_mode_t::practice ) )
					return false;

				values[ index ] = 1;
				++rows;
			}

			// with all of them set, a run is still legal.
			return rows == 14 && strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed &&
			       shows( make_badge( run_mode_t::run, values, available, false, false, { } ), badge_level_t::legal,
			              "Run is legal" );
		}

		// modpacks count only by what is mounted: allowed ones leave the run legal; one Run mode doesn't allow makes it
		// unverified with its own reason, and the run still counts.
		bool test_modpacks_badge( ) {
			const feature_flags_t available = all_available( );
			const game_setup_t    clean{ };
			feature_values_t      values{ };
			const auto            modpacks_row = static_cast< std::size_t >( modpacks::Modpacks::which( ) );

			// the row on, nothing mounted: legal, in the badge and the run status.
			values[ modpacks_row ] = 1;
			const badge_t idle     = make_badge( run_mode_t::run, values, available, false, false, clean );

			if( !shows( idle, badge_level_t::legal, "Run is legal" ) || idle.m_reasons != 0 ||
			    setup_run_status( run_mode_t::run, values, available ) != run_status_t::allowed )
				return false;

			// one Run mode doesn't allow mounted: unverified, not the fixes' reason, the same while the row is off and
			// waits to take it out. the run status follows the rows only.
			const badge_t mounted  = make_badge( run_mode_t::run, values, available, false, true, clean );
			values[ modpacks_row ] = 0;
			const badge_t leaving  = make_badge( run_mode_t::run, values, available, false, true, clean );

			if( !shows( mounted, badge_level_t::unverified, "Unverified modpack" ) ||
			    !mounted.has( reason_t::modpacks ) || mounted.has( reason_t::fixes ) ||
			    !same_badge( mounted, leaving ) ||
			    setup_run_status( run_mode_t::run, values, available ) != run_status_t::allowed ||
			    std::strcmp(
			        reason_text( reason_t::modpacks ),
			        "Unverified modpack loaded: it changes files outside the allowed textures and isn't approved" ) !=
			        0 ||
			    counting_reasons( mounted.m_reasons ) != 0 )
				return false;

			// with a native mod: both reasons; only the mod stops an attempt counting.
			const badge_t both = make_badge( run_mode_t::run, values, available, true, true, clean );

			if( !shows( both, badge_level_t::unverified, "Run is unverified" ) || !both.has( reason_t::mods ) ||
			    !both.has( reason_t::modpacks ) ||
			    counting_reasons( both.m_reasons ) != reason_bit( reason_t::mods ) )
				return false;

			// with cheats on the run is not legal whatever the modpack.
			game_setup_t cheating{ };
			cheating.m_cheats = true;

			if( !shows( make_badge( run_mode_t::run, values, available, false, true, cheating ),
			            badge_level_t::not_legal, "Run isn't legal" ) )
				return false;

			// practice stays practice; a practice_only row still wins there.
			values[ static_cast< std::size_t >( practice::Noclip::which( ) ) ] = 1;

			return shows( make_badge( run_mode_t::practice, values, available, false, true, clean ),
			              badge_level_t::practice, "Practice" ) &&
			       setup_run_status( run_mode_t::practice, values, available ) == run_status_t::practice_only;
		}

		bool test_mode_parsing( ) {
			// the two names parse; anything else leaves the mode.
			run_mode_t mode     = run_mode_t::run;
			const bool practice = parse_mode( "practice", mode ) && mode == run_mode_t::practice;
			const bool run      = parse_mode( "run", mode ) && mode == run_mode_t::run;

			return practice && run && !parse_mode( "Practice", mode ) && !parse_mode( "", mode ) &&
			       !parse_mode( nullptr, mode ) && mode == run_mode_t::run &&
			       !require_practice( run_mode_t::run, "noclip" ) && require_practice( run_mode_t::practice, "noclip" );
		}

		// the settings are read on a check: nothing goes out until one changes, and each change shows once.
		bool settings_show_once( run_rig_t& rig, sdk::ConVar& cheats, sdk::ConVar& timescale ) {
			const std::size_t before = rig.m_badges;
			rig.frames( 10 * RunMode::check_interval_frames );

			if( rig.m_badges != before )
				return false;

			// sv_cheats 1 shows within one check, once.
			cheats.m_nValue = 1;
			rig.frames( RunMode::check_interval_frames );

			if( rig.m_badges != before + 1 || !shows_not_legal( rig.m_run_mode.badge( ) ) )
				return false;

			rig.frames( 5 * RunMode::check_interval_frames );

			if( rig.m_badges != before + 1 )
				return false;

			// host_timescale 0.5, then back to 1.
			cheats.m_nValue    = 0;
			timescale.m_fValue = 0.5f;
			rig.frames( RunMode::check_interval_frames );

			if( !rig.m_run_mode.badge( ).has( reason_t::timescale ) || rig.m_run_mode.badge( ).has( reason_t::cheats ) )
				return false;

			timescale.m_fValue = 1.0f;
			rig.frames( RunMode::check_interval_frames );

			return shows_legal( rig.m_run_mode.badge( ) );
		}

		// a modpack Run mode doesn't allow mounted and taken out again: one badge each way, and p2sr_status names it.
		bool modpack_shows_once( run_rig_t& rig ) {
			const std::size_t unmounted = rig.m_badges;
			rig.m_run_mode.set_unapproved_modpack( "textures" );
			rig.m_run_mode.set_unapproved_modpack( "textures" );

			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );

			if( rig.m_badges != unmounted + 1 ||
			    !shows( rig.m_run_mode.badge( ), badge_level_t::unverified, "Unverified modpack" ) ||
			    status.find( "isn't approved: textures" ) == std::string::npos )
				return false;

			rig.m_run_mode.set_unapproved_modpack( { } );

			return rig.m_badges == unmounted + 2 && shows_legal( rig.m_run_mode.badge( ) );
		}

		// unverified for the content mod alone, which doesn't keep the run from counting.
		bool marked_by_content( const badge_t& badge ) {
			return badge.m_reasons == reason_bit( reason_t::content_mods ) &&
			       counting_reasons( badge.m_reasons ) == 0 &&
			       shows( badge, badge_level_t::unverified, "Unverified mods" );
		}

		// a content mod that isn't approved marks the run, also after a switch from Practice, where the mod was loaded
		// all along.
		bool content_mod_shows( run_rig_t& rig ) {
			bool content = true;
			rig.m_run_mode.set_mods_source( nullptr, read_flag, &content );

			const std::size_t before = rig.m_badges;
			const bool        direct = marked_by_content( rig.m_run_mode.badge( ) );
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );

			return direct && marked_by_content( rig.m_run_mode.badge( ) ) && rig.m_badges == before + 2;
		}

		// what the frame path costs with nothing changing, in nanoseconds a frame.
		double frame_cost( run_rig_t& rig ) {
			constexpr std::uint32_t frames = 200000;
			const auto              begin  = std::chrono::steady_clock::now( );
			rig.frames( frames );

			const double nanoseconds =
			    std::chrono::duration< double, std::nano >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  run mode frame: %.1f ns per frame (event dispatch included)\n", nanoseconds );

			return nanoseconds;
		}

		// the badge goes out only when it changes, and sv_cheats and host_timescale are read on a low-rate check, never
		// formatted.
		bool test_badge_changes( ) {
			run_rig_t rig;

			if( !rig.install( ) || rig.m_badges != 1 || !shows_legal( rig.m_run_mode.badge( ) ) )
				return false;

			// the same setup again hands nothing out.
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );

			if( rig.m_badges != 1 )
				return false;

			// a native mod, then a content mod that isn't approved.
			bool mods = true;
			rig.m_run_mode.set_mods_source( read_flag, nullptr, &mods );

			if( rig.m_badges != 2 || !rig.m_run_mode.badge( ).has( reason_t::mods ) )
				return false;

			if( !content_mod_shows( rig ) )
				return false;

			const std::size_t unloaded = rig.m_badges;
			rig.m_run_mode.set_mods_source( nullptr, nullptr, nullptr );

			if( rig.m_badges != unloaded + 1 || !shows_legal( rig.m_run_mode.badge( ) ) )
				return false;

			// the game's settings.
			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );

			if( !settings_show_once( rig, cheats, timescale ) )
				return false;

			// a plugin.
			rig.m_run_mode.set_plugins( true );

			if( !shows( rig.m_run_mode.badge( ), badge_level_t::unverified, "Unverified plugins" ) )
				return false;

			rig.m_run_mode.set_plugins( false );

			if( !modpack_shows_once( rig ) )
				return false;

			// settings that can't be read.
			rig.m_run_mode.watch( nullptr, &timescale );

			if( !rig.m_run_mode.badge( ).has( reason_t::game_unknown ) )
				return false;

			rig.m_run_mode.watch( &cheats, &timescale );

			// nothing changing sends nothing, and is cheap.
			const std::size_t idle        = rig.m_badges;
			const double      nanoseconds = frame_cost( rig );

			return rig.m_badges == idle && nanoseconds < 1000.0;
		}

		// stands in for the run's category: whether it allows sv_cheats, and how often it was asked.
		struct allow_t {
			bool          m_allowed{ true };
			std::uint32_t m_asked{ };
		};

		bool cheats_allowed( void* context ) {
			auto& self = *static_cast< allow_t* >( context );
			++self.m_asked;

			return self.m_allowed;
		}

		// while the run's category allows sv_cheats (Solo Co-op), it doesn't count against the badge; asked only while
		// sv_cheats is on.
		bool test_cheats_allowed( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "1", 1.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			cheats.m_nValue       = 1;

			// allowed: legal.
			allow_t allow;
			rig.m_run_mode.set_cheats_source( cheats_allowed, &allow );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.frames( RunMode::check_interval_frames );
			const bool solo = shows_legal( rig.m_run_mode.badge( ) ) && allow.m_asked > 0;

			// out of the Solo Co-op run, the same sv_cheats isn't legal.
			allow.m_allowed = false;
			rig.frames( RunMode::check_interval_frames );
			const bool other = shows_not_legal( rig.m_run_mode.badge( ) );

			// sv_cheats off: never asked.
			cheats.m_nValue = 0;
			rig.frames( RunMode::check_interval_frames );
			const std::uint32_t asked = allow.m_asked;
			rig.frames( 10 * RunMode::check_interval_frames );

			return solo && other && allow.m_asked == asked && shows_legal( rig.m_run_mode.badge( ) );
		}

		// Practice for a moment, then Run again.
		void visit_practice( run_rig_t& rig ) {
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			rig.frames( 2 );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			rig.frames( 2 );
		}

		// a setting on for one frame, then back as it was.
		void blink( run_rig_t& rig, sdk::ConVar& variable ) {
			const sdk::ConVar before = variable;
			variable.m_nValue        = before.m_nValue == 0 ? 1 : 0;
			variable.m_fValue        = before.m_fValue == 1.0f ? 0.5f : 1.0f;
			rig.frames( 1 );
			variable = before;
			rig.frames( 3 );
		}

		// set on and back in an attempt it is remembered until the reset; outside one it is not.
		bool attempt_remembers( run_rig_t& rig, sdk::ConVar& cheats ) {
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// no attempt going: nothing to remember.
			blink( rig, cheats );
			const bool live = shows_legal( badge );

			// on and off in an attempt; a reset forgets it.
			rig.m_events.dispatch( cm_start );
			blink( rig, cheats );
			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );
			const bool remembered = shows_not_legal( badge ) && badge.has( reason_t::cheats_earlier ) &&
			                        !badge.has( reason_t::cheats ) && counting_reasons( badge.m_reasons ) != 0 &&
			                        status.find( "sv_cheats was on in this run" ) != std::string::npos;
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const bool reset = shows_legal( badge );

			if( !( live && remembered && reset ) )
				std::printf( "  live=%d remembered=%d reset=%d\n", live, remembered, reset );

			return live && remembered && reset;
		}

		// a finish keeps it; the next start and a map loaded after a finish forget it.
		bool finish_keeps_it( run_rig_t& rig, sdk::ConVar& cheats, sdk::ConVar& timescale ) {
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// a finish keeps it, as the finish panel says; the next start forgets it.
			rig.m_events.dispatch( cm_start );
			blink( rig, timescale );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, default_interval_per_tick, 100.0 / 60.0 } );
			const bool finished = shows_not_legal( badge ) && badge.has( reason_t::timescale_earlier );
			rig.m_events.dispatch( cm_start );
			const bool started = shows_legal( badge );

			// a map loaded after a finish forgets it.
			blink( rig, cheats );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, default_interval_per_tick, 100.0 / 60.0 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro4" } );
			const bool loaded = shows_legal( badge );

			if( !( finished && started && loaded ) )
				std::printf( "  finished=%d started=%d loaded=%d\n", finished, started, loaded );

			return finished && started && loaded;
		}

		// a fullgame run keeps it across its loads, not from a loading screen. a mode switch forgets it, and Practice is
		// what the run had from then on.
		bool fullgame_keeps_it( run_rig_t& rig, sdk::ConVar& cheats ) {
			const badge_t& badge         = rig.m_run_mode.badge( );
			rig.m_state.m_challenge_mode = false;
			rig.frames( 1 );

			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			rig.m_state.m_loading = true;
			blink( rig, cheats );
			const bool loading    = shows_legal( badge );
			rig.m_state.m_loading = false;
			blink( rig, cheats );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			const bool across = shows_not_legal( badge ) && badge.has( reason_t::cheats_earlier );

			// a mode switch.
			visit_practice( rig );
			const bool switched = shows_earlier_practice( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );
			const bool reset = shows_legal( badge );

			if( !( loading && across && switched && reset ) )
				std::printf( "  loading=%d across=%d switched=%d reset=%d\n", loading, across, switched, reset );

			return loading && across && switched && reset;
		}

		// sv_cheats or host_timescale on at any point of an attempt or a run keep the badge not legal after they are
		// set back, until the attempt resets or starts again, a map loads outside a run, or the mode switches. outside
		// a run, and on a loading screen, the badge is live.
		bool test_badge_remembers( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.m_state.m_challenge_mode = true;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );

			// each step goes on from the one before.
			return attempt_remembers( rig, cheats ) && finish_keeps_it( rig, cheats, timescale ) &&
			       fullgame_keeps_it( rig, cheats );
		}

		// Practice's sv_cheats goes off a frame after the switch to Run, so the attempt going on is marked; the
		// restart's new attempt isn't, even with a fullgame run going.
		bool test_restart_forgets( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.m_state.m_challenge_mode = true;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			rig.m_events.dispatch( cm_start );

			// sv_cheats goes on in Practice and off just after the switch to Run.
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			cheats.m_nValue = 1;
			rig.frames( 3 );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			rig.frames( 1 );
			cheats.m_nValue = 0;
			rig.frames( 3 );
			const bool marked = badge.has( reason_t::cheats_earlier ) && !badge.has( reason_t::cheats );

			// the reset drops it, and the new attempt starts without it.
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const bool reset = shows_legal( badge );
			rig.m_events.dispatch( cm_start );

			return marked && reset && shows_legal( badge );
		}

		// a Solo Co-op run keeps sv_cheats on: its run remembers nothing, even when the allowance can't be told for a
		// moment on a loading screen.
		bool test_solo_coop_not_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "1", 1.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			bool        allowed   = true;
			rig.m_run_mode.set_cheats_source( read_flag, &allowed );
			rig.m_run_mode.watch( &cheats, &timescale );

			// a Solo Co-op run starts, with sv_cheats on.
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "mp_coop_doors" );
			rig.m_events.dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, "mp_coop_start", "fullgame:coop_solo", 0 } );
			rig.frames( 3 );
			const bool solo = shows_legal( rig.m_run_mode.badge( ) );

			// between maps the map is gone, so the run isn't Solo Co-op's for a moment.
			allowed                = false;
			rig.m_state.m_map[ 0 ] = '\0';
			rig.m_state.m_loading  = true;
			rig.frames( 2 );
			allowed               = true;
			rig.m_state.m_loading = false;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "mp_coop_race_2" );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			rig.frames( 3 );
			const bool loads = shows_legal( rig.m_run_mode.badge( ) );

			// cheats off: nothing was remembered.
			cheats.m_nValue = 0;
			rig.frames( 3 );

			return solo && loads && shows_legal( rig.m_run_mode.badge( ) );
		}

		// a map comes in, in challenge mode or not; without a name the game goes to its main menu.
		void go_to( run_rig_t& rig, const char* map, bool challenge ) {
			// a load turns challenge mode off until the level starts.
			rig.m_state.m_map[ 0 ]       = '\0';
			rig.m_state.m_loading        = map[ 0 ] != '\0';
			rig.m_state.m_challenge_mode = false;
			rig.frames( 2 );

			if( !map[ 0 ] )
				return;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", map );
			rig.m_events.dispatch( map_loaded_event_t{ map } );
			rig.m_state.m_loading        = false;
			rig.m_state.m_challenge_mode = challenge;
			rig.frames( 2 );
		}

		// a Solo Co-op run, legal with its sv_cheats on, isn't any more after Practice: not on the next map either, until
		// it resets.
		bool solo_run_keeps_practice( run_rig_t& rig ) {
			const badge_t& badge = rig.m_run_mode.badge( );

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "mp_coop_doors" );
			rig.m_events.dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, "mp_coop_doors", "fullgame:solo_c1", 0 } );
			rig.frames( 3 );
			const bool before = shows_legal( badge );

			visit_practice( rig );
			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );
			const bool after = shows_earlier_practice( badge ) &&
			                   status.find( "Practice was on during this run" ) != std::string::npos;

			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			rig.frames( 3 );
			const bool across = shows_earlier_practice( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );
			const bool reset = shows_legal( badge );

			if( !( before && after && across && reset ) )
				std::printf( "  before=%d after=%d across=%d reset=%d\n", before, after, across, reset );

			return before && after && across && reset;
		}

		// a full game run that went through Practice at the main menu keeps it too, up to its finish; the next run
		// starts legal.
		bool menu_visit_is_kept( run_rig_t& rig ) {
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t start{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 };

			rig.m_events.dispatch( start );
			rig.m_state.m_map[ 0 ] = '\0';
			visit_practice( rig );
			const bool menu = shows_earlier_practice( badge );

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.frames( 3 );
			const bool map = shows_earlier_practice( badge );

			rig.m_events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 100, default_interval_per_tick, 100.0 / 60.0 } );
			const bool finished = shows_earlier_practice( badge );
			rig.m_events.dispatch( start );
			const bool next = shows_legal( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );

			if( !( menu && map && finished && next ) )
				std::printf( "  menu=%d map=%d finished=%d next=%d\n", menu, map, finished, next );

			return menu && map && finished && next;
		}

		// a run or an attempt that Practice was on in stays not legal after the switch back, until it is over. with none
		// going, the switch leaves nothing.
		bool test_practice_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			// Solo Co-op's sv_cheats, allowed all along.
			sdk::ConVar cheats    = variable( "sv_cheats", "1", 1.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			bool        allowed   = true;
			rig.m_run_mode.set_cheats_source( read_flag, &allowed );
			rig.m_run_mode.watch( &cheats, &timescale );

			visit_practice( rig );
			const badge_t& badge   = rig.m_run_mode.badge( );
			const bool     nothing = shows_legal( badge );

			// the runs, then a challenge mode attempt.
			const bool runs = solo_run_keeps_practice( rig ) && menu_visit_is_kept( rig );
			go_to( rig, "sp_a1_intro3", true );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			visit_practice( rig );
			const bool attempt = shows_earlier_practice( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );

			return nothing && runs && attempt && shows_legal( badge );
		}

		// a challenge mode attempt and a full game run left open each keep their own: in a challenge mode map the badge is
		// about the attempt, anywhere else about the run.
		bool test_practice_of_each( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t run{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 };
			const timer_start_event_t attempt{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// a run goes through Practice at the main menu. a chamber's attempt had none of it, already before it starts.
			go_to( rig, "sp_a1_intro1", false );
			rig.m_events.dispatch( run );
			go_to( rig, "", false );
			visit_practice( rig );
			const bool menu = shows_earlier_practice( badge );
			go_to( rig, "sp_a1_intro3", true );
			const bool chamber = shows_legal( badge );

			// Practice in the attempt goes with its restart, and the restart's load changes nothing.
			rig.m_events.dispatch( attempt );
			visit_practice( rig );
			const bool practised = shows_earlier_practice( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const std::size_t badges = rig.m_badges;
			go_to( rig, "sp_a1_intro3", true );
			const bool restarted = shows_legal( badge ) && rig.m_badges == badges;

			// a finished attempt keeps it until the next chamber.
			rig.m_events.dispatch( attempt );
			visit_practice( rig );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, default_interval_per_tick, 100.0 / 60.0 } );
			const bool finished = shows_earlier_practice( badge );
			go_to( rig, "sp_a1_intro4", true );
			const bool next = shows_legal( badge );

			// out of the chambers the run still had it, until it is over.
			rig.m_events.dispatch( attempt );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			go_to( rig, "", false );
			const bool left = shows_earlier_practice( badge );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );
			const bool over = shows_legal( badge );

			if( !( menu && chamber && practised && restarted && finished && next && left && over ) )
				std::printf( "  menu=%d chamber=%d practised=%d restarted=%d finished=%d next=%d left=%d over=%d\n", menu,
				             chamber, practised, restarted, finished, next, left, over );

			return menu && chamber && practised && restarted && finished && next && left && over;
		}

		std::uint32_t attempt_reasons( void* context ) {
			return static_cast< const RunMode* >( context )->not_counting( timer_kind_t::challenge_mode );
		}

		// the cm timer asks run mode: an attempt with sv_cheats on and off again isn't stored, and the next attempt,
		// started straight after the finish, isn't marked by what the last one had.
		bool test_timer_reads_memory( ) {
			const TempFolder temp{ "run_mode_timer" };
			run_rig_t        rig;
			Store            store;
			timer::Timer     timer;

			if( !rig.install( ) || !store.open( temp.path( ) ) )
				return false;

			timer::timer_sources_t sources{ &rig.m_events, &store, nullptr };
			sources.m_not_legal = attempt_reasons;
			sources.m_context   = &rig.m_run_mode;

			if( !timer.install( sources ) )
				return false;

			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.m_state.m_interval_per_tick = default_interval_per_tick;
			rig.m_state.m_challenge_mode    = true;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );

			// an attempt with sv_cheats on for a moment.
			rig.m_events.dispatch( cm_timer_start_event_t{ 100 } );
			cheats.m_nValue = 1;
			rig.frames( 1 );
			cheats.m_nValue = 0;
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 300, 200, true } );
			const bool cheated = timer.state( ) == timer::timer_state_t::finished && !timer.counts( ) &&
			                     !timer.saved( ) && shows_not_legal( rig.m_run_mode.badge( ) );

			// a clean one right after.
			rig.m_events.dispatch( cm_timer_start_event_t{ 400 } );
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 200, true } );
			const bool clean = timer.counts( ) && timer.saved( ) && shows_legal( rig.m_run_mode.badge( ) );
			timer.remove( );
			store.close( );

			return cheated && clean;
		}

		// p2sr_mode switches and prints the mode and the badge; anything else prints the usage.
		bool test_mode_command( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			// switch to practice, ask, two wrong forms, and back.
			std::string practice;
			rig.m_run_mode.mode_command( 2, "practice", &append_line, &practice );
			std::string current;
			rig.m_run_mode.mode_command( 1, "", &append_line, &current );
			std::string wrong;
			rig.m_run_mode.mode_command( 2, "walk", &append_line, &wrong );
			std::string extra;
			rig.m_run_mode.mode_command( 3, "run", &append_line, &extra );
			const bool  stayed = rig.m_run_mode.badge( ).m_level == badge_level_t::practice;
			std::string run;
			rig.m_run_mode.mode_command( 2, "run", &append_line, &run );

			const char* usage = "[p2sr] usage: p2sr_mode run|practice\n";

			return practice.find( "[p2sr] practice mode\n[p2sr]   badge: Practice\n[p2sr]     - Practice mode" ) == 0 &&
			       current == practice && wrong == usage && extra == usage && stayed &&
			       run == "[p2sr] run mode\n[p2sr]   badge: Run is legal\n";
		}

		// what the HUD chip pushes for a badge.
		std::uint64_t badge_pushes( hud_world_t& world, const char* text, badge_level_t level ) {
			auto&               status = world.get< hud::StatusElement >( );
			const std::uint64_t before = status.pushes( );

			status.set_badge( text, level );
			world.frame( );

			return status.pushes( ) - before;
		}

		// the HUD chip pushes the badge only when it changes.
		bool test_hud_badge( ) {
			hud_world_t world;

			if( !world.start( ) )
				return false;

			auto& status             = world.get< hud::StatusElement >( );
			world.m_state.m_map[ 0 ] = 'x';

			// the same badge twice pushes its text and level once.
			const bool once = badge_pushes( world, "Run is legal", badge_level_t::legal ) > 0 &&
			                  badge_pushes( world, "Run is legal", badge_level_t::legal ) == 0 &&
			                  std::strcmp( status.text( ), "Run is legal" ) == 0;

			// another one pushes again.
			const bool changed = badge_pushes( world, "Practice", badge_level_t::practice ) == 2 &&
			                     std::strcmp( status.text( ), "Practice" ) == 0;

			// every level reaches the chip as the class every badge takes.
			bool levels = true;

			for( const badge_level_t level : { badge_level_t::legal, badge_level_t::unverified,
			                                   badge_level_t::not_legal, badge_level_t::practice } ) {
				badge_pushes( world, "Run", level );
				levels = levels && std::strcmp( status.level( ), level_class( level ) ) == 0;
			}

			return once && changed && levels;
		}

		// a screen's run badge carries its level's class for the template (theme/run_badge.rml), and says it changed
		// only when the text or the level did.
		bool test_screen_badge( ) {
			// each level's class.
			const bool classes = std::strcmp( level_class( badge_level_t::legal ), "legal" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::unverified ), "unverified" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::not_legal ), "not-legal" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::practice ), "practice" ) == 0;

			// the same, another level, another text, and no text.
			screen_badge_t badge;
			const bool     first = badge.set( { badge_level_t::legal, "Run is legal", 0, 0, 0 } ) &&
			                   std::strcmp( badge.m_level, "legal" ) == 0;
			const bool same  = !badge.set( { badge_level_t::legal, "Run is legal", 0, 0, 0 } );
			const bool level = badge.set( { badge_level_t::unverified, "Run is legal", 0, 0, 0 } ) &&
			                   std::strcmp( badge.m_level, "unverified" ) == 0;
			const bool text = badge.set( { badge_level_t::unverified, "Run is unverified", 0, 0, 0 } ) &&
			                  std::strcmp( badge.m_text, "Run is unverified" ) == 0;
			const bool no_text = !badge.set( { badge_level_t::not_legal, nullptr, 0, 0, 0 } ) &&
			                     std::strcmp( badge.m_level, "unverified" ) == 0;

			return classes && first && same && level && text && no_text;
		}

		// test mode is not legal for the whole session, and says so.
		bool test_test_mode( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_run_mode.set_test_mode( true );
			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );
			const bool tested = rig.m_run_mode.test_mode( ) &&
			                    shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run isn't legal" ) &&
			                    status.find( "Test mode: started with -p2sr_test" ) != std::string::npos;

			// a new attempt doesn't clear it.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 0 } );

			return tested && rig.m_run_mode.badge( ).has( reason_t::test_mode );
		}

		// a development build is never legal in Run mode and says why; a release build and practice mode are unchanged.
		bool test_development_build( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			available.fill( true );
			game_setup_t release{ };
			game_setup_t development{ };
			development.m_development_build = true;

			// the badges, then the same through the run mode.
			const badge_t on_release  = make_badge( run_mode_t::run, values, available, false, false, release );
			const badge_t on_dev      = make_badge( run_mode_t::run, values, available, false, false, development );
			const badge_t in_practice = make_badge( run_mode_t::practice, values, available, false, false,
			                                        development );
			const bool    pure        = shows( on_release, badge_level_t::legal, "Run is legal" ) &&
			                  !on_release.has( reason_t::development_build ) &&
			                  shows( on_dev, badge_level_t::not_legal, "Run isn't legal" ) &&
			                  on_dev.has( reason_t::development_build ) &&
			                  in_practice.m_level == badge_level_t::practice;

			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_run_mode.set_development_build( true );
			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );

			return pure && shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run isn't legal" ) &&
			       status.find( "Development build" ) != std::string::npos;
		}

		// a session with instant savestates is never legal, in the counting reasons (nothing saved or uploaded), and
		// the badge offers the restart that drops them; one without them offers the restart that adds them, wherever
		// the client can restart.
		bool test_instant_savestates( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			available.fill( true );
			game_setup_t hooked{ };
			hooked.m_instant_savestates = true;
			hooked.m_restart_possible   = true;
			game_setup_t without{ };
			without.m_restart_possible = true;
			game_setup_t cannot{ };
			cannot.m_instant_savestates = true;

			// with them, without them, and where the client can't restart.
			const badge_t on      = make_badge( run_mode_t::run, values, available, false, false, hooked );
			const badge_t next    = make_badge( run_mode_t::practice, values, available, false, false, without );
			const badge_t neither = make_badge( run_mode_t::run, values, available, false, false, game_setup_t{ } );
			const badge_t no_way  = make_badge( run_mode_t::practice, values, available, false, false, cannot );
			const bool    badges =
			    shows( on, badge_level_t::not_legal, "Run isn't legal" ) &&
			    on.has( reason_t::instant_savestates ) && counting_reasons( on.m_reasons ) == on.m_reasons &&
			    on.m_restart == restart_offer_t::for_runs && next.m_restart == restart_offer_t::with_instant &&
			    !next.has( reason_t::instant_savestates ) && neither.m_restart == restart_offer_t::none &&
			    no_way.m_restart == restart_offer_t::none && no_way.has( reason_t::instant_savestates ) &&
			    !same_badge( on, make_badge( run_mode_t::run, values, available, false, false, cannot ) );

			// the screens' badge carries the offer to their restart button.
			screen_badge_t screen;
			const bool     offered = screen.set( on ) && screen.m_restart == 1 && screen.set( next ) &&
			                     screen.m_restart == 2 && !screen.set( next );

			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_run_mode.set_instant_savestates( true, true );
			std::string status;
			rig.m_run_mode.print_status( &append_line, &status );

			return badges && offered &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run isn't legal" ) &&
			       status.find( "Instant savestates" ) != std::string::npos &&
			       std::strlen( reason_text( reason_t::instant_savestates ) ) > 0;
		}

		// a default start has none of instant savestates' hooks, and p2sr_status says so; they are no setting.
		bool test_instant_default( ) {
			const TempFolder temp{ "run_mode_instant" };
			Client           client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			std::string status;
			client.print_status( &append_line, &status );

			return status.find( "[p2sr]   instant savestates: off this start" ) != std::string::npos &&
			       status.find( "none of their hooks is installed" ) != std::string::npos &&
			       status.find( reason_text( reason_t::instant_savestates ) ) == std::string::npos &&
			       client.config( ).find( "instant_savestates" ) == invalid_setting;
		}

		// a development command in Run mode prints its line, does nothing and marks the attempt; in practice it acts.
		// one left on from practice marks Run mode as it begins.
		bool test_development_refused( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			// refused in Run mode, in a chamber.
			rig.m_state.m_challenge_mode = true;
			rig.frames( 1 );
			std::string printed;
			const bool  refused = !rig.m_run_mode.allow_development( "p2sr_debug_draw", &append_line, &printed ) &&
			                     printed == "[p2sr] p2sr_debug_draw is a development command and is off in run mode; "
			                                "switch with Run / Practice in the pause menu\n" &&
			                     shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run isn't legal" ) &&
			                     rig.m_run_mode.badge( ).has( reason_t::development ) &&
			                     rig.m_run_mode.badge( ).m_reasons ==
			                         reason_bit( reason_t::development );

			// the next attempt starts afresh.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool fresh = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run is legal" );

			// practice: it acts, nothing printed.
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			printed.clear( );
			const bool acts = rig.m_run_mode.allow_development( "p2sr_debug_draw", &append_line, &printed ) &&
			                  printed.empty( );

			// still on as Run mode begins, and through a new attempt, until off.
			bool on = true;
			rig.m_run_mode.set_development_source( read_flag, &on );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool left_on = rig.m_run_mode.badge( ).has( reason_t::development );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool still = rig.m_run_mode.badge( ).has( reason_t::development );
			on               = false;
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool off = !rig.m_run_mode.badge( ).has( reason_t::development );

			return refused && fresh && acts && left_on && still && off;
		}

		// what a development command prints when it is run with these words.
		std::string printed_by( ConsoleCommandRegistry::callback_fn_t callback,
		                        std::initializer_list< const char* >  words ) {
			g_console.clear( );
			callback( fake_command_t{ words }.command( ) );

			return g_console;
		}

		std::string refusal( const char* command ) {
			return std::string{ "[p2sr] " } + command +
			       " is a development command and is off in run mode; switch with Run / Practice in the pause menu\n";
		}

		// the listeners of p2sr_debug_events and p2sr_debug_pause_trace, besides the client's own.
		std::size_t log_listeners( Client& client ) {
			return client.events( ).listener_count( event_t::frame ) +
			       client.events( ).listener_count( event_t::crouch_fly );
		}

		// what prints live gameplay says only that it is off, asked or told to act.
		bool readouts_refused( ) {
			using commands_t = DebugCommands;
			return printed_by( &commands_t::events_command, { "", "1" } ) == refusal( "p2sr_debug_events" ) &&
			       printed_by( &commands_t::pause_trace_command, { "" } ) == refusal( "p2sr_debug_pause_trace" ) &&
			       printed_by( &commands_t::project_command, { "" } ) == refusal( "p2sr_debug_project" ) &&
			       printed_by( &commands_t::coop_command, { "" } ) == refusal( "p2sr_debug_coop" ) &&
			       printed_by( &commands_t::drive_command, { "" } ) == refusal( "p2sr_debug_drive" ) &&
			       printed_by( &commands_t::drive_command, { "", "0", "60" } ) == refusal( "p2sr_debug_drive" ) &&
			       printed_by( &commands_t::fade_command, { "", "1", "out" } ) == refusal( "p2sr_debug_fade" ) &&
			       printed_by( &commands_t::fade_command, { "", "trace", "1" } ) == refusal( "p2sr_debug_fade" ) &&
			       printed_by( &commands_t::client_player_command, { "" } ) == refusal( "p2sr_debug_client_player" ) &&
			       printed_by( &commands_t::client_player_command, { "", "0" } ) == refusal( "p2sr_debug_client_player" );
		}

		// turning something off says nothing of the player, and the client's settings still print.
		bool settings_print( ) {
			using commands_t = DebugCommands;
			const bool off   = printed_by( &commands_t::events_command, { "", "0" } ).empty( ) &&
			                 printed_by( &commands_t::pause_trace_command, { "", "0" } ).empty( ) &&
			                 printed_by( &commands_t::fade_command, { "", "trace", "0" } ).empty( ) &&
			                 printed_by( &commands_t::client_player_command, { "", "-1" } ) ==
			                     "[p2sr] p2sr_debug_client_player: off\n";

			// this process has no game, so each answers that it found nothing.
			return off &&
			       printed_by( &commands_t::binds_command, { "" } ).find( "engine client" ) != std::string::npos &&
			       printed_by( &commands_t::alias_command, { "", "a" } ).find( "no such alias" ) != std::string::npos &&
			       printed_by( &commands_t::video_mode_command, { "" } ).find( "unknown" ) != std::string::npos;
		}

		// practice prints; the switch to run mode ends both logs and the slot's reading, which has marked the run.
		bool readouts_end_with_practice( Client& client ) {
			using commands_t        = DebugCommands;
			const std::size_t quiet = log_listeners( client );

			client.set_mode( run_mode_t::practice );
			const bool logs = printed_by( &commands_t::events_command, { "", "2" } ).empty( ) &&
			                  printed_by( &commands_t::pause_trace_command, { "", "1" } ).empty( ) &&
			                  log_listeners( client ) == quiet + 3;
			const bool prints =
			    printed_by( &commands_t::drive_command, { "" } ).find( "player 1 known 0 at" ) != std::string::npos &&
			    printed_by( &commands_t::client_player_command, { "", "0" } ).find( "known 0 at" ) != std::string::npos;

			g_console.clear( );
			client.set_mode( run_mode_t::run );
			const bool ended = log_listeners( client ) == quiet &&
			                   g_console == "[p2sr] run mode: what development commands left on is off\n";

			std::string status;
			client.print_status( &append_line, &status );

			return logs && prints && ended && status.find( reason_text( reason_t::development ) ) != std::string::npos;
		}

		// what development commands change in the game ends with practice: the badge says it as run mode begins, until
		// the next run starts.
		bool test_overrides_end( ) {
			const TempFolder temp{ "run_mode_overrides" };
			Client           client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			CoopSpawn&    spawn   = client.get< CoopSpawn >( );
			FrameLimiter& limiter = client.get< FrameLimiter >( );
			const auto    marked  = [ & ] { return client.get< run_mode::RunMode >( ).badge( ).has( reason_t::development ); };

			// each on its own marks the run and is off once run mode is on.
			client.set_mode( run_mode_t::practice );
			limiter.force_pace_interval( 0.010 );
			client.set_mode( run_mode_t::run );
			const bool paced = marked( ) && limiter.forced_pace_interval( ) == 0.0;

			// the next run has nothing of it.
			client.events( ).dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			const bool fresh = !marked( );

			client.set_mode( run_mode_t::practice );
			spawn.set_test( true );
			client.set_mode( run_mode_t::run );
			const bool spawned = marked( ) && !spawn.test( );

			// and a switch with nothing on marks nothing.
			client.set_mode( run_mode_t::practice );
			client.set_mode( run_mode_t::run );
			const bool clean = !marked( );

			client.shutdown( );
			return paced && fresh && spawned && clean;
		}

		// the commands themselves in an ordinary launch: run mode, practice and back.
		bool test_readouts( ) {
			const TempFolder temp{ "run_mode_readouts" };
			Client           client;

			if( !client.startup( { temp.path( ), false, false } ) )
				return false;

			console_connect( &keep_console );
			const std::size_t quiet   = log_listeners( client );
			const bool        refused = readouts_refused( ) && log_listeners( client ) == quiet;
			const bool        ended   = settings_print( ) && readouts_end_with_practice( client );
			const bool        after   = readouts_refused( ) && settings_print( ) && log_listeners( client ) == quiet;

			client.shutdown( );
			console_connect( nullptr );

			return refused && ended && after;
		}

		// a test launch, which is never legal, prints in run mode too and still changes nothing there.
		bool test_readouts_in_tests( ) {
			using commands_t = DebugCommands;
			const TempFolder temp{ "run_mode_readouts_tests" };
			Client           client;

			if( !client.startup( { temp.path( ), false, true } ) )
				return false;

			console_connect( &keep_console );
			const std::size_t quiet  = log_listeners( client );
			const bool        prints = printed_by( &commands_t::events_command, { "", "1" } ).empty( ) &&
			                    log_listeners( client ) == quiet + 1 &&
			                    printed_by( &commands_t::drive_command, { "" } ).find( "known 0 at" ) !=
			                        std::string::npos;
			const bool refused =
			    printed_by( &commands_t::drive_command, { "", "0", "60" } ) == refusal( "p2sr_debug_drive" ) &&
			    printed_by( &commands_t::client_player_command, { "", "0" } ) == refusal( "p2sr_debug_client_player" );

			std::string status;
			client.print_status( &append_line, &status );
			client.shutdown( );
			console_connect( nullptr );

			return prints && refused && status.find( "Test mode: started with -p2sr_test" ) != std::string::npos;
		}

		// p2sr_ui_probe clicks and scrolls in a game test only.
		bool test_probe_action( ) {
			return std::strcmp( console::TestCommands::probe_action( "play()", true ), "play()" ) == 0 &&
			       console::TestCommands::probe_action( "play()", false )[ 0 ] == '\0' &&
			       console::TestCommands::probe_action( nullptr, true )[ 0 ] == '\0';
		}

		// before the engine is up the bridge has no console to give, and this process loads no server plugin.
		bool test_bridge_offline( ) {
			EngineBridge bridge;
			const auto   command = []( const sdk::CCommand& ) {};

			// a level whose start nobody can read counts as one from a save, which is never kept.
			const bool level = bridge.level_from_save( ) && !bridge.server_has( "info_coop_spawn" );

			return !bridge.add_command( "p2sr_test_command", "", command ) && !bridge.find_variable( "sv_cheats" ) &&
			       !bridge.server_plugins_loaded( ) && level;
		}

		// only the attempt that stayed in run mode, before the game's settings were looked for, is stored.
		bool store_has_one_run( const char* folder, const char* map ) {
			Store           store;
			chamber_stats_t stats{ };
			const bool      recorded = store.open( folder ) && store.chamber( map, timer::cm_category, stats ) &&
			                      stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 500;
			store.close( );

			return recorded;
		}

		bool practice_attempt_is_listed( Client& client, const char* map ) {
			// an attempt that switches to practice and back finishes fast but isn't stored. no frame yet: run mode
			// hasn't looked for the game's settings, so the badge stays legal.
			Events& events = client.events( );
			events.dispatch( map_loaded_event_t{ map } );
			events.dispatch( level_start_event_t{ map, 0 } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			client.set_mode( run_mode_t::practice );
			std::string status;
			client.print_status( &append_line, &status );
			const bool listed = status.find( "[p2sr]   badge: Practice\n[p2sr]     - Practice mode" ) !=
			                    std::string::npos;
			client.set_mode( run_mode_t::run );
			events.dispatch( cm_timer_stop_event_t{ 400, 300, true } );

			return listed;
		}

		// run mode can't read the game's settings in a process without a game, and says so.
		bool unreadable_settings_are_listed( Client& client, const char* map ) {
			Events& events = client.events( );
			// the first frame: this process has no game, so sv_cheats can't be read. a faster attempt isn't stored.
			game_state_t state{ };
			state.m_interval_per_tick = default_interval_per_tick;
			state.m_challenge_mode    = true;
			std::snprintf( state.m_map, sizeof( state.m_map ), "%s", map );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			events.dispatch( cm_timer_stop_event_t{ 2200, 200, true } );
			std::string status;
			client.print_status( &append_line, &status );
			return status.find( "sv_cheats or host_timescale can't be read" ) != std::string::npos &&
			       status.find( "this attempt: sv_cheats and host_timescale couldn't be read" ) != std::string::npos;
		}

		// the client starts in run mode every time, p2sr_status lists the badge, and an attempt that touched practice
		// is never stored.
		bool test_client_modes( ) {
			const TempFolder temp{ "run_mode" };
			const char*      map = "sp_a1_intro3";
			Client           client;

			// modpacks are on by default and are allowed, and none is mounted, so they leave the badge alone.
			if( !client.startup( { temp.path( ), false, false } ) || client.mode( ) != run_mode_t::run ||
			    !client.get< modpacks::Modpacks >( ).on( ) )
				return false;

			std::string status;
			client.print_status( &append_line, &status );

			// a development build is never legal; a release build (built with P2SR_VERSION) is, with nothing else on.
			const bool development = update_check::dev_build( version( ) );
			const bool legal =
			    status.find( development ? "[p2sr]   badge: Run isn't legal\n[p2sr]     - Development build"
			                             : "[p2sr]   badge: Run is legal\n" ) != std::string::npos;

			const bool practice = practice_attempt_is_listed( client, map );
			Events&    events   = client.events( );

			// the next attempt is slower, stays in run mode and is the PB.
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			events.dispatch( cm_timer_stop_event_t{ 1500, 500, true } );

			const bool unknown = unreadable_settings_are_listed( client, map );

			client.set_mode( run_mode_t::practice );
			client.shutdown( );
			const bool restarted = client.startup( { temp.path( ), false, false } ) &&
			                       client.mode( ) == run_mode_t::run;
			client.shutdown( );

			return legal && practice && unknown && restarted && store_has_one_run( temp.path( ), map );
		}

		// the test mod copied into the client's mods folder.
		bool install_test_mod( const TempFolder& temp ) {
			namespace fs            = std::filesystem;
			const fs::path  target  = fs::u8path( temp.file( "mods/test_mod" ) );
			const fs::path  library = fs::u8path( P2SR_TEST_MOD_LIBRARY );
			std::error_code error;
			fs::create_directories( target, error );

			for( const char* file : { "mod.json", "panel.rml", "counter.rml" } )
				fs::copy_file( fs::u8path( P2SR_TEST_MOD_FOLDER ) / file, target / file,
				               fs::copy_options::overwrite_existing, error );

			fs::copy_file( library, target / library.filename( ), fs::copy_options::overwrite_existing, error );

			return !error;
		}

		// a native mod loaded by the client turns the badge to "unverified mods".
		bool test_client_mods( ) {
			const TempFolder temp{ "run_mode_mods" };
			const bool       copied = install_test_mod( temp );

			// no modpack is mounted: the mod is the only reason.
			Client client;

			if( !copied || !client.startup( { temp.path( ), false, false } ) )
				return false;

			std::string status;
			client.print_status( &append_line, &status );
			client.shutdown( );

			// a release build's badge only names the mod; a development build is also not legal.
			const char* expected =
			    update_check::dev_build( version( ) )
			        ? "[p2sr]   badge: Run isn't legal\n[p2sr]     - Unverified mods loaded\n[p2sr]     - "
			          "Development build"
			        : "[p2sr]   badge: Unverified mods\n[p2sr]     - Unverified mods loaded\n";

			return status.find( expected ) != std::string::npos;
		}

		// Practice for one start is over at the main menu, or once the coop lobby closes without one.
		bool test_practice_until_menu( ) {
			run_rig_t rig;
			if( !rig.install( ) )
				return false;

			bool lobby = false;
			rig.m_lobby = &lobby;

			const auto practises = [ &rig ] { return !rig.m_run_mode.in_run_mode( ); };
			checks_t   check;

			// the menu the start came from doesn't end it, nor does the menu between two maps.
			rig.m_run_mode.practise_until_menu( );
			rig.frames( 5 );
			check( practises( ) );
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.frames( 5 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frames( 1 );
			rig.m_state.m_loading = true;
			rig.frames( 5 );
			check( practises( ) );

			rig.m_state.m_loading = false;
			rig.frames( 2 );
			check( !practises( ) );

			// the lobby, closed again.
			rig.m_run_mode.practise_until_menu( );
			lobby = true;
			rig.frames( 5 );
			check( practises( ) );
			lobby = false;
			rig.frames( 2 );
			check( !practises( ) );

			// a start that didn't work.
			rig.m_run_mode.practise_until_menu( );
			rig.m_run_mode.end_visit( );
			check( !practises( ) );

			// practice that was on already stays.
			run_rig_t::set_mode( &rig, run_mode_t::practice );
			rig.m_run_mode.practise_until_menu( );
			rig.m_run_mode.end_visit( );
			copy_text( rig.m_state.m_map, "sp_a1_intro1" );
			rig.frames( 2 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frames( 5 );
			check( practises( ) );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "run_mode_until_menu", &test_practice_until_menu },
		    { "run_mode_badge_texts", &test_badge_texts },
		    { "run_mode_practice_rows", &test_practice_rows },
		    { "run_mode_modpacks_badge", &test_modpacks_badge },
		    { "run_mode_parsing", &test_mode_parsing },
		    { "run_mode_badge_changes", &test_badge_changes },
		    { "run_mode_cheats_allowed", &test_cheats_allowed },
		    { "run_mode_badge_remembers", &test_badge_remembers },
		    { "run_mode_restart_forgets", &test_restart_forgets },
		    { "run_mode_solo_coop_not_remembered", &test_solo_coop_not_remembered },
		    { "run_mode_practice_remembered", &test_practice_remembered },
		    { "run_mode_practice_of_each", &test_practice_of_each },
		    { "run_mode_timer_reads_memory", &test_timer_reads_memory },
		    { "run_mode_command", &test_mode_command },
		    { "run_mode_hud_badge", &test_hud_badge },
		    { "run_mode_screen_badge", &test_screen_badge },
		    { "run_mode_test_mode", &test_test_mode },
		    { "run_mode_development_build", &test_development_build },
		    { "run_mode_instant_savestates", &test_instant_savestates },
		    { "run_mode_instant_default", &test_instant_default },
		    { "run_mode_development_refused", &test_development_refused },
		    { "run_mode_overrides_end", &test_overrides_end },
		    { "run_mode_readouts", &test_readouts },
		    { "run_mode_readouts_in_tests", &test_readouts_in_tests },
		    { "run_mode_probe_action", &test_probe_action },
		    { "run_mode_bridge_offline", &test_bridge_offline },
		    { "run_mode_client", &test_client_modes },
		    { "run_mode_client_mods", &test_client_mods },
		};
	}

	const add_tests_t add{ tests };
}
