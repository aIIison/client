#include "client.h"
#include "console_commands.h"
#include "bridge/engine_bridge.h"
#include "events.h"
#include "feature_table.h"
#include "hud/hud.h"
#include "run/run_mode.h"
#include "menus/screen_shared.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "update_check/semver.h"
#include "version.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		using run_mode::allowed_text;
		using run_mode::badge_level_t;
		using run_mode::badge_t;
		using run_mode::counting_reasons;
		using run_mode::fix_value;
		using run_mode::fixable;
		using run_mode::game_setup_t;
		using run_mode::game_value;
		using run_mode::inside_rule;
		using run_mode::level_class;
		using run_mode::make_badge;
		using run_mode::nearest_allowed;
		using run_mode::parse_mode;
		using run_mode::reason_t;
		using run_mode::reason_text;
		using run_mode::require_practice;
		using run_mode::restart_offer_t;
		using run_mode::rule_count;
		using run_mode::rule_kind_t;
		using run_mode::rule_t;
		using run_mode::rule_text;
		using run_mode::rules;
		using run_mode::rules_broken;
		using run_mode::RunMode;
		using run_mode::same_badge;
		using run_mode::setup_run_status;
		using run_mode::tickrate_rule;

		void collect_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string{ line } + "\n";
		}

		bool shows( const badge_t& badge, badge_level_t level, const char* text ) {
			return badge.m_level == level && badge.m_text && std::strcmp( badge.m_text, text ) == 0;
		}

		feature_flags_t all_available( ) {
			feature_flags_t available{ };
			available.fill( true );

			return available;
		}

		// a fake engine cvar the badge reads like the game's.
		ConVar variable( const char* name, const char* value, float number ) {
			return { { name, "", 0 }, nullptr, nullptr, value, nullptr, 0, number, static_cast< int >( number ) };
		}

		bool shows_legal( const badge_t& badge ) {
			return shows( badge, badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		bool shows_not_legal( const badge_t& badge ) {
			return shows( badge, badge_level_t::not_legal, "Run \xC2\xB7 not legal" );
		}

		// a yes / no source that reads the bool it was given.
		bool read_flag( void* context ) {
			return *static_cast< bool* >( context );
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
			if( !shows( plugins, badge_level_t::unverified, "Run \xC2\xB7 unverified plugins" ) ||
			    !shows_not_legal( cheats ) || !cheats.has( reason_t::cheats ) || !cheats.has( reason_t::plugins ) ||
			    !cheats.has( reason_t::mods ) )
				return false;

			// timescale, and settings that can't be read.
			if( !shows_not_legal( timescale ) || !timescale.has( reason_t::timescale ) ||
			    !shows( unknown, badge_level_t::unverified, "Run \xC2\xB7 unverified" ) ||
			    !unknown.has( reason_t::game_unknown ) )
				return false;

			return shows( cheating, badge_level_t::practice, "Practice" ) && cheating.has( reason_t::cheats );
		}

		// set back, but on earlier in the run: still not legal, with its own reason; on now, the live reason alone.
		bool earlier_setting_badges( const feature_values_t& values ) {
			const feature_flags_t available = all_available( );
			const badge_t         earlier   = make_badge( run_mode_t::run, values, available, false, false,
			                                              { false, false, false, false, true, true } );
			const badge_t         again     = make_badge( run_mode_t::run, values, available, false, false,
			                                              { true, false, false, false, true, false } );

			return shows_not_legal( earlier ) && earlier.has( reason_t::cheats_earlier ) &&
			       earlier.has( reason_t::timescale_earlier ) && !earlier.has( reason_t::cheats ) &&
			       counting_reasons( earlier.m_reasons ) == earlier.m_reasons && again.has( reason_t::cheats ) &&
			       !again.has( reason_t::cheats_earlier ) &&
			       std::strcmp( reason_text( reason_t::cheats_earlier ), "sv_cheats was on in this run" ) == 0;
		}

		// every badge text, and the reasons behind it.
		bool test_badge_texts( ) {
			const feature_flags_t available = all_available( );
			feature_values_t      values{ };
			const game_setup_t    clean{ };

			const badge_t legal = make_badge( run_mode_t::run, values, available, false, false, clean );
			const badge_t mods  = make_badge( run_mode_t::run, values, available, true, false, clean );

			// no row is pending approval, so nothing here says "fixes not verified".
			const badge_t    practice = make_badge( run_mode_t::practice, values, available, true, false, clean );
			feature_values_t dxvk_only{ };
			dxvk_only[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] = 1;
			const badge_t dxvk = make_badge( run_mode_t::run, dxvk_only, available, false, false, clean );

			// legal, with mods and in practice.
			if( !shows_legal( dxvk ) || !shows_legal( legal ) || legal.m_reasons != 0 ||
			    !shows( mods, badge_level_t::unverified, "Run \xC2\xB7 unverified mods" ) ||
			    !mods.has( reason_t::mods ) || mods.has( reason_t::fixes ) ||
			    !shows( practice, badge_level_t::practice, "Practice" ) || !practice.has( reason_t::practice ) ||
			    !practice.has( reason_t::mods ) )
				return false;

			// no shadows on the portal gun is allowed.
			values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = 1;

			if( !shows_legal( make_badge( run_mode_t::run, values, available, false, false, clean ) ) )
				return false;

			// the game's own settings, now and earlier in the run.
			values.fill( 0 );

			if( !game_setting_badges( values ) || !earlier_setting_badges( values ) )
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

			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( feature_table[ index ].m_run_status != run_status_t::practice_only )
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
			return rows == 10 && strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed &&
			       shows( make_badge( run_mode_t::run, values, available, false, false, { } ), badge_level_t::legal,
			              "Run \xC2\xB7 legal" );
		}

		// modpacks count only by what is mounted: allowed ones leave the run legal; one Run mode doesn't allow makes it
		// unverified with its own reason, and the run still counts.
		bool test_modpacks_badge( ) {
			const feature_flags_t available = all_available( );
			const game_setup_t    clean{ };
			feature_values_t      values{ };
			constexpr auto        modpacks_row = static_cast< std::size_t >( feature_t::modpacks );

			// the row on, nothing mounted: legal, in the badge and the run status.
			values[ modpacks_row ] = 1;
			const badge_t idle     = make_badge( run_mode_t::run, values, available, false, false, clean );

			if( !shows( idle, badge_level_t::legal, "Run \xC2\xB7 legal" ) || idle.m_reasons != 0 ||
			    setup_run_status( run_mode_t::run, values, available ) != run_status_t::allowed )
				return false;

			// one Run mode doesn't allow mounted: unverified, not the fixes' reason, the same while the row is off and
			// waits to take it out. the run status follows the rows only.
			const badge_t mounted  = make_badge( run_mode_t::run, values, available, false, true, clean );
			values[ modpacks_row ] = 0;
			const badge_t leaving  = make_badge( run_mode_t::run, values, available, false, true, clean );

			if( !shows( mounted, badge_level_t::unverified, "Run \xC2\xB7 unverified modpack" ) ||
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

			if( !shows( both, badge_level_t::unverified, "Run \xC2\xB7 unverified" ) || !both.has( reason_t::mods ) ||
			    !both.has( reason_t::modpacks ) ||
			    counting_reasons( both.m_reasons ) != ( 1u << static_cast< std::uint32_t >( reason_t::mods ) ) )
				return false;

			// with cheats on the run is not legal whatever the modpack.
			game_setup_t cheating{ };
			cheating.m_cheats = true;

			if( !shows( make_badge( run_mode_t::run, values, available, false, true, cheating ),
			            badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) )
				return false;

			// practice stays practice; a practice_only row still wins there.
			values[ static_cast< std::size_t >( feature_t::noclip ) ] = 1;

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

		// stands in for the client: p2sr_mode's switch comes back through update( ), and every badge handed out is
		// counted.
		struct run_rig_t {
			Events           m_events;
			RunMode          m_run_mode;
			feature_values_t m_values{ };
			feature_flags_t  m_available{ all_available( ) };
			std::size_t      m_badges{ };
			game_state_t     m_state{ };
			std::uint64_t    m_frame{ };

			static void set_mode( void* context, run_mode_t mode ) {
				auto& rig = *static_cast< run_rig_t* >( context );
				rig.m_run_mode.update( mode, rig.m_values, rig.m_available );
			}

			static void count_badge( void* context, const badge_t& ) {
				++static_cast< run_rig_t* >( context )->m_badges;
			}

			bool install( ) {
				RunMode::sources_t sources{ };
				sources.m_events   = &m_events;
				sources.m_context  = this;
				sources.m_set_mode = set_mode;
				sources.m_badge    = count_badge;

				if( !m_run_mode.install( sources ) )
					return false;

				m_run_mode.update( run_mode_t::run, m_values, m_available );

				return true;
			}

			void frames( std::uint32_t count ) {
				for( std::uint32_t index = 0; index < count; ++index )
					m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}
		};

		// the settings are read on a check: nothing goes out until one changes, and each change shows once.
		bool settings_show_once( run_rig_t& rig, ConVar& cheats, ConVar& timescale ) {
			const std::size_t before = rig.m_badges;
			rig.frames( 10 * RunMode::check_interval_frames );

			if( before != 3 || rig.m_badges != before )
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
			rig.m_run_mode.print_status( &collect_line, &status );

			if( rig.m_badges != unmounted + 1 ||
			    !shows( rig.m_run_mode.badge( ), badge_level_t::unverified, "Run \xC2\xB7 unverified modpack" ) ||
			    status.find( "isn't approved: textures" ) == std::string::npos )
				return false;

			rig.m_run_mode.set_unapproved_modpack( { } );

			return rig.m_badges == unmounted + 2 && shows_legal( rig.m_run_mode.badge( ) );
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

			// a native mod.
			bool mods = true;
			rig.m_run_mode.set_mods_source( read_flag, &mods );

			if( rig.m_badges != 2 || !rig.m_run_mode.badge( ).has( reason_t::mods ) )
				return false;

			mods = false;
			rig.m_run_mode.set_mods_source( nullptr, nullptr );

			// the game's settings.
			ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );

			if( !settings_show_once( rig, cheats, timescale ) )
				return false;

			// a plugin.
			rig.m_run_mode.set_plugins( true );

			if( !shows( rig.m_run_mode.badge( ), badge_level_t::unverified, "Run \xC2\xB7 unverified plugins" ) )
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

			ConVar cheats    = variable( "sv_cheats", "1", 1.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			cheats.m_nValue  = 1;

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

		// a setting on for one frame, then back as it was.
		void blink( run_rig_t& rig, ConVar& variable ) {
			const ConVar before = variable;
			variable.m_nValue   = before.m_nValue == 0 ? 1 : 0;
			variable.m_fValue   = before.m_fValue == 1.0f ? 0.5f : 1.0f;
			rig.frames( 1 );
			variable = before;
			rig.frames( 3 );
		}

		// set on and back in an attempt it is remembered until the reset; outside one it is not.
		bool attempt_remembers( run_rig_t& rig, ConVar& cheats ) {
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// no attempt going: nothing to remember.
			blink( rig, cheats );
			const bool live = shows_legal( badge );

			// on and off in an attempt; a reset forgets it.
			rig.m_events.dispatch( cm_start );
			blink( rig, cheats );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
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
		bool finish_keeps_it( run_rig_t& rig, ConVar& cheats, ConVar& timescale ) {
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// a finish keeps it, as the finish panel says; the next start forgets it.
			rig.m_events.dispatch( cm_start );
			blink( rig, timescale );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, 1.0f / 60.0f, 100.0 / 60.0 } );
			const bool finished = shows_not_legal( badge ) && badge.has( reason_t::timescale_earlier );
			rig.m_events.dispatch( cm_start );
			const bool started = shows_legal( badge );

			// a map loaded after a finish forgets it.
			blink( rig, cheats );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, 1.0f / 60.0f, 100.0 / 60.0 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro4" } );
			const bool loaded = shows_legal( badge );

			if( !( finished && started && loaded ) )
				std::printf( "  finished=%d started=%d loaded=%d\n", finished, started, loaded );

			return finished && started && loaded;
		}

		// a fullgame run keeps it across its loads, not from a loading screen; a mode switch forgets it.
		bool fullgame_keeps_it( run_rig_t& rig, ConVar& cheats ) {
			const badge_t& badge = rig.m_run_mode.badge( );

			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			rig.m_state.m_loading = true;
			blink( rig, cheats );
			const bool loading    = shows_legal( badge );
			rig.m_state.m_loading = false;
			blink( rig, cheats );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			const bool across = shows_not_legal( badge ) && badge.has( reason_t::cheats_earlier );

			// a mode switch forgets it.
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool switched = shows_legal( badge );

			if( !( loading && across && switched ) )
				std::printf( "  loading=%d across=%d switched=%d\n", loading, across, switched );

			return loading && across && switched;
		}

		// sv_cheats or host_timescale on at any point of an attempt or a run keep the badge not legal after they are
		// set back, until the attempt resets or starts again, a map loads outside a run, or the mode switches. outside
		// a run, and on a loading screen, the badge is live.
		bool test_badge_remembers( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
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

			ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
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

			// a reset alone keeps the mark in a fullgame run; the new attempt drops it.
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const bool waits = badge.has( reason_t::cheats_earlier );
			rig.m_events.dispatch( cm_start );

			return marked && waits && shows( badge, badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// a Solo Co-op run keeps sv_cheats on: its run remembers nothing, even when the allowance can't be told for a
		// moment on a loading screen.
		bool test_solo_coop_not_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			ConVar cheats    = variable( "sv_cheats", "1", 1.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			bool   allowed   = true;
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

		std::uint32_t badge_reasons( void* context ) {
			return counting_reasons( static_cast< const RunMode* >( context )->badge( ).m_reasons );
		}

		// the cm timer reads the badge: an attempt with sv_cheats on and off again isn't stored, and the next attempt,
		// started straight after the finish, isn't marked by what the last one had.
		bool test_timer_reads_memory( ) {
			const TempFolder temp{ "run_mode_timer" };
			run_rig_t        rig;
			Store            store;
			timer::Timer     timer;

			if( !rig.install( ) || !store.open( temp.path( ) ) )
				return false;

			timer::timer_sources_t sources{ &rig.m_events, &store, nullptr };
			sources.m_not_legal = badge_reasons;
			sources.m_context   = &rig.m_run_mode;

			if( !timer.install( sources ) )
				return false;

			ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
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
			rig.m_run_mode.mode_command( 2, "practice", &collect_line, &practice );
			std::string current;
			rig.m_run_mode.mode_command( 1, "", &collect_line, &current );
			std::string wrong;
			rig.m_run_mode.mode_command( 2, "walk", &collect_line, &wrong );
			std::string extra;
			rig.m_run_mode.mode_command( 3, "run", &collect_line, &extra );
			const bool  stayed = rig.m_run_mode.badge( ).m_level == badge_level_t::practice;
			std::string run;
			rig.m_run_mode.mode_command( 2, "run", &collect_line, &run );

			const char* usage = "[p2sr] usage: p2sr_mode run|practice\n";

			return practice.find( "[p2sr] practice mode\n[p2sr]   badge: Practice\n[p2sr]     - Practice mode" ) == 0 &&
			       current == practice && wrong == usage && extra == usage && stayed &&
			       run == "[p2sr] run mode\n[p2sr]   badge: Run \xC2\xB7 legal\n";
		}

		// the HUD chip pushes the badge only when it changes.
		bool test_hud_badge( ) {
			Ui       ui;
			hud::Hud hud;

			if( !hud.install(
			        { &ui, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr } ) )
				return false;

			// the same badge twice pushes once.
			const std::uint64_t before = hud.pushes( );
			hud.set_badge( "Run \xC2\xB7 legal", run_mode::badge_level_t::legal );
			hud.set_badge( "Run \xC2\xB7 legal", run_mode::badge_level_t::legal );
			const bool once = hud.pushes( ) == before + 2 &&
			                  std::strcmp( hud.status_text( ), "Run \xC2\xB7 legal" ) == 0;
			// another one pushes again.
			hud.set_badge( "Practice", run_mode::badge_level_t::practice );
			const bool changed  = hud.pushes( ) == before + 4 && std::strcmp( hud.status_text( ), "Practice" ) == 0;
			const bool practice = std::strcmp( hud.status_level( ), "practice" ) == 0;

			// every level reaches the chip as the class every badge takes.
			bool levels = true;

			for( const badge_level_t level : { badge_level_t::legal, badge_level_t::unverified,
			                                   badge_level_t::not_legal, badge_level_t::practice } ) {
				hud.set_badge( "Run", level );
				levels = levels && std::strcmp( hud.status_level( ), level_class( level ) ) == 0;
			}

			hud.remove( );

			return once && changed && practice && levels;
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
			const bool     first = badge.set( { badge_level_t::legal, "Run \xC2\xB7 legal", 0, 0, 0 } ) &&
			                   std::strcmp( badge.m_level, "legal" ) == 0;
			const bool same  = !badge.set( { badge_level_t::legal, "Run \xC2\xB7 legal", 0, 0, 0 } );
			const bool level = badge.set( { badge_level_t::unverified, "Run \xC2\xB7 legal", 0, 0, 0 } ) &&
			                   std::strcmp( badge.m_level, "unverified" ) == 0;
			const bool text = badge.set( { badge_level_t::unverified, "Run \xC2\xB7 unverified", 0, 0, 0 } ) &&
			                  std::strcmp( badge.m_text, "Run \xC2\xB7 unverified" ) == 0;
			const bool no_text = !badge.set( { badge_level_t::not_legal, nullptr, 0, 0, 0 } ) &&
			                     std::strcmp( badge.m_level, "unverified" ) == 0;

			return classes && first && same && level && text && no_text;
		}

		// test mode, a development command and a setting outside the rules each make the badge not legal; only test
		// mode leaves an attempt counting, since it never reaches the boards anyway.
		bool test_legality_reasons( ) {
			const feature_flags_t  available = all_available( );
			const feature_values_t values{ };
			game_setup_t           test{ };
			test.m_test_mode = true;
			game_setup_t development{ };
			development.m_development = true;
			game_setup_t rules_broken{ };
			rules_broken.m_rules = 1u;

			// a badge for each setup.
			const badge_t tested   = make_badge( run_mode_t::run, values, available, false, false, test );
			const badge_t used     = make_badge( run_mode_t::run, values, available, false, false, development );
			const badge_t outside  = make_badge( run_mode_t::run, values, available, false, false, rules_broken );
			const badge_t practice = make_badge( run_mode_t::practice, values, available, false, false, test );

			// test mode: its reason alone, and the attempt counts.
			if( !shows_not_legal( tested ) || !tested.has( reason_t::test_mode ) ||
			    tested.m_reasons != ( 1u << static_cast< std::uint32_t >( reason_t::test_mode ) ) ||
			    counting_reasons( tested.m_reasons ) != 0 )
				return false;

			// a development command and a rule: the attempt doesn't count.
			if( !shows_not_legal( used ) || !used.has( reason_t::development ) ||
			    counting_reasons( used.m_reasons ) != used.m_reasons || !shows_not_legal( outside ) ||
			    !outside.has( reason_t::rules ) || outside.m_rules != 1u ||
			    counting_reasons( outside.m_reasons ) != outside.m_reasons )
				return false;

			return shows( practice, badge_level_t::practice, "Practice" ) &&
			       std::strlen( reason_text( reason_t::test_mode ) ) > 0 &&
			       std::strlen( reason_text( reason_t::development ) ) > 0 &&
			       std::strlen( reason_text( reason_t::rules ) ) > 0;
		}

		// the index of a rules[] entry by name.
		std::size_t rule_index( const char* name ) {
			for( std::size_t index = 0; index < rule_count; ++index ) {
				if( std::strcmp( rules[ index ].m_name, name ) == 0 )
					return index;
			}

			return rule_count;
		}

		// a value each rule allows: a range's low end, or the game's own.
		float inside_value( const rule_t& rule ) {
			return rule.m_kind == rule_kind_t::range ? rule.m_min : rule.m_value;
		}

		// a value each rule allows and one it does not.
		struct rule_row_t {
			const char* m_name;
			float       m_inside;
			float       m_outside;
		} rule_rows[]{
		    { "fps_max", 999.0f, 1000.0f },
		    { "cl_fov", 90.0f, 150.0f },
		    { "cl_forwardspeed", 175.0f, 400.0f },
		    { "cl_backspeed", 0.0f, -1.0f },
		    { "cl_sidespeed", 175.0f, 175.5f },
		    { "cl_mouselook", 1.0f, 0.5f },
		    { "cl_showpos", 0.0f, 2.0f },
		    { "developer", 1.0f, 2.0f },
		    { "mat_fullbright", 0.0f, 2.0f },
		    { "sensitivity", 2.5f, std::nanf( "" ) },
		    { "cl_yawspeed", 210.0f, std::numeric_limits< float >::infinity( ) },
		    { "cl_pitchspeed", 225.0f, -std::numeric_limits< float >::infinity( ) },
		    { "m_yaw", 0.022f, std::nanf( "" ) },
		    { "m_pitch", -0.022f, std::numeric_limits< float >::infinity( ) },
		    { "m_forward", 1.0f, std::nanf( "" ) },
		    { "m_side", 0.8f, std::nanf( "" ) },
		    { "zoom_sensitivity_ratio", 0.5f, std::nanf( "" ) },
		    { "cl_anglespeedkey", 0.67f, std::numeric_limits< float >::infinity( ) },
		    { "cl_interp", 0.1f, 0.0f },
		    { "cl_interp_ratio", 2.0f, 1.0f },
		    { "rate", 10000.0f, 50000.0f },
		    { "cl_cmdrate", 30.0f, 100.0f },
		    { "cl_updaterate", 20.0f, 100.0f },
		    { "vm_debug", 0.0f, 1.0f },
		    { "net_fakelag", 0.0f, 100.0f },
		    { "net_fakejitter", 0.0f, 5.0f },
		    { "net_fakeloss", 0.0f, 1.0f },
		    { "tickrate", 60.0f, 100.0f },
		};

		// every row of the table, with one value it allows and one it doesn't, read with no start value; the table must
		// name each row.
		bool test_rule_table( ) {
			const float nan = std::nanf( "" );

			static_assert( sizeof( rule_rows ) / sizeof( rule_rows[ 0 ] ) == rule_count, "a row for every rule" );

			for( const rule_row_t& row : rule_rows ) {
				const std::size_t index = rule_index( row.m_name );

				if( index == rule_count || !inside_rule( rules[ index ], row.m_inside, nan ) ||
				    inside_rule( rules[ index ], row.m_outside, nan ) ) {
					std::printf( "  %s\n", row.m_name );
					return false;
				}
			}

			return true;
		}

		// what is inside a rule's limits, and which rules have a fix.
		bool rule_limits( std::size_t fps, std::size_t fov, std::size_t interp ) {
			const float nan = std::nanf( "" );

			return inside_rule( rules[ fps ], 30.0f, nan ) && !inside_rule( rules[ fps ], 0.0f, nan ) &&
			       !inside_rule( rules[ fov ], 44.0f, nan ) && !inside_rule( rules[ fps ], nan, nan ) &&
			       fixable( rules[ fps ] ) && fixable( rules[ interp ] ) && !fixable( rules[ tickrate_rule( ) ] );
		}

		// the nearest allowed value, and the pre-run check's button: the best value where there is one.
		bool rule_nearest_values( std::size_t fps, std::size_t fov, std::size_t look, std::size_t sense,
		                          std::size_t interp ) {
			const float nan = std::nanf( "" );

			return nearest_allowed( rules[ fps ], 1000.0f, nan ) == 999.0f &&
			       nearest_allowed( rules[ fps ], 0.0f, nan ) == 30.0f &&
			       nearest_allowed( rules[ fov ], 150.0f, nan ) == 140.0f &&
			       nearest_allowed( rules[ look ], 0.4f, nan ) == 0.0f &&
			       nearest_allowed( rules[ fps ], nan, nan ) == 30.0f &&
			       nearest_allowed( rules[ sense ], nan, nan ) == 3.0f &&
			       nearest_allowed( rules[ interp ], 0.0f, nan ) == 0.1f &&
			       // the button's value.
			       fix_value( rules[ fps ], 0.0f, nan ) == 999.0f &&
			       fix_value( rules[ fps ], 1000.0f, nan ) == 999.0f &&
			       fix_value( rules[ fov ], 150.0f, nan ) == 140.0f && fix_value( rules[ look ], 0.4f, nan ) == 1.0f &&
			       fix_value( rules[ sense ], nan, nan ) == 3.0f;
		}

		// what a player reads about a broken rule.
		bool rule_texts( std::size_t fps, std::size_t fov, std::size_t look, std::size_t ratio, std::size_t sense,
		                 std::size_t interp ) {
			const float nan = std::nanf( "" );

			char fps_text[ 112 ];
			char fov_text[ 112 ];
			char sense_text[ 112 ];
			char interp_text[ 112 ];
			char tick_text[ 112 ];
			char look_text[ 32 ];
			char ratio_text[ 32 ];
			rule_text( rules[ fps ], nan, fps_text, sizeof( fps_text ) );
			rule_text( rules[ fov ], nan, fov_text, sizeof( fov_text ) );
			rule_text( rules[ sense ], nan, sense_text, sizeof( sense_text ) );
			rule_text( rules[ interp ], nan, interp_text, sizeof( interp_text ) );
			rule_text( rules[ tickrate_rule( ) ], nan, tick_text, sizeof( tick_text ) );
			allowed_text( rules[ look ], nan, look_text, sizeof( look_text ) );
			allowed_text( rules[ ratio ], nan, ratio_text, sizeof( ratio_text ) );
			return std::strcmp( fps_text, "fps_max is outside the rules (allowed 30\xE2\x80\x93"
			                              "999)" ) == 0 &&
			       std::strcmp( fov_text, "cl_fov is outside the rules (allowed 45\xE2\x80\x93"
			                              "140)" ) == 0 &&
			       std::strcmp( sense_text, "sensitivity isn't a number (the rules ban NaN and infinite values)" ) ==
			           0 &&
			       std::strcmp( interp_text,
			                    "cl_interp was changed from the game's 0.1 (the rules ban changing it)" ) == 0 &&
			       std::strcmp( tick_text, "the tickrate isn't the game's 60 (the rules ban changing it)" ) == 0 &&
			       std::strcmp( look_text, "0 or 1" ) == 0 && std::strcmp( ratio_text, "2" ) == 0;
		}

		// which rows rules_broken( ) names: only those it could read.
		bool rules_broken_rows( std::size_t fps, std::size_t fov ) {
			const float                     nan = std::nanf( "" );
			std::array< float, rule_count > values{ };
			std::array< float, rule_count > starts{ };
			std::array< bool, rule_count >  known{ };
			starts.fill( nan );

			for( std::size_t index = 0; index < rule_count; ++index )
				values[ index ] = inside_value( rules[ index ] );

			// fps_max and cl_fov are outside.
			values[ fps ] = 1000.0f;
			values[ fov ] = 150.0f;

			// only fps_max read, then all, then without start values.
			known[ fps ]                 = true;
			const std::uint32_t only_fps = rules_broken( values.data( ), known.data( ), starts.data( ) );
			known.fill( true );
			const std::uint32_t both = rules_broken( values.data( ), known.data( ), starts.data( ) );
			const std::uint32_t none = rules_broken( values.data( ), known.data( ), nullptr );

			return only_fps == 1u << fps && both == ( ( 1u << fps ) | ( 1u << fov ) ) && none == 0;
		}

		// the rules' limits as the client reads them: the nearest allowed value, the texts, and which rows
		// rules_broken( ) names.
		bool test_rule_limits( ) {
			const std::size_t fps    = rule_index( "fps_max" );
			const std::size_t fov    = rule_index( "cl_fov" );
			const std::size_t look   = rule_index( "cl_mouselook" );
			const std::size_t ratio  = rule_index( "cl_interp_ratio" );
			const std::size_t sense  = rule_index( "sensitivity" );
			const std::size_t interp = rule_index( "cl_interp" );

			if( fps == rule_count || fov == rule_count || look == rule_count || ratio == rule_count ||
			    sense == rule_count || interp == rule_count )
				return false;

			// each part, printed when one fails.
			const bool limits  = rule_limits( fps, fov, interp );
			const bool nearest = rule_nearest_values( fps, fov, look, sense, interp );
			const bool texts   = rule_texts( fps, fov, look, ratio, sense, interp );
			const bool rows    = rules_broken_rows( fps, fov );

			if( !( limits && nearest && texts ) )
				std::printf( "  limits=%d nearest=%d texts=%d\n", limits, nearest, texts );

			return limits && nearest && texts && rows;
		}

		// rate is the game's own: 10000, or its start value when that lies in the engine's 1000 to 30000 (Steam's
		// setting gives 30000). any other value reads as changed, and the fix sets it back.
		bool test_rule_game_value( ) {
			const rule_t& rate = rules[ rule_index( "rate" ) ];
			const float   nan  = std::nanf( "" );

			// the game's value for a start value.
			const bool values = game_value( rate, nan ) == 10000.0f && game_value( rate, 30000.0f ) == 30000.0f &&
			                    game_value( rate, 50000.0f ) == 10000.0f && game_value( rate, 500.0f ) == 10000.0f;

			// what is inside, what the fix sets, and the text.
			const bool inside = inside_rule( rate, 30000.0f, 30000.0f ) && inside_rule( rate, 10000.0f, 30000.0f ) &&
			                    !inside_rule( rate, 50000.0f, 30000.0f ) && !inside_rule( rate, 20000.0f, 30000.0f ) &&
			                    !inside_rule( rate, 50000.0f, 50000.0f ) && inside_rule( rate, 10000.0f, 50000.0f );
			const bool fix = nearest_allowed( rate, 50000.0f, 30000.0f ) == 30000.0f &&
			                 nearest_allowed( rate, 50000.0f, nan ) == 10000.0f;
			char text[ 112 ];
			rule_text( rate, 30000.0f, text, sizeof( text ) );

			return values && inside && fix &&
			       std::strcmp( text, "rate was changed from the game's 30000 (the rules ban changing it)" ) == 0;
		}

		// fake variables for every rule, each at a value it allows.
		struct rule_fakes_t {
			std::vector< ConVar >                   m_fakes;
			std::array< const ConVar*, rule_count > m_watched{ };

			rule_fakes_t( ) {
				m_fakes.reserve( rule_count );

				for( std::size_t index = 0; index < rule_count; ++index ) {
					m_fakes.push_back( variable( rules[ index ].m_name, "", inside_value( rules[ index ] ) ) );
					m_watched[ index ] = &m_fakes.back( );
				}
			}

			// sets one and tells the run mode, as the console's change callback does.
			void set( RunMode& run_mode, const char* name, float value ) {
				ConVar& fake  = m_fakes[ rule_index( name ) ];
				fake.m_fValue = value;
				run_mode.variable_changed( &fake );
			}
		};

		// handed in and when told of a change the setting is read, not by the frames.
		bool fps_read_when_told( run_rig_t& rig, rule_fakes_t& fakes, ConVar& cheats ) {
			// handed in with fps_max outside.
			const std::size_t fps         = rule_index( "fps_max" );
			fakes.m_fakes[ fps ].m_fValue = 1000.0f;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool outside = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     rig.m_run_mode.badge( ).has( reason_t::rules ) &&
			                     rig.m_run_mode.rule_value( fps ) == 1000.0f &&
			                     status.find( "[p2sr]     - fps_max is outside the rules (allowed 30\xE2\x80\x93"
			                                  "999)\n" ) != std::string::npos;

			// set back without telling: the frames don't read it.
			fakes.m_fakes[ fps ].m_fValue = 999.0f;
			rig.frames( 10 );
			const bool not_per_frame = rig.m_run_mode.badge( ).has( reason_t::rules );

			// another variable changing reads nothing either.
			rig.m_run_mode.variable_changed( &cheats );
			const bool others = rig.m_run_mode.badge( ).has( reason_t::rules );
			rig.m_run_mode.variable_changed( &fakes.m_fakes[ fps ] );
			const bool back = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			if( !( outside && not_per_frame && others && back ) )
				std::printf( "  outside=%d not_per_frame=%d others=%d back=%d\n", outside, not_per_frame, others,
				             back );

			return outside && not_per_frame && others && back;
		}

		// cl_fov outside is named, and Run mode beginning reads it again.
		bool fov_read_as_run_begins( run_rig_t& rig, rule_fakes_t& fakes ) {
			const std::size_t fov         = rule_index( "cl_fov" );
			fakes.m_fakes[ fov ].m_fValue = 150.0f;
			rig.m_run_mode.variable_changed( &fakes.m_fakes[ fov ] );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool fov_named = status.find( "cl_fov is outside the rules (allowed 45\xE2\x80\x93"
			                                    "140)" ) != std::string::npos &&
			                       status.find( "fps_max" ) == std::string::npos;
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			fakes.m_fakes[ fov ].m_fValue = 90.0f;
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool run_start = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			if( !( fov_named && run_start ) )
				std::printf( "  fov_named=%d run_start=%d\n", fov_named, run_start );

			return fov_named && run_start;
		}

		// the rules' settings are read when they are handed in, when one is set and when Run mode begins, never per
		// frame; p2sr_status names each one outside the rules.
		bool test_rules_on_change( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			ConVar timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			rule_fakes_t fakes;

			// each step goes on from the one before.
			return fps_read_when_told( rig, fakes, cheats ) && fov_read_as_run_begins( rig, fakes );
		}

		// rate as the game starts it (30000 from Steam's setting) is the game's own; 50000 isn't, and neither is
		// cl_cmdrate 100. setting them back clears the reason.
		bool test_rate_start( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rule_fakes_t fakes;
			fakes.m_fakes[ rule_index( "rate" ) ].m_fValue = 30000.0f;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			const bool started = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" ) &&
			                     rig.m_run_mode.rule_start( rule_index( "rate" ) ) == 30000.0f;

			// rate changed, then set back.
			fakes.set( rig.m_run_mode, "rate", 50000.0f );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool changed = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     status.find( "rate was changed from the game's 30000 (the rules ban changing it)" ) !=
			                         std::string::npos;
			fakes.set( rig.m_run_mode, "rate", 30000.0f );
			const bool back = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// the same for cl_cmdrate.
			fakes.set( rig.m_run_mode, "cl_cmdrate", 100.0f );
			const bool commands = rig.m_run_mode.badge( ).m_rules == 1u << rule_index( "cl_cmdrate" );
			fakes.set( rig.m_run_mode, "cl_cmdrate", 30.0f );

			return started && changed && back && commands &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// the tickrate is read as a map comes in, never per frame.
		bool test_tickrate( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			// a map at 60 ticks a second.
			rig.m_state.m_interval_per_tick = default_interval_per_tick;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro3" );
			rig.frames( 2 );
			const bool normal = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// -tickrate 100: the next map in reads it.
			rig.m_state.m_loading = true;
			rig.frames( 2 );
			rig.m_state.m_interval_per_tick = 0.01f;
			rig.m_state.m_loading           = false;
			rig.frames( 2 );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool changed = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     std::fabs( rig.m_run_mode.rule_value( tickrate_rule( ) ) - 100.0f ) < 0.01f &&
			                     status.find( "the tickrate isn't the game's 60 (the rules ban changing it)" ) !=
			                         std::string::npos;

			// within a map, the frames don't read it.
			rig.m_state.m_interval_per_tick = default_interval_per_tick;
			rig.frames( 10 );
			const bool not_per_frame = rig.m_run_mode.badge( ).has( reason_t::rules );

			return normal && changed && not_per_frame;
		}

		// a setting outside the rules while an attempt is played keeps marking it once set back, like sv_cheats; a
		// reset forgets it. one outside as the attempt starts counts too.
		bool test_rules_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rule_fakes_t fakes;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro3" );
			rig.frames( 1 );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };
			const timer_reset_event_t cm_reset{ timer_kind_t::challenge_mode, 100 };
			const std::size_t         interp = rule_index( "cl_interp" );

			// no attempt going: nothing is remembered.
			fakes.set( rig.m_run_mode, "cl_interp", 0.0f );
			fakes.set( rig.m_run_mode, "cl_interp", 0.1f );
			const bool live = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// outside and back during an attempt.
			rig.m_events.dispatch( cm_start );
			fakes.set( rig.m_run_mode, "cl_interp", 0.0f );
			fakes.set( rig.m_run_mode, "cl_interp", 0.1f );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const badge_t& badge = rig.m_run_mode.badge( );
			const bool     remembered =
			    shows( badge, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) && badge.has( reason_t::rules ) &&
			    badge.m_rules == 0 && badge.m_rules_earlier == 1u << interp &&
			    status.find( "earlier in this run: cl_interp was changed from the game's 0.1" ) != std::string::npos;
			rig.m_events.dispatch( cm_reset );
			const bool reset = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// outside as it starts, then set back.
			fakes.set( rig.m_run_mode, "net_fakelag", 100.0f );
			rig.m_events.dispatch( cm_start );
			fakes.set( rig.m_run_mode, "net_fakelag", 0.0f );
			const bool at_start = rig.m_run_mode.badge( ).m_rules_earlier == 1u << rule_index( "net_fakelag" );
			rig.m_events.dispatch( cm_reset );

			if( !( live && remembered && reset && at_start ) )
				std::printf( "  live=%d remembered=%d reset=%d at_start=%d\n", live, remembered, reset, at_start );

			return live && remembered && reset && at_start &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// test mode is not legal for the whole session, and says so.
		bool test_test_mode( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_run_mode.set_test_mode( true );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool tested = rig.m_run_mode.test_mode( ) &&
			                    shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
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
			const bool    pure        = shows( on_release, badge_level_t::legal, "Run \xC2\xB7 legal" ) &&
			                  !on_release.has( reason_t::development_build ) &&
			                  shows( on_dev, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                  on_dev.has( reason_t::development_build ) &&
			                  in_practice.m_level == badge_level_t::practice;

			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_run_mode.set_development_build( true );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );

			return pure && shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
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
			    shows( on, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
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
			rig.m_run_mode.print_status( &collect_line, &status );

			return badges && offered &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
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
			client.print_status( &collect_line, &status );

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

			// refused in Run mode.
			std::string printed;
			const bool  refused = !rig.m_run_mode.allow_development( "p2sr_debug_draw", &collect_line, &printed ) &&
			                     printed == "[p2sr] p2sr_debug_draw is a development command and is off in run mode; "
			                                "switch with Run / Practice in the pause menu\n" &&
			                     shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     rig.m_run_mode.badge( ).has( reason_t::development ) &&
			                     rig.m_run_mode.badge( ).m_reasons ==
			                         ( 1u << static_cast< std::uint32_t >( reason_t::development ) );

			// the next attempt starts afresh.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool fresh = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// practice: it acts, nothing printed.
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			printed.clear( );
			const bool acts = rig.m_run_mode.allow_development( "p2sr_debug_draw", &collect_line, &printed ) &&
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

		// before the engine is up the bridge has no console to give, and this process loads no server plugin.
		bool test_bridge_offline( ) {
			EngineBridge bridge;
			const auto   command = []( const sdk::CCommand& ) {};

			return !bridge.add_command( "p2sr_test_command", "", command ) && !bridge.find_variable( "sv_cheats" ) &&
			       !bridge.server_plugins_loaded( );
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
			client.print_status( &collect_line, &status );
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
			client.print_status( &collect_line, &status );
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
			    !client.feature_active( feature_t::modpacks ) )
				return false;

			std::string status;
			client.print_status( &collect_line, &status );

			// a development build is never legal; a release build (built with P2SR_VERSION) is, with nothing else on.
			const bool development = update_check::dev_build( version( ) );
			const bool legal =
			    status.find( development ? "[p2sr]   badge: Run \xC2\xB7 not legal\n[p2sr]     - Development build"
			                             : "[p2sr]   badge: Run \xC2\xB7 legal\n" ) != std::string::npos;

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
			client.print_status( &collect_line, &status );
			client.shutdown( );

			// a release build's badge only names the mod; a development build is also not legal.
			const char* expected =
			    update_check::dev_build( version( ) )
			        ? "[p2sr]   badge: Run \xC2\xB7 not legal\n[p2sr]     - Unverified mods loaded\n[p2sr]     - "
			          "Development build"
			        : "[p2sr]   badge: Run \xC2\xB7 unverified mods\n[p2sr]     - Unverified mods loaded\n";

			return status.find( expected ) != std::string::npos;
		}

		constexpr test_t tests[]{
		    { "run_mode_badge_texts", &test_badge_texts },
		    { "run_mode_practice_rows", &test_practice_rows },
		    { "run_mode_modpacks_badge", &test_modpacks_badge },
		    { "run_mode_parsing", &test_mode_parsing },
		    { "run_mode_badge_changes", &test_badge_changes },
		    { "run_mode_cheats_allowed", &test_cheats_allowed },
		    { "run_mode_badge_remembers", &test_badge_remembers },
		    { "run_mode_restart_forgets", &test_restart_forgets },
		    { "run_mode_solo_coop_not_remembered", &test_solo_coop_not_remembered },
		    { "run_mode_timer_reads_memory", &test_timer_reads_memory },
		    { "run_mode_command", &test_mode_command },
		    { "run_mode_hud_badge", &test_hud_badge },
		    { "run_mode_screen_badge", &test_screen_badge },
		    { "run_mode_legality_reasons", &test_legality_reasons },
		    { "run_mode_rule_table", &test_rule_table },
		    { "run_mode_rule_limits", &test_rule_limits },
		    { "run_mode_rule_game_value", &test_rule_game_value },
		    { "run_mode_rate_start", &test_rate_start },
		    { "run_mode_tickrate", &test_tickrate },
		    { "run_mode_rules_remembered", &test_rules_remembered },
		    { "run_mode_rules_on_change", &test_rules_on_change },
		    { "run_mode_test_mode", &test_test_mode },
		    { "run_mode_development_build", &test_development_build },
		    { "run_mode_instant_savestates", &test_instant_savestates },
		    { "run_mode_instant_default", &test_instant_default },
		    { "run_mode_development_refused", &test_development_refused },
		    { "run_mode_bridge_offline", &test_bridge_offline },
		    { "run_mode_client", &test_client_modes },
		    { "run_mode_client_mods", &test_client_mods },
		};
	}

	test_table_t run_mode_tests( ) noexcept {
		return make_table( tests );
	}
}
