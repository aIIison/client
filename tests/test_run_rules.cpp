// the run rules' table: limits, the tick rate, and what a run remembers.

#include "console_commands.h"
#include "events.h"
#include "feature_table.h"
#include "run/run_mode.h"
#include "run_mode_test_support.h"
#include "tests.h"
#include "ticks.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using run_mode::allowed_text;
		using run_mode::counting_reasons;
		using run_mode::fix_value;
		using run_mode::fixable;
		using run_mode::game_setup_t;
		using run_mode::game_value;
		using run_mode::inside_rule;
		using run_mode::make_badge;
		using run_mode::nearest_allowed;
		using run_mode::reason_t;
		using run_mode::reason_text;
		using run_mode::rule_count;
		using run_mode::rule_kind_t;
		using run_mode::rule_t;
		using run_mode::rule_text;
		using run_mode::rules;
		using run_mode::rules_broken;
		using run_mode::tickrate_rule;

		// test mode, a development command and a setting outside the rules each make the badge not legal; only test
		// mode leaves an attempt counting, since it never reaches the boards anyway.
		bool test_legality_reasons( ) {
			const feature_flags_t  available = all_available( );
			const feature_values_t values{ };
			game_setup_t           test{ };
			test.m_test_mode = true;
			game_setup_t development{ };
			development.m_history.m_development = true;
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
		    { "cl_yawspeed", 210.0f, ( std::numeric_limits< float >::infinity )( ) },
		    { "cl_pitchspeed", 225.0f, -( std::numeric_limits< float >::infinity )( ) },
		    { "m_yaw", 0.022f, std::nanf( "" ) },
		    { "m_pitch", -0.022f, ( std::numeric_limits< float >::infinity )( ) },
		    { "m_forward", 1.0f, std::nanf( "" ) },
		    { "m_side", 0.8f, std::nanf( "" ) },
		    { "zoom_sensitivity_ratio", 0.5f, std::nanf( "" ) },
		    { "cl_anglespeedkey", 0.67f, ( std::numeric_limits< float >::infinity )( ) },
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
			std::vector< sdk::ConVar >                   m_fakes;
			std::array< const sdk::ConVar*, rule_count > m_watched{ };

			rule_fakes_t( ) {
				m_fakes.reserve( rule_count );

				for( std::size_t index = 0; index < rule_count; ++index ) {
					m_fakes.push_back( variable( rules[ index ].m_name, "", inside_value( rules[ index ] ) ) );
					m_watched[ index ] = &m_fakes.back( );
				}
			}

			// sets one and tells the run mode, as the console's change callback does.
			void set( RunMode& run_mode, const char* name, float value ) {
				sdk::ConVar& fake = m_fakes[ rule_index( name ) ];
				fake.m_fValue     = value;
				run_mode.variable_changed( &fake );
			}
		};

		// handed in and when told of a change the setting is read, not by the frames.
		bool fps_read_when_told( run_rig_t& rig, rule_fakes_t& fakes, sdk::ConVar& cheats ) {
			// handed in with fps_max outside.
			const std::size_t fps         = rule_index( "fps_max" );
			fakes.m_fakes[ fps ].m_fValue = 1000.0f;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			std::string status;
			rig.m_run_mode.print_status( &add_line, &status );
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
			rig.m_run_mode.print_status( &add_line, &status );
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

			sdk::ConVar cheats    = variable( "sv_cheats", "0", 0.0f );
			sdk::ConVar timescale = variable( "host_timescale", "1", 1.0f );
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
			rig.m_run_mode.print_status( &add_line, &status );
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
			rig.m_run_mode.print_status( &add_line, &status );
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

		bool read_flag( void* context ) {
			return *static_cast< const bool* >( context );
		}

		// load_uncap's 0 lasts into a new map's first frame and never marks the run. a cap the player lifts does, also
		// one they set during the load.
		bool test_load_uncap_rule( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			// a run that is going on its first map.
			bool         lifted{ };
			rule_fakes_t fakes;
			rig.m_run_mode.set_load_uncap_source( read_flag, &lifted );
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a2_laser_intro" );
			rig.frames( 1 );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a2_laser_intro", "sp_ch2", 0 } );

			// a load lifts the cap, and gives it back after the next map's first frame.
			rig.m_state.m_loading = true;
			lifted                = true;
			fakes.set( rig.m_run_mode, "fps_max", 0.0f );
			rig.frames( 2 );
			rig.m_state.m_loading = false;
			rig.frames( 1 );
			lifted = false;
			fakes.set( rig.m_run_mode, "fps_max", 300.0f );
			rig.frames( 1 );
			const bool unmarked = shows( rig.m_run_mode.badge( ), badge_level_t::legal, "Run \xC2\xB7 legal" );

			// the player's own value from inside a load, which stays.
			rig.m_state.m_loading = true;
			lifted                = true;
			fakes.set( rig.m_run_mode, "fps_max", 0.0f );
			fakes.set( rig.m_run_mode, "fps_max", 1000.0f );
			rig.m_state.m_loading = false;
			rig.frames( 1 );
			lifted = false;
			fakes.set( rig.m_run_mode, "fps_max", 300.0f );
			const bool own_in_load = rig.m_run_mode.badge( ).has( reason_t::rules );

			// and no cap at all while the map is played.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a2_laser_intro", "sp_ch2", 0 } );
			const bool afresh = !rig.m_run_mode.badge( ).has( reason_t::rules );
			fakes.set( rig.m_run_mode, "fps_max", 0.0f );
			const bool own_zero = rig.m_run_mode.badge( ).has( reason_t::rules );

			std::printf( "  unmarked=%d own_in_load=%d afresh=%d own_zero=%d\n", unmarked, own_in_load, afresh, own_zero );
			return unmarked && own_in_load && afresh && own_zero;
		}

		// a setting outside the rules while an attempt is played keeps marking it once set back, like sv_cheats; a
		// reset forgets it. one outside as the attempt starts counts too.
		bool test_rules_remembered( ) {
			run_rig_t rig;

			if( !rig.install( ) )
				return false;

			rule_fakes_t fakes;
			rig.m_run_mode.watch_rules( fakes.m_watched.data( ) );
			rig.m_state.m_challenge_mode = true;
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
			rig.m_run_mode.print_status( &add_line, &status );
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

		constexpr test_t tests[]{
		    { "run_mode_legality_reasons", &test_legality_reasons },
		    { "run_mode_rule_table", &test_rule_table },
		    { "run_mode_rule_limits", &test_rule_limits },
		    { "run_mode_rule_game_value", &test_rule_game_value },
		    { "run_mode_rate_start", &test_rate_start },
		    { "run_mode_tickrate", &test_tickrate },
		    { "run_mode_rules_remembered", &test_rules_remembered },
		    { "run_mode_rules_load_uncap", &test_load_uncap_rule },
		    { "run_mode_rules_on_change", &test_rules_on_change },
		};
	}

	test_table_t run_rules_tests( ) noexcept {
		return make_table( tests );
	}
}
