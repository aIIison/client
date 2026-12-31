// what the cm timer keeps of the run badge: whether the attempt counts, and whether it may be submitted.

#include "board_submit/submit_rules.h"
#include "events.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "run_mode_test_support.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace p2sr::tests {
	namespace {
		std::uint32_t attempt_reasons( void* context ) {
			return static_cast< const RunMode* >( context )->reasons( timer_kind_t::challenge_mode );
		}

		// a chamber whose cm timer asks run mode.
		struct chamber_rig_t : run_rig_t {
			explicit chamber_rig_t( const char* folder ) : m_folder( folder ) {
			}

			TempFolder   m_folder;
			Store        m_store;
			timer::Timer m_timer;
			sdk::ConVar  m_cheats{ variable( "sv_cheats", "0", 0.0f ) };
			sdk::ConVar  m_timescale{ variable( "host_timescale", "1", 1.0f ) };

			bool enter( ) {
				if( !install( ) || !m_store.open( m_folder.path( ) ) )
					return false;

				timer::timer_sources_t sources{ &m_events, &m_store, nullptr };
				sources.m_reasons = attempt_reasons;
				sources.m_context = &m_run_mode;

				if( !m_timer.install( sources ) )
					return false;

				m_run_mode.watch( &m_cheats, &m_timescale );
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", "sp_a1_intro3" );
				m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
				m_events.dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );

				return true;
			}
		};

		// the cm timer asks run mode: an attempt with sv_cheats on and off again isn't stored, and the next attempt,
		// started straight after the finish, isn't marked by what the last one had.
		bool test_timer_reads_memory( ) {
			chamber_rig_t       rig{ "run_mode_timer" };
			const timer::Timer& timer = rig.m_timer;

			if( !rig.enter( ) )
				return false;

			// an attempt with sv_cheats on for a moment.
			rig.m_events.dispatch( cm_timer_start_event_t{ 100 } );
			rig.m_cheats.m_nValue = 1;
			rig.frames( 1 );
			rig.m_cheats.m_nValue = 0;
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 300, 200, true } );
			const bool cheated = timer.state( ) == timer::timer_state_t::finished && !timer.counts( ) &&
			                     !timer.saved( ) && shows_not_legal( rig.m_run_mode.badge( ) );

			// a clean one right after.
			rig.m_events.dispatch( cm_timer_start_event_t{ 400 } );
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 200, true } );
			const bool clean = timer.counts( ) && timer.saved( ) && shows_legal( rig.m_run_mode.badge( ) );

			return cheated && clean;
		}

		// what isn't approved, on and off again.
		bool loaded( void* ) {
			return true;
		}

		void set_modpack( RunMode& run_mode, bool on ) {
			run_mode.set_unapproved_modpack( on ? "textures" : "" );
		}

		void set_content_mod( RunMode& run_mode, bool on ) {
			run_mode.set_mods_source( nullptr, on ? &loaded : nullptr, nullptr );
		}

		void set_native_mod( RunMode& run_mode, bool on ) {
			run_mode.set_mods_source( on ? &loaded : nullptr, nullptr, nullptr );
		}

		void set_plugin( RunMode& run_mode, bool on ) {
			run_mode.set_plugins( on );
		}

		void set_development_build( RunMode& run_mode, bool on ) {
			run_mode.set_development_build( on );
		}

		struct unapproved_t {
			void ( *m_set )( RunMode& run_mode, bool on );
			bool        m_counts;  // the attempt still counts, and is saved
			const char* m_why;
		};

		// why the finished attempt isn't submitted, when nothing else is in the way.
		const char* not_submitted( const timer::Timer& timer ) {
			board_submit::run_check_t check{ };
			check.m_enabled   = true;
			check.m_linked    = true;
			check.m_finished  = true;
			check.m_practice  = timer.practice( );
			check.m_reasons   = timer.reasons( );
			check.m_saved     = true;
			check.m_has_demo  = true;
			check.m_board_map = true;
			check.m_faster    = true;

			return board_submit::refusal( check );
		}

		// a run isn't submitted when anything that isn't approved was on, if only for a moment. what comes after its end
		// doesn't matter.
		bool test_unapproved_not_submitted( ) {
			constexpr unapproved_t cases[]{
			    { &set_modpack, true, "an unapproved modpack was loaded" },
			    { &set_content_mod, true, "an unapproved content mod was loaded" },
			    { &set_native_mod, false, "an unverified mod was loaded" },
			    { &set_plugin, false, "a server plugin was loaded" },
			    { &set_development_build, true, "this is a development build" },
			};

			chamber_rig_t rig{ "run_mode_unapproved" };
			if( !rig.enter( ) )
				return false;

			for( const unapproved_t& each : cases ) {
				rig.m_events.dispatch( cm_timer_start_event_t{ 100 } );
				each.m_set( rig.m_run_mode, true );
				rig.frames( 1 );
				each.m_set( rig.m_run_mode, false );
				rig.frames( 3 );
				rig.m_events.dispatch( cm_timer_stop_event_t{ 300, 200, true } );

				const char* const why = not_submitted( rig.m_timer );
				if( !why || std::strcmp( why, each.m_why ) != 0 || rig.m_timer.counts( ) != each.m_counts ) {
					std::printf( "  not submitted for \"%s\", not \"%s\"\n", why ? why : "nothing", each.m_why );
					return false;
				}
			}

			// a clean one is, also with a modpack that comes after it.
			rig.m_events.dispatch( cm_timer_start_event_t{ 400 } );
			rig.frames( 3 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 200, true } );
			set_modpack( rig.m_run_mode, true );
			rig.frames( 1 );

			return !not_submitted( rig.m_timer );
		}

		constexpr test_t tests[]{
		    { "run_mode_timer_reads_memory", &test_timer_reads_memory },
		    { "run_mode_unapproved_not_submitted", &test_unapproved_not_submitted },
		};
	}

	const add_tests_t add{ tests };
}
