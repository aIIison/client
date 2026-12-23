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
		using namespace run_mode;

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
		con_var_t variable( const char* name, const char* value, float number ) {
			return { { name, "", 0 }, nullptr, nullptr, value, nullptr, 0, number, static_cast< int >( number ) };
		}

		// every badge text, and the reasons behind it.
		bool test_badge_texts( ) {
			const feature_flags_t available = all_available( );
			feature_values_t      values{ };
			const game_setup_t    clean{ };

			const badge_t legal = make_badge( run_mode_t::run, values, available, false, false, clean );
			const badge_t mods  = make_badge( run_mode_t::run, values, available, true, false, clean );

			// no row is pending approval (the modpacks too since #1455), so
			// nothing here says "fixes not verified".
			const badge_t    practice = make_badge( run_mode_t::practice, values, available, true, false, clean );
			feature_values_t dxvk_only{ };
			dxvk_only[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] = 1;

			const badge_t dxvk = make_badge( run_mode_t::run, dxvk_only, available, false, false, clean );
			if( !shows( dxvk, badge_level_t::legal, "Run \xC2\xB7 legal" ) ||
			    !shows( legal, badge_level_t::legal, "Run \xC2\xB7 legal" ) || legal.m_reasons != 0 ||
			    !shows( mods, badge_level_t::unverified, "Run \xC2\xB7 unverified mods" ) ||
			    !mods.has( reason_t::mods ) || mods.has( reason_t::fixes ) ||
			    !shows( practice, badge_level_t::practice, "Practice" ) || !practice.has( reason_t::practice ) ||
			    !practice.has( reason_t::mods ) )
				return false;

			// no shadows on the portal gun is allowed (#769).
			values[ static_cast< std::size_t >( feature_t::no_viewmodel_shadow ) ] = 1;

			if( !shows( make_badge( run_mode_t::run, values, available, false, false, clean ), badge_level_t::legal,
			            "Run \xC2\xB7 legal" ) )
				return false;

			// the game's own settings (the default chosen on #96).
			values.fill( 0 );
			const badge_t plugins   = make_badge( run_mode_t::run, values, available, false, false,
			                                      { false, false, true, false } );
			const badge_t cheats    = make_badge( run_mode_t::run, values, available, true, false,
			                                      { true, false, true, false } );
			const badge_t timescale = make_badge( run_mode_t::run, values, available, false, false,
			                                      { false, true, false, false } );
			const badge_t unknown   = make_badge( run_mode_t::run, values, available, false, false,
			                                      { false, false, false, true } );
			const badge_t cheating  = make_badge( run_mode_t::practice, values, available, false, false,
			                                      { true, false, false, false } );

			if( !shows( plugins, badge_level_t::unverified, "Run \xC2\xB7 unverified plugins" ) ||
			    !shows( cheats, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) ||
			    !cheats.has( reason_t::cheats ) || !cheats.has( reason_t::plugins ) || !cheats.has( reason_t::mods ) ||
			    !shows( timescale, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) ||
			    !timescale.has( reason_t::timescale ) ||
			    !shows( unknown, badge_level_t::unverified, "Run \xC2\xB7 unverified" ) ||
			    !unknown.has( reason_t::game_unknown ) || !shows( cheating, badge_level_t::practice, "Practice" ) ||
			    !cheating.has( reason_t::cheats ) )
				return false;

			// set back, but on earlier in the run: still not legal, with its
			// own reason; on now, the live reason alone.
			const badge_t earlier = make_badge( run_mode_t::run, values, available, false, false,
			                                    { false, false, false, false, true, true } );
			const badge_t again   = make_badge( run_mode_t::run, values, available, false, false,
			                                    { true, false, false, false, true, false } );

			if( !shows( earlier, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) ||
			    !earlier.has( reason_t::cheats_earlier ) || !earlier.has( reason_t::timescale_earlier ) ||
			    earlier.has( reason_t::cheats ) || counting_reasons( earlier.m_reasons ) != earlier.m_reasons ||
			    !again.has( reason_t::cheats ) || again.has( reason_t::cheats_earlier ) ||
			    std::strcmp( reason_text( reason_t::cheats_earlier ), "sv_cheats was on in this run" ) != 0 )
				return false;

			return std::strcmp( reason_text( reason_t::fixes ), "Unverified fixes on" ) == 0 &&
			       std::strcmp( reason_text( reason_t::mods ), "Unverified mods loaded" ) == 0 &&
			       same_badge( legal, make_badge( run_mode_t::run, values, available, false, false, clean ) ) &&
			       !same_badge( legal, mods );
		}

		// every practice_only row is off in run mode and on in practice, so
		// none of them can make a run's badge say practice.
		bool test_practice_rows( ) {
			const feature_flags_t available = all_available( );
			feature_values_t      values{ };
			std::size_t           rows{ };

			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( feature_table[ index ].m_run_status != run_status_t::practice_only )
					continue;

				const auto which = static_cast< feature_t >( index );
				if( feature_active( which, 1, true, run_mode_t::run ) ||
				    !feature_active( which, 1, true, run_mode_t::practice ) )
					return false;

				values[ index ] = 1;
				++rows;
			}

			// modpacks left these rows for runs (#415); custom EHM joined them
			// (#547), the recorded partner (#797), the funnel into portals
			// (#1059).
			return rows == 10 && strictest_run_status( values, available, run_mode_t::run ) == run_status_t::allowed &&
			       shows( make_badge( run_mode_t::run, values, available, false, false, { } ), badge_level_t::legal,
			              "Run \xC2\xB7 legal" );
		}

		// modpacks count only by what is mounted (#464): allowed ones leave
		// the run legal; one Run mode doesn't allow, mounted, makes it
		// unverified with its own reason, and the run still counts (#1455).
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

			// one Run mode doesn't allow mounted: unverified, its own reason,
			// not the fixes', and the attempt still counts. the same while the
			// row is off and waits to take it out. the run status follows the
			// rows only.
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
			run_mode_t mode     = run_mode_t::run;
			const bool practice = parse_mode( "practice", mode ) && mode == run_mode_t::practice;
			const bool run      = parse_mode( "run", mode ) && mode == run_mode_t::run;

			return practice && run && !parse_mode( "Practice", mode ) && !parse_mode( "", mode ) &&
			       !parse_mode( nullptr, mode ) && mode == run_mode_t::run &&
			       !require_practice( run_mode_t::run, "noclip" ) && require_practice( run_mode_t::practice, "noclip" );
		}

		// stands in for the client: p2sr_mode's switch comes back through
		// update( ), and every badge handed out is counted.
		struct run_rig_t {
			Events           m_events;
			RunMode          m_run_mode;
			feature_values_t m_values{ };
			feature_flags_t  m_available{ all_available( ) };
			std::size_t      m_badges{ };
			game_state_t     m_state{ };
			std::uint64_t    m_frame{ };

			bool install( ) {
				RunMode::sources_t sources{ };
				sources.m_events   = &m_events;
				sources.m_context  = this;
				sources.m_set_mode = []( void* context, run_mode_t mode ) {
					auto& rig = *static_cast< run_rig_t* >( context );
					rig.m_run_mode.update( mode, rig.m_values, rig.m_available );
				};

				sources.m_badge = []( void* context, const badge_t& ) {
					++static_cast< run_rig_t* >( context )->m_badges;
				};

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

		// the badge goes out only when it changes, and sv_cheats and
		// host_timescale are read on a low-rate check, never formatted.
		bool test_badge_changes( ) {
			run_rig_t rig;

			if( !rig.install( ) || rig.m_badges != 1 ||
			    !shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" ) )
				return false;

			// the same setup again hands nothing out.
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );

			if( rig.m_badges != 1 )
				return false;

			// a native mod.
			bool mods = true;
			rig.m_run_mode.set_mods_source( []( void* context ) { return *static_cast< bool* >( context ); }, &mods );
			const bool unverified = rig.m_badges == 2 && rig.m_run_mode.badge( ).has( reason_t::mods );
			mods                  = false;
			rig.m_run_mode.set_mods_source( nullptr, nullptr );

			// the game's settings: nothing changes, nothing goes out.
			con_var_t cheats    = variable( "sv_cheats", "0", 0.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			const std::size_t before = rig.m_badges;
			rig.frames( 10 * RunMode::check_interval_frames );
			const bool quiet = before == 3 && rig.m_badges == before;

			// sv_cheats 1 shows within one check, once.
			cheats.m_integer = 1;
			rig.frames( RunMode::check_interval_frames );
			const bool cheating = rig.m_badges == before + 1 &&
			                      shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" );
			rig.frames( 5 * RunMode::check_interval_frames );
			const bool once   = rig.m_badges == before + 1;
			cheats.m_integer  = 0;
			timescale.m_float = 0.5f;
			rig.frames( RunMode::check_interval_frames );
			const bool slowed = rig.m_run_mode.badge( ).has( reason_t::timescale ) &&
			                    !rig.m_run_mode.badge( ).has( reason_t::cheats );
			timescale.m_float = 1.0f;
			rig.frames( RunMode::check_interval_frames );
			const bool back = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// a plugin, and settings that can't be read.
			rig.m_run_mode.set_plugins( true );
			const bool plugins = shows( rig.m_run_mode.badge( ), badge_level_t::unverified,
			                            "Run \xC2\xB7 unverified plugins" );
			rig.m_run_mode.set_plugins( false );

			// a modpack Run mode doesn't allow mounted and taken out again: one
			// badge each way (#464, #1013), and p2sr_status names it.
			const std::size_t unmounted = rig.m_badges;
			rig.m_run_mode.set_unapproved_modpack( "textures" );
			rig.m_run_mode.set_unapproved_modpack( "textures" );
			std::string status;
			rig.m_run_mode.print_status(
			    []( void* context, const char* line ) { *static_cast< std::string* >( context ) += line; }, &status );
			const bool modpacks = rig.m_badges == unmounted + 1 &&
			                      shows( rig.m_run_mode.badge( ), badge_level_t::unverified,
			                             "Run \xC2\xB7 unverified modpack" ) &&
			                      status.find( "isn't approved: textures" ) != std::string::npos;
			rig.m_run_mode.set_unapproved_modpack( { } );
			const bool unmount = rig.m_badges == unmounted + 2 &&
			                     shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
			rig.m_run_mode.watch( nullptr, &timescale );
			const bool unknown = rig.m_run_mode.badge( ).has( reason_t::game_unknown );
			rig.m_run_mode.watch( &cheats, &timescale );

			// what the frame path costs with nothing changing.
			constexpr std::uint32_t frames = 200000;
			const std::size_t       idle   = rig.m_badges;
			const auto              begin  = std::chrono::steady_clock::now( );
			rig.frames( frames );
			const double nanoseconds =
			    std::chrono::duration< double, std::nano >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  run mode frame: %.1f ns per frame (event dispatch included)\n", nanoseconds );

			return unverified && quiet && cheating && once && slowed && back && plugins && modpacks && unmount &&
			       unknown && rig.m_badges == idle && nanoseconds < 1000.0;
		}

		// #401: while the run's category allows sv_cheats (Solo Co-op), it
		// doesn't count against the badge; asked only while sv_cheats is on.
		bool test_cheats_allowed( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "1", 1.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			cheats.m_integer    = 1;
			struct allow_t {
				bool          m_allowed{ true };
				std::uint32_t m_asked{ };
			} allow;
			rig.m_run_mode.set_cheats_source(
			    []( void* context ) {
				    auto& self = *static_cast< allow_t* >( context );
				    ++self.m_asked;

				    return self.m_allowed;
			    },
			    &allow );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.frames( RunMode::check_interval_frames );
			const bool solo = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" ) &&
			                  allow.m_asked > 0;

			// out of the Solo Co-op run, the same sv_cheats isn't legal.
			allow.m_allowed = false;
			rig.frames( RunMode::check_interval_frames );
			const bool other = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" );

			// sv_cheats off: never asked.
			cheats.m_integer = 0;
			rig.frames( RunMode::check_interval_frames );
			const std::uint32_t asked = allow.m_asked;
			rig.frames( 10 * RunMode::check_interval_frames );

			return solo && other && allow.m_asked == asked &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// sv_cheats or host_timescale on at any point of an attempt or a run
		// keep the badge not legal after they are set back, until the attempt
		// resets or starts again, a map loads outside a run, or the mode
		// switches. outside a run, and on a loading screen, the badge is live.
		bool test_badge_remembers( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "0", 0.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );
			const badge_t& badge     = rig.m_run_mode.badge( );
			const auto     legal     = [ & ]( ) { return shows( badge, badge_level_t::legal, "Run \xC2\xB7 legal" ); };
			const auto     not_legal = [ & ]( ) {
                return shows( badge, badge_level_t::not_legal, "Run \xC2\xB7 not legal" );
			};

			// on for one frame, then back as it was.
			const auto blink = [ & ]( con_var_t& variable ) {
				const con_var_t before = variable;
				variable.m_integer     = before.m_integer == 0 ? 1 : 0;
				variable.m_float       = before.m_float == 1.0f ? 0.5f : 1.0f;
				rig.frames( 1 );
				variable = before;
				rig.frames( 3 );
			};

			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };

			// no attempt going: nothing to remember.
			blink( cheats );
			const bool live = legal( );

			// on and off in an attempt; a reset forgets it.
			rig.m_events.dispatch( cm_start );
			blink( cheats );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool remembered = not_legal( ) && badge.has( reason_t::cheats_earlier ) &&
			                        !badge.has( reason_t::cheats ) && counting_reasons( badge.m_reasons ) != 0 &&
			                        status.find( "sv_cheats was on in this run" ) != std::string::npos;
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const bool reset = legal( );

			// a finish keeps it, as the finish panel says; the next start forgets it.
			rig.m_events.dispatch( cm_start );
			blink( timescale );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, 1.0f / 60.0f, 100.0 / 60.0 } );
			const bool finished = not_legal( ) && badge.has( reason_t::timescale_earlier );
			rig.m_events.dispatch( cm_start );
			const bool started = legal( );

			// a map loaded after a finish forgets it.
			blink( cheats );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::challenge_mode, 100, 1.0f / 60.0f, 100.0 / 60.0 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro4" } );
			const bool loaded = legal( );

			// a fullgame run keeps it across its loads; a loading screen's
			// frames aren't remembered.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			rig.m_state.m_loading = true;
			blink( cheats );
			const bool loading    = legal( );
			rig.m_state.m_loading = false;
			blink( cheats );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			const bool across = not_legal( ) && badge.has( reason_t::cheats_earlier );

			// a mode switch forgets it.
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool switched = legal( );

			if( !( live && remembered && reset && finished && started && loaded && loading && across && switched ) )
				std::printf( "  live=%d remembered=%d reset=%d finished=%d started=%d loaded=%d loading=%d across=%d "
				             "switched=%d\n",
				             live, remembered, reset, finished, started, loaded, loading, across, switched );

			return live && remembered && reset && finished && started && loaded && loading && across && switched;
		}

		// Practice's sv_cheats goes off a frame after the switch to Run, so the
		// attempt going on is marked; the restart's new attempt isn't, even
		// with a fullgame run going (#1639).
		bool test_restart_forgets( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "0", 0.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );
			const badge_t&            badge = rig.m_run_mode.badge( );
			const timer_start_event_t cm_start{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 };
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 0 } );
			rig.m_events.dispatch( cm_start );
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			cheats.m_integer = 1;
			rig.frames( 3 );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			rig.frames( 1 );
			cheats.m_integer = 0;
			rig.frames( 3 );
			const bool marked = badge.has( reason_t::cheats_earlier ) && !badge.has( reason_t::cheats );

			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			const bool waits = badge.has( reason_t::cheats_earlier );
			rig.m_events.dispatch( cm_start );

			return marked && waits && shows( badge, badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// a Solo Co-op run keeps sv_cheats on (#401): its run remembers
		// nothing, even when the allowance can't be told for a moment on a
		// loading screen.
		bool test_solo_coop_not_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "1", 1.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			bool      allowed   = true;
			rig.m_run_mode.set_cheats_source( []( void* context ) { return *static_cast< bool* >( context ); },
			                                  &allowed );
			rig.m_run_mode.watch( &cheats, &timescale );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "mp_coop_doors" );
			rig.m_events.dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, "mp_coop_start", "fullgame:coop_solo", 0 } );
			rig.frames( 3 );
			const bool solo = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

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
			const bool loads = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// cheats off: nothing was remembered.
			cheats.m_integer = 0;
			rig.frames( 3 );

			return solo && loads && shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// the cm timer reads the badge: an attempt with sv_cheats on and off
		// again isn't stored, and the next attempt, started straight after
		// the finish, isn't marked by what the last one had.
		bool test_timer_reads_memory( ) {
			const TempFolder temp{ "run_mode_timer" };
			run_rig_t        rig;
			Store            store;
			timer::Timer     timer;

			if( !rig.install( ) || !store.open( temp.path( ) ) )
				return false;

			timer::timer_sources_t sources{ &rig.m_events, &store, nullptr };
			sources.m_not_legal = []( void* context ) {
				return counting_reasons( static_cast< const RunMode* >( context )->badge( ).m_reasons );
			};

			sources.m_context = &rig.m_run_mode;

			if( !timer.install( sources ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "0", 0.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			rig.m_state.m_interval_per_tick = 1.0f / 60.0f;
			rig.m_state.m_challenge_mode    = true;
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "%s", "sp_a1_intro3" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );

			rig.m_events.dispatch( cm_timer_start_event_t{ 100 } );
			cheats.m_integer = 1;
			rig.frames( 1 );
			cheats.m_integer = 0;
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 300, 200, true } );
			const bool cheated = timer.state( ) == timer::timer_state_t::finished && !timer.counts( ) &&
			                     !timer.saved( ) &&
			                     shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" );

			rig.m_events.dispatch( cm_timer_start_event_t{ 400 } );
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 200, true } );
			const bool clean = timer.counts( ) && timer.saved( ) &&
			                   shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
			timer.remove( );
			store.close( );

			return cheated && clean;
		}

		// p2sr_mode switches and prints the mode and the badge; anything
		// else prints the usage.
		bool test_mode_command( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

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

			const std::uint64_t before = hud.pushes( );
			hud.set_badge( "Run \xC2\xB7 legal", run_mode::badge_level_t::legal );
			hud.set_badge( "Run \xC2\xB7 legal", run_mode::badge_level_t::legal );
			const bool once = hud.pushes( ) == before + 2 &&
			                  std::strcmp( hud.status_text( ), "Run \xC2\xB7 legal" ) == 0;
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

		// a screen's run badge carries its level's class for the template
		// (theme/run_badge.rml), and says it changed only when the text or
		// the level did.
		bool test_screen_badge( ) {
			const bool classes = std::strcmp( level_class( badge_level_t::legal ), "legal" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::unverified ), "unverified" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::not_legal ), "not-legal" ) == 0 &&
			                     std::strcmp( level_class( badge_level_t::practice ), "practice" ) == 0;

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

		// test mode, a development command and a setting outside the rules
		// each make the badge not legal (#978); only test mode leaves an
		// attempt counting, since it never reaches the boards anyway.
		bool test_legality_reasons( ) {
			const feature_flags_t  available = all_available( );
			const feature_values_t values{ };
			game_setup_t           test{ };
			test.m_test_mode = true;
			game_setup_t development{ };
			development.m_development = true;
			game_setup_t rules_broken{ };
			rules_broken.m_rules   = 1u;
			const badge_t tested   = make_badge( run_mode_t::run, values, available, false, false, test );
			const badge_t used     = make_badge( run_mode_t::run, values, available, false, false, development );
			const badge_t outside  = make_badge( run_mode_t::run, values, available, false, false, rules_broken );
			const badge_t practice = make_badge( run_mode_t::practice, values, available, false, false, test );

			return shows( tested, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			       tested.has( reason_t::test_mode ) &&
			       tested.m_reasons == ( 1u << static_cast< std::uint32_t >( reason_t::test_mode ) ) &&
			       counting_reasons( tested.m_reasons ) == 0 &&
			       shows( used, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			       used.has( reason_t::development ) && counting_reasons( used.m_reasons ) == used.m_reasons &&
			       shows( outside, badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			       outside.has( reason_t::rules ) && outside.m_rules == 1u &&
			       counting_reasons( outside.m_reasons ) == outside.m_reasons &&
			       shows( practice, badge_level_t::practice, "Practice" ) &&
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

		// every row of the table (#992), with one value it allows and one it
		// doesn't, read with no start value; the table must name each row.
		bool test_rule_table( ) {
			const float nan      = std::nanf( "" );
			const float infinity = std::numeric_limits< float >::infinity( );
			struct row_t {
				const char* m_name;
				float       m_inside;
				float       m_outside;
			} rows[]{
			    { "fps_max", 999.0f, 1000.0f },
			    { "cl_fov", 90.0f, 150.0f },
			    { "cl_forwardspeed", 175.0f, 400.0f },
			    { "cl_backspeed", 0.0f, -1.0f },
			    { "cl_sidespeed", 175.0f, 175.5f },
			    { "cl_mouselook", 1.0f, 0.5f },
			    { "cl_showpos", 0.0f, 2.0f },
			    { "developer", 1.0f, 2.0f },
			    { "mat_fullbright", 0.0f, 2.0f },
			    { "sensitivity", 2.5f, nan },
			    { "cl_yawspeed", 210.0f, infinity },
			    { "cl_pitchspeed", 225.0f, -infinity },
			    { "m_yaw", 0.022f, nan },
			    { "m_pitch", -0.022f, infinity },
			    { "m_forward", 1.0f, nan },
			    { "m_side", 0.8f, nan },
			    { "zoom_sensitivity_ratio", 0.5f, nan },
			    { "cl_anglespeedkey", 0.67f, infinity },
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
			static_assert( sizeof( rows ) / sizeof( rows[ 0 ] ) == rule_count, "a row for every rule" );

			for( const row_t& row : rows ) {
				const std::size_t index = rule_index( row.m_name );
				if( index == rule_count || !inside_rule( rules[ index ], row.m_inside, nan ) ||
				    inside_rule( rules[ index ], row.m_outside, nan ) ) {
					std::printf( "  %s\n", row.m_name );
					return false;
				}
			}

			return true;
		}

		// the rules' limits as the client reads them: the nearest allowed
		// value, the texts, and which rows rules_broken( ) names.
		bool test_rule_limits( ) {
			const std::size_t fps    = rule_index( "fps_max" );
			const std::size_t fov    = rule_index( "cl_fov" );
			const std::size_t look   = rule_index( "cl_mouselook" );
			const std::size_t ratio  = rule_index( "cl_interp_ratio" );
			const std::size_t sense  = rule_index( "sensitivity" );
			const std::size_t interp = rule_index( "cl_interp" );
			const float       nan    = std::nanf( "" );

			if( fps == rule_count || fov == rule_count || look == rule_count || ratio == rule_count ||
			    sense == rule_count || interp == rule_count )
				return false;

			const bool limits = inside_rule( rules[ fps ], 30.0f, nan ) && !inside_rule( rules[ fps ], 0.0f, nan ) &&
			                    !inside_rule( rules[ fov ], 44.0f, nan ) && !inside_rule( rules[ fps ], nan, nan ) &&
			                    fixable( rules[ fps ] ) && fixable( rules[ interp ] ) &&
			                    !fixable( rules[ tickrate_rule( ) ] );
			const bool nearest = nearest_allowed( rules[ fps ], 1000.0f, nan ) == 999.0f &&
			                     nearest_allowed( rules[ fps ], 0.0f, nan ) == 30.0f &&
			                     nearest_allowed( rules[ fov ], 150.0f, nan ) == 140.0f &&
			                     nearest_allowed( rules[ look ], 0.4f, nan ) == 0.0f &&
			                     nearest_allowed( rules[ fps ], nan, nan ) == 30.0f &&
			                     nearest_allowed( rules[ sense ], nan, nan ) == 3.0f &&
			                     nearest_allowed( rules[ interp ], 0.0f, nan ) == 0.1f &&
			                     // the pre-run check's button: the best value where there is one.
			                     fix_value( rules[ fps ], 0.0f, nan ) == 999.0f &&
			                     fix_value( rules[ fps ], 1000.0f, nan ) == 999.0f &&
			                     fix_value( rules[ fov ], 150.0f, nan ) == 140.0f &&
			                     fix_value( rules[ look ], 0.4f, nan ) == 1.0f &&
			                     fix_value( rules[ sense ], nan, nan ) == 3.0f;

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
			const bool texts =
			    std::strcmp( fps_text, "fps_max is outside the rules (allowed 30\xE2\x80\x93"
			                           "999)" ) == 0 &&
			    std::strcmp( fov_text, "cl_fov is outside the rules (allowed 45\xE2\x80\x93"
			                           "140)" ) == 0 &&
			    std::strcmp( sense_text, "sensitivity isn't a number (the rules ban NaN and infinite values)" ) == 0 &&
			    std::strcmp( interp_text, "cl_interp was changed from the game's 0.1 (the rules ban changing it)" ) ==
			        0 &&
			    std::strcmp( tick_text, "the tickrate isn't the game's 60 (the rules ban changing it)" ) == 0 &&
			    std::strcmp( look_text, "0 or 1" ) == 0 && std::strcmp( ratio_text, "2" ) == 0;

			std::array< float, rule_count > values{ };
			std::array< float, rule_count > starts{ };
			std::array< bool, rule_count >  known{ };
			starts.fill( nan );

			for( std::size_t index = 0; index < rule_count; ++index )
				values[ index ] = inside_value( rules[ index ] );

			values[ fps ]                = 1000.0f;
			values[ fov ]                = 150.0f;
			known[ fps ]                 = true;
			const std::uint32_t only_fps = rules_broken( values.data( ), known.data( ), starts.data( ) );
			known.fill( true );
			const std::uint32_t both = rules_broken( values.data( ), known.data( ), starts.data( ) );
			const std::uint32_t none = rules_broken( values.data( ), known.data( ), nullptr );

			if( !( limits && nearest && texts ) )
				std::printf( "  limits=%d nearest=%d texts=%d\n", limits, nearest, texts );

			return limits && nearest && texts && only_fps == 1u << fps && both == ( ( 1u << fps ) | ( 1u << fov ) ) &&
			       none == 0;
		}

		// rate is the game's own (#992): the engine's 10000, or the value it
		// had as the game started when that lies in the engine's 1000 to
		// 30000 (Steam's own setting gives 30000); any other value, and a
		// start value outside, read as changed. the fix sets it back.
		bool test_rule_game_value( ) {
			const rule_t& rate   = rules[ rule_index( "rate" ) ];
			const float   nan    = std::nanf( "" );
			const bool    values = game_value( rate, nan ) == 10000.0f && game_value( rate, 30000.0f ) == 30000.0f &&
			                    game_value( rate, 50000.0f ) == 10000.0f && game_value( rate, 500.0f ) == 10000.0f;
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

		// the rules' settings are read when they are handed in, when one is
		// set and when Run mode begins, never per frame; p2sr_status names
		// each one outside the rules.
		bool test_rules_on_change( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			con_var_t cheats    = variable( "sv_cheats", "0", 0.0f );
			con_var_t timescale = variable( "host_timescale", "1", 1.0f );
			rig.m_run_mode.watch( &cheats, &timescale );
			std::vector< con_var_t > fakes;
			fakes.reserve( rule_count );
			std::array< const con_var_t*, rule_count > watched{ };

			for( std::size_t index = 0; index < rule_count; ++index ) {
				fakes.push_back( variable( rules[ index ].m_name, "", inside_value( rules[ index ] ) ) );
				watched[ index ] = &fakes.back( );
			}

			const std::size_t fps = rule_index( "fps_max" );
			const std::size_t fov = rule_index( "cl_fov" );
			fakes[ fps ].m_float  = 1000.0f;
			rig.m_run_mode.watch_rules( watched.data( ) );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool outside = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     rig.m_run_mode.badge( ).has( reason_t::rules ) &&
			                     rig.m_run_mode.rule_value( fps ) == 1000.0f &&
			                     status.find( "[p2sr]     - fps_max is outside the rules (allowed 30\xE2\x80\x93"
			                                  "999)\n" ) != std::string::npos;

			// set back without telling: the frames don't read it.
			fakes[ fps ].m_float = 999.0f;
			rig.frames( 10 );
			const bool not_per_frame = rig.m_run_mode.badge( ).has( reason_t::rules );

			// another variable changing reads nothing either.
			rig.m_run_mode.variable_changed( &cheats );
			const bool others = rig.m_run_mode.badge( ).has( reason_t::rules );
			rig.m_run_mode.variable_changed( &fakes[ fps ] );
			const bool back = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// cl_fov 150, then Run mode beginning reads it again.
			fakes[ fov ].m_float = 150.0f;
			rig.m_run_mode.variable_changed( &fakes[ fov ] );
			status.clear( );
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool fov_named = status.find( "cl_fov is outside the rules (allowed 45\xE2\x80\x93"
			                                    "140)" ) != std::string::npos &&
			                       status.find( "fps_max" ) == std::string::npos;
			rig.m_run_mode.update( run_mode_t::practice, rig.m_values, rig.m_available );
			fakes[ fov ].m_float = 90.0f;
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool run_start = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			return outside && not_per_frame && others && back && fov_named && run_start;
		}

		// fake variables for every rule, each at a value it allows.
		struct rule_fakes_t {
			std::vector< con_var_t >                   m_fakes;
			std::array< const con_var_t*, rule_count > m_watched{ };

			rule_fakes_t( ) {
				m_fakes.reserve( rule_count );

				for( std::size_t index = 0; index < rule_count; ++index ) {
					m_fakes.push_back( variable( rules[ index ].m_name, "", inside_value( rules[ index ] ) ) );
					m_watched[ index ] = &m_fakes.back( );
				}
			}

			// sets one and tells the run mode, as the console's change callback does.
			void set( RunMode& run_mode, const char* name, float value ) {
				con_var_t& fake = m_fakes[ rule_index( name ) ];
				fake.m_float    = value;
				run_mode.variable_changed( &fake );
			}
		};

		// rate as the game starts it (30000 from Steam's setting) is the
		// game's own; 50000 isn't, and neither is cl_cmdrate 100. setting
		// them back clears the reason.
		bool test_rate_start( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rule_fakes_t fakes;
			fakes.m_fakes[ rule_index( "rate" ) ].m_float = 30000.0f;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			const bool started = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" ) &&
			                     rig.m_run_mode.rule_start( rule_index( "rate" ) ) == 30000.0f;

			fakes.set( rig.m_run_mode, "rate", 50000.0f );
			std::string status;
			rig.m_run_mode.print_status( &collect_line, &status );
			const bool changed = shows( rig.m_run_mode.badge( ), badge_level_t::not_legal, "Run \xC2\xB7 not legal" ) &&
			                     status.find( "rate was changed from the game's 30000 (the rules ban changing it)" ) !=
			                         std::string::npos;
			fakes.set( rig.m_run_mode, "rate", 30000.0f );
			const bool back = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			fakes.set( rig.m_run_mode, "cl_cmdrate", 100.0f );
			const bool commands = rig.m_run_mode.badge( ).m_rules == 1u << rule_index( "cl_cmdrate" );
			fakes.set( rig.m_run_mode, "cl_cmdrate", 30.0f );

			return started && changed && back && commands &&
			       shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );
		}

		// the tickrate is read as a map comes in, never per frame (#992).
		bool test_tickrate( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_state.m_interval_per_tick = 1.0f / 60.0f;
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
			rig.m_state.m_interval_per_tick = 1.0f / 60.0f;
			rig.frames( 10 );
			const bool not_per_frame = rig.m_run_mode.badge( ).has( reason_t::rules );

			return normal && changed && not_per_frame;
		}

		// a setting outside the rules while an attempt is played keeps
		// marking it once set back, like sv_cheats (#992); a reset forgets
		// it. one outside as the attempt starts counts too.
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

		// a development build is never legal in Run mode and says why; a
		// release build and practice mode are unchanged (#1055).
		bool test_development_build( ) {
			feature_values_t values{ };
			feature_flags_t  available{ };
			available.fill( true );
			game_setup_t release{ };
			game_setup_t development{ };
			development.m_development_build = true;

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

		// a session started with instant savestates is never legal, in the
		// counting reasons (no attempt saved, nothing uploaded), and the badge
		// offers the restart that drops them; one without them offers the
		// restart that adds them for one game wherever the client can
		// restart, with no setting asked (#1019, #1218).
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

		// a default start has none of instant savestates' hooks, and
		// p2sr_status says so; they are no setting (#1218).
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

		// a development command in Run mode prints its line, does nothing
		// and marks the attempt; in practice it acts. one left on from
		// practice marks Run mode as it begins.
		bool test_development_refused( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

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
			rig.m_run_mode.set_development_source( []( void* context ) { return *static_cast< bool* >( context ); },
			                                       &on );
			rig.m_run_mode.update( run_mode_t::run, rig.m_values, rig.m_available );
			const bool left_on = rig.m_run_mode.badge( ).has( reason_t::development );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool still = rig.m_run_mode.badge( ).has( reason_t::development );
			on               = false;
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 0 } );
			const bool off = !rig.m_run_mode.badge( ).has( reason_t::development );

			return refused && fresh && acts && left_on && still && off;
		}

		// before the engine is up the bridge has no console to give, and this
		// process loads no server plugin.
		bool test_bridge_offline( ) {
			EngineBridge bridge;
			const auto   command = []( const sdk::CCommand& ) {};

			return !bridge.add_command( "p2sr_test_command", "", command ) && !bridge.find_variable( "sv_cheats" ) &&
			       !bridge.server_plugins_loaded( );
		}

		// the client starts in run mode every time, p2sr_status lists the
		// badge, and an attempt that touched practice is never stored (#326).
		bool test_client_modes( ) {
			const TempFolder temp{ "run_mode" };
			const char*      map = "sp_a1_intro3";
			Client           client;

			// modpacks are on by default and are allowed (#1455), and no
			// modpack is mounted, so they leave the badge alone (#464).
			if( !client.startup( { temp.path( ), false, false } ) || client.mode( ) != run_mode_t::run ||
			    !client.feature_active( feature_t::modpacks ) )
				return false;

			std::string status;
			client.print_status( &collect_line, &status );

			// a development build is never legal (#1055); a release build (a
			// tag's, built with P2SR_VERSION) is, with nothing else on.
			const bool development = update_check::is_dev_build( version( ) );
			const bool legal =
			    status.find( development ? "[p2sr]   badge: Run \xC2\xB7 not legal\n[p2sr]     - Development build"
			                             : "[p2sr]   badge: Run \xC2\xB7 legal\n" ) != std::string::npos;

			// an attempt that switches to practice and back finishes fast but
			// isn't stored. no frame yet: run mode hasn't looked for the game's
			// settings, so the badge stays legal.
			Events& events = client.events( );
			events.dispatch( map_loaded_event_t{ map } );
			events.dispatch( level_start_event_t{ map, 0 } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			client.set_mode( run_mode_t::practice );
			status.clear( );
			client.print_status( &collect_line, &status );
			const bool practice = status.find( "[p2sr]   badge: Practice\n[p2sr]     - Practice mode" ) !=
			                      std::string::npos;
			client.set_mode( run_mode_t::run );
			events.dispatch( cm_timer_stop_event_t{ 400, 300, true } );

			// the next attempt is slower, stays in run mode and is the PB.
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			events.dispatch( cm_timer_stop_event_t{ 1500, 500, true } );

			// the first frame: this process has no game, so sv_cheats can't be
			// read and legality is unknown. a faster attempt isn't stored.
			game_state_t state{ };
			state.m_interval_per_tick = 1.0f / 60.0f;
			state.m_challenge_mode    = true;
			std::snprintf( state.m_map, sizeof( state.m_map ), "%s", map );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			events.dispatch( cm_timer_stop_event_t{ 2200, 200, true } );
			status.clear( );
			client.print_status( &collect_line, &status );
			const bool unknown = status.find( "sv_cheats or host_timescale can't be read" ) != std::string::npos &&
			                     status.find( "this attempt: sv_cheats and host_timescale couldn't be read" ) !=
			                         std::string::npos;

			client.set_mode( run_mode_t::practice );
			client.shutdown( );
			const bool restarted = client.startup( { temp.path( ), false, false } ) &&
			                       client.mode( ) == run_mode_t::run;
			client.shutdown( );

			Store           store;
			chamber_stats_t stats{ };
			const bool      recorded = store.open( temp.path( ) ) && store.chamber( map, timer::cm_category, stats ) &&
			                      stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 500;
			store.close( );

			return legal && practice && unknown && restarted && recorded;
		}

		// a native mod loaded by the client turns the badge to "unverified mods".
		bool test_client_mods( ) {
			namespace fs = std::filesystem;
			const TempFolder temp{ "run_mode_mods" };
			const fs::path   target  = fs::u8path( temp.file( "mods/test_mod" ) );
			const fs::path   library = fs::u8path( P2SR_TEST_MOD_LIBRARY );
			std::error_code  error;
			fs::create_directories( target, error );

			for( const char* file : { "mod.json", "panel.rml", "counter.rml" } )
				fs::copy_file( fs::u8path( P2SR_TEST_MOD_FOLDER ) / file, target / file,
				               fs::copy_options::overwrite_existing, error );

			fs::copy_file( library, target / library.filename( ), fs::copy_options::overwrite_existing, error );

			// no modpack is mounted: the mod is the only reason (#464).
			Client client;

			if( error || !client.startup( { temp.path( ), false, false } ) )
				return false;

			std::string status;
			client.print_status( &collect_line, &status );
			client.shutdown( );

			// a release build's badge only names the mod; a development build is also not legal (#1055).
			const char* expected =
			    update_check::is_dev_build( version( ) )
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
