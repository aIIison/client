#include "raw_mouse.h"
#include "tests.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/snap_math.h"
#include "viewsnaps/srconfigs_routes.h"
#include "viewsnaps/viewsnap_logic.h"
#include "viewsnaps_test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the view one arm and its counts give, against the step's target.
		bool lands( const snap_step_t& step, float player_sensitivity ) {
			// arm the step.
			snap_values_t values;

			if( !snap_values( step, player_sensitivity, 500, values ) )
				return false;

			// a locked axis stays where it starts.
			const view_t after = apply_counts( { clamp_pitch( step.m_from_pitch ), step.m_from_yaw }, values,
			                                   values.m_counts_x, values.m_counts_y );
			const bool   pitch = close( after.m_pitch,
                                      step.m_lock == axis_lock_t::yaw_only ? clamp_pitch( step.m_from_pitch )
			                                                                 : clamp_pitch( step.m_to_pitch ),
			                            0.0002f );

			// yaw ends on the target, or where it started when locked.
			const bool yaw = close(
			    wrap_yaw( after.m_yaw - ( step.m_lock == axis_lock_t::pitch_only ? step.m_from_yaw : step.m_to_yaw ) ),
			    0.0f );
			if( !pitch || !yaw )
				std::printf( "    %g %g -> %g %g landed %.6f %.6f\n", step.m_from_pitch, step.m_from_yaw,
				             step.m_to_pitch, step.m_to_yaw, after.m_pitch, after.m_yaw );

			return pitch && yaw;
		}

		bool waffle_route( const snap_route_t& route ) {
			return route.m_variant == "waffle";
		}

		// the waffle route of challenge mode; there is one of another place too.
		const snap_route_t* challenge_waffle( const std::vector< snap_route_t >& routes ) {
			for( const snap_route_t& route : routes ) {
				if( waffle_route( route ) && route.m_places.m_where == challenge_mode )
					return &route;
			}

			return nullptr;
		}

		// srconfigs' filters on where a route is used, and its hints.
		bool parses_filters( const std::vector< snap_route_t >& routes ) {
			// cm_only, the intro and its hints.
			const snap_route_t* column = find_route( routes, "sp_a2_column_blocker" );
			if( !( column && column->m_name == "Column Blocker" && column->m_places.m_where == challenge_mode &&
			       column->m_steps.size( ) == 6 && !column->m_auto_arm &&
			       column->m_intro == "do start, viewsnap_next" && column->m_steps[ 1 ].m_kind == snap_kind_t::turn &&
			       column->m_steps[ 1 ].m_turn == 2.0f && column->m_steps[ 2 ].m_hint == "1 down 1 left orange" &&
			       column->m_steps[ 3 ].m_from_pitch == -89.0f && column->m_steps[ 3 ].m_to_yaw == -179.765f ) )
				return false;

			// non_cm_only, and its reset_sens-only step on the next map is no route.
			const snap_route_t* bts2 = find_route( routes, "sp_a2_bts2" );
			if( !( bts2 && bts2->m_places.m_where == fullgame && bts2->m_steps.size( ) == 2 ) )
				return false;

			const snap_route_t* bts3 = find_route( routes, "sp_a2_bts3" );
			if( !( bts3 && bts3->m_places.m_where == challenge_mode && bts3->m_steps.size( ) == 1 &&
			       bts3->m_steps[ 0 ].m_kind == snap_kind_t::fixed && bts3->m_steps[ 0 ].m_to_pitch == 1844.0f &&
			       bts3->m_steps[ 0 ].m_to_yaw == 0.022f ) )
				return false;

			// no filter, and a route srconfigs arms at a load.
			const snap_route_t* bts4   = find_route( routes, "sp_a2_bts4" );
			const snap_route_t* flings = find_route( routes, "sp_a3_speed_flings" );
			if( !( bts4 && bts4->m_places.m_where == anywhere && bts4->m_steps.size( ) == 2 && !bts4->m_auto_arm &&
			       flings && flings->m_auto_arm && flings->m_intro.empty( ) ) )
				return false;

			return true;
		}

		// the hand-written sens_horiz_only snap and minisnaps.
		bool parses_hand_written( const std::vector< snap_route_t >& routes ) {
			// the hand-written sens_horiz_only_snap and minisnaps.
			const snap_route_t* intro = find_route( routes, "sp_a2_intro" );
			if( !( intro && intro->m_steps[ 0 ].m_kind == snap_kind_t::turn &&
			       close( intro->m_steps[ 0 ].m_turn, 0.439453f, 0.00001f ) ) )
				return false;

			const snap_route_t* jump = find_route( routes, "sp_a3_jump_intro" );
			if( !( jump && jump->m_places.m_where == fullgame && jump->m_steps[ 0 ].m_kind == snap_kind_t::mini &&
			       jump->m_steps[ 0 ].m_hint == "minisnap seamshot" ) )
				return false;

			return true;
		}

		// choices: cond on srconfigs' svars, with cm_only and non_cm_only.
		bool parses_choices( const std::vector< snap_route_t >& routes ) {
			// the variants of the two maps that have them.
			const snap_route_t* easy    = find_route( routes, "sp_a3_crazy_box", "easy" );
			const snap_route_t* hard    = find_route( routes, "sp_a3_crazy_box", "hard" );
			const snap_route_t* cm      = find_route( routes, "sp_a3_crazy_box", "cm" );
			const snap_route_t* waffle  = challenge_waffle( routes );
			const auto          waffles = std::count_if( routes.begin( ), routes.end( ), waffle_route );

			// Crazy Box has one route per choice.
			if( !( easy && hard && cm && easy->m_choice == "viewsnap_crazy_box" && easy->m_steps.size( ) == 1 &&
			       hard->m_steps.size( ) == 2 && cm->m_steps.size( ) == 3 ) )
				return false;

			// two waffle routes; challenge mode's opens with a mini-snap.
			if( !( waffles == 2 && waffle && waffle->m_steps.size( ) == 4 &&
			       waffle->m_steps[ 0 ].m_kind == snap_kind_t::mini &&
			       waffle->m_steps[ 1 ].m_kind == snap_kind_t::snap ) )
				return false;

			return true;
		}

		// which axis each snap holds.
		bool parses_locks( const std::vector< snap_route_t >& routes ) {
			// an axis a snap doesn't turn is locked: Hard's second snap holds
			// pitch, a snap with one yaw holds yaw; the waffle's level mini-snap
			// leaves pitch free, as srconfigs' minisnap does.
			const snap_route_t* column  = find_route( routes, "sp_a2_column_blocker" );
			const snap_route_t* hard    = find_route( routes, "sp_a3_crazy_box", "hard" );
			const snap_route_t* waffle  = challenge_waffle( routes );
			const snap_route_t* pancake = find_route( routes, "sp_a1_intro7", "pancake" );

			if( !( column && hard && waffle && waffle->m_steps[ 0 ].m_lock == axis_lock_t::both &&
			       waffle->m_steps[ 2 ].m_lock == axis_lock_t::both &&
			       hard->m_steps[ 1 ].m_lock == axis_lock_t::yaw_only && pancake &&
			       pancake->m_steps[ 0 ].m_lock == axis_lock_t::pitch_only &&
			       column->m_steps[ 1 ].m_lock == axis_lock_t::both ) )
				return false;

			return true;
		}

		// a mini-snap's sixth argument is its size, kept in m_turn.
		bool parses_mini_size( ) {
			const std::vector< snap_route_t > sized =
			    parse_srconfigs_routes( "sar_on_load cond \"map=sp_a1_intro1\" sar_function __viewsnap_1 \"viewsnap 0 "
			                            "0 -10 30 1 1.5; __viewsnap_setnext 0 last x\"\n" );
			if( !( sized.size( ) == 1 && sized[ 0 ].m_steps.size( ) == 1 &&
			       sized[ 0 ].m_steps[ 0 ].m_kind == snap_kind_t::mini && sized[ 0 ].m_steps[ 0 ].m_turn == 1.5f ) )
				return false;

			return true;
		}

		// cat_only and non_cat_only, and the colours.
		bool parses_categories( const std::vector< snap_route_t >& routes ) {
			// three routes on the fan map, all about solocoop.
			std::size_t fans{ };
			bool        fan = true;

			for( const snap_route_t& route : routes ) {
				if( route.m_places.m_maps[ 0 ] != "mp_coop_fan" )
					continue;

				++fans;
				fan = fan && route.m_category == "solocoop";

				if( !route.m_not_category )
					fan = fan && route.m_places.m_where == ( fullgame | coop ) && route.m_steps.size( ) == 2 &&
					      route.m_steps[ 1 ].m_hint == "Orange 1 down 1 right";
				else
					fan = fan && ( route.m_places.m_where & colours ) && route.m_steps.size( ) == 1;
			}

			if( !( fans == 3 && fan ) )
				return false;

			return true;
		}

		// srconfigs' viewsnap.cfg reads into the routes it means.
		bool test_parser( ) {
			const std::vector< snap_route_t > routes = srconfigs_routes( );

			// every route is built in, named and on one map.
			if( !( routes.size( ) == 23 ) )
				return false;

			for( const snap_route_t& route : routes )
				if( !( route.m_builtin && !route.m_name.empty( ) && route.m_places.m_maps.size( ) == 1 ) )
					return false;

			// then what each part of the file means.
			return parses_filters( routes ) && parses_hand_written( routes ) && parses_choices( routes ) &&
			       parses_locks( routes ) && parses_mini_size( ) && parses_categories( routes );
		}

		// each locking snap of the base set lands on its target at several sensitivities.
		bool test_every_route_lands( ) {
			const std::vector< snap_route_t > routes = read_route_folder( base_folder( ), true );
			std::size_t                       snaps{ };
			if( routes.empty( ) )
				return false;

			// only the kinds that lock the view have a target to land on.
			for( const snap_route_t& route : routes ) {
				for( const snap_step_t& step : route.m_steps ) {
					if( !kind_locks( step.m_kind ) )
						continue;

					++snaps;

					for( const float sensitivity : { 0.5f, 1.0f, 2.37f, 6.0f } )
						if( !( lands( step, sensitivity ) ) )
							return false;
				}
			}

			return snaps >= 30;
		}

		// the clamp, the short way across 180, and one locked axis.
		bool axes_clamp_wrap_lock( ) {
			snap_values_t values;
			snap_step_t   step;

			// past the clamp: the view stops at it, and a from past it starts there.
			step = step_of( 0.0f, 0.0f, -95.0f, 0.0f );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == -1 &&
			       values.m_counts_x == 0 && values.m_yaw == 0.0f ) )
				return false;

			if( !( apply_counts( { 89.0f, 0.0f }, values, 0, 5 ).m_pitch == 89.0f ) )
				return false;

			step = step_of( 120.0f, 10.0f, 20.0f, 10.0f );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == -1 &&
			       values.m_divider == 500 ) )
				return false;

			// the short way across 180, both ways.
			step = step_of( 0.0f, 170.0f, 0.0f, -170.0f );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_x == -1 &&
			       values.m_counts_y == 0 ) )
				return false;

			step = step_of( 5.0f, -175.0f, 5.0f, 175.0f );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_x == 1 ) )
				return false;

			// pitch only: horizontal counts don't turn.
			step = step_of( 10.0f, 30.0f, 40.0f, 100.0f, snap_kind_t::snap, axis_lock_t::pitch_only );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_yaw == 0.0f &&
			       values.m_counts_x == 0 && apply_counts( { 10.0f, 30.0f }, values, 7, 1 ).m_yaw == 30.0f ) )
				return false;

			// yaw only: a stray vertical count barely turns.
			step = step_of( 10.0f, 30.0f, 40.0f, 100.0f, snap_kind_t::snap, axis_lock_t::yaw_only );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == 0 &&
			       values.m_sensitivity == held_sensitivity &&
			       close( apply_counts( { 10.0f, 30.0f }, values, 0, 1 ).m_pitch, 10.0f, 0.00001f ) ) )
				return false;

			return true;
		}

		// a turn (pitch held, two degrees a count) and a fixed sensitivity.
		bool axes_turn_and_fixed( ) {
			snap_values_t values;
			snap_step_t   step;

			// a turn: pitch held, two degrees a count, the row's divider; the
			// auto divider takes the hand as far as the player's own two degrees.
			step        = { };
			step.m_kind = snap_kind_t::turn;
			step.m_turn = 2.0f;
			if( !( snap_values( step, 2.5f, 500, values ) && values.m_sensitivity == held_sensitivity &&
			       values.m_yaw == 20000.0f && values.m_divider == 500 &&
			       auto_dividers( values, 2.5f, 0.022f ).m_x == 36 &&
			       apply_counts( { 0.0f, 0.0f }, values, 1, 0 ).m_yaw == -2.0f ) )
				return false;

			// with the auto divider off, srconfigs' one value: round( 2 * 45.4545 / 2.5 ) = 36 on both axes.
			if( !( snap_dividers( step, values, 2.5f, 0.022f, false ).m_x == 36 &&
			       snap_dividers( step, values, 2.5f, 0.022f, false ).m_y == 36 ) )
				return false;

			step.m_turn = 0.0f;
			if( !( snap_values( step, 2.5f, 500, values ) && auto_dividers( values, 2.5f, 0.022f ).m_x == 1 &&
			       close( apply_counts( { 0.0f, 0.0f }, values, 1, 0 ).m_yaw, -0.055f ) ) )
				return false;

			// set_sens as given, with the row's divider.
			step = step_of( 0.0f, 0.0f, 1844.0f, 0.022f, snap_kind_t::fixed );
			if( !( snap_values( step, 1.0f, 500, values ) && values.m_sensitivity == 1844.0f &&
			       values.m_yaw == 0.022f && values.m_divider == 500 ) )
				return false;

			return true;
		}

		// a mini-snap's counts and size.
		bool axes_mini( ) {
			snap_values_t values;
			snap_step_t   step;

			// a mini-snap (Repulsion Intro's seamshot), as srconfigs works it
			// out: ceil( 19.9065 / 2 ) = 10 pitch counts, round( 95.169 * 10 /
			// 19.9065 ) = 48 yaw counts; the divider per axis puts the hand at
			// the player's own speed, srconfigs' one round( sensitivity / own ) with Auto off.
			step = step_of( 0.0f, -90.0f, -19.9065f, 174.831f, snap_kind_t::mini );
			if( !( lands( step, 2.0f ) && snap_values( step, 2.0f, 500, values ) && values.m_counts_y == -10 &&
			       values.m_counts_x == 48 && values.m_sensitivity * default_turn <= default_mini_size ) )
				return false;

			const axis_dividers_t own = auto_dividers( values, 2.0f, 0.022f );
			if( !( own.m_x == 45 && own.m_y == 45 && snap_dividers( step, values, 2.0f, 0.022f, false ).m_x == 45 &&
			       snap_dividers( step, values, 2.0f, 0.022f, false ).m_y == 45 ) )
				return false;

			// its size: srconfigs' sixth argument, the most pitch a count turns.
			step.m_turn = 1.0f;
			if( !( lands( step, 2.0f ) && snap_values( step, 2.0f, 500, values ) && values.m_counts_y == -20 &&
			       values.m_counts_x == 96 ) )
				return false;

			// with no pitch change srconfigs takes the counts from the yaw
			// (45 of 2 degrees) and leaves pitch free, turning as much.
			step = step_of( 10.0f, 0.0f, 10.0f, 90.0f, snap_kind_t::mini );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) &&
			       close( values.m_sensitivity * default_turn, 2.0f ) && values.m_counts_y == 0 &&
			       values.m_counts_x == -45 && close( apply_counts( { 10.0f, 0.0f }, values, 0, 1 ).m_pitch, 12.0f ) ) )
				return false;

			return true;
		}

		// a mini-snap with one axis locked.
		bool axes_mini_locked( ) {
			snap_values_t values;
			snap_step_t   step;

			// pitch locked (sens_horiz_only), by the player's choice: sensitivity
			// 0.0001, 2 degree yaw counts, and the auto divider at the player's
			// own yaw speed on x and a large one on y.
			step = step_of( 10.0f, 0.0f, 30.0f, 90.0f, snap_kind_t::mini, axis_lock_t::yaw_only );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) &&
			       values.m_sensitivity == held_sensitivity && values.m_counts_y == 0 && values.m_counts_x == -45 &&
			       close( apply_counts( { 10.0f, 0.0f }, values, 0, 50 ).m_pitch, 10.0f, 0.001f ) &&
			       snap_dividers( step, values, 1.0f, 0.022f, true ).m_x == 91 &&
			       snap_dividers( step, values, 1.0f, 0.022f, true ).m_y == 500 ) )
				return false;

			// a float's last bit adds no count: -95.169 - 174.831 is 90.0000076 in float, still 45.
			step = step_of( -19.9065f, 174.831f, 30.0f, -95.169f, snap_kind_t::mini, axis_lock_t::yaw_only );
			if( !( lands( step, 2.0f ) && snap_values( step, 2.0f, 500, values ) && values.m_counts_x == -45 &&
			       snap_dividers( step, values, 2.0f, 0.022f, false ).m_x == 45 ) )
				return false;

			// yaw locked (sens_vert_only): m_yaw 0, so horizontal counts don't turn.
			step = step_of( 10.0f, 0.0f, 60.0f, 90.0f, snap_kind_t::mini, axis_lock_t::pitch_only );
			if( !( lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_yaw == 0.0f &&
			       values.m_counts_x == 0 && values.m_counts_y == 25 &&
			       apply_counts( { 10.0f, 0.0f }, values, 40, 0 ).m_yaw == 0.0f ) )
				return false;

			return true;
		}

		// the hints name the locked axis, say how far, and that the player can keep moving.
		bool axes_hints( ) {
			const snap_step_t step = step_of( 10.0f, 0.0f, 60.0f, 90.0f, snap_kind_t::mini, axis_lock_t::pitch_only );

			// the hint names the locked axis.
			if( !( std::string{ lock_hint( step ) } == "Yaw locked" &&
			       std::string{ lock_hint( step_of( 0.0f, 0.0f, 0.0f, 90.0f, snap_kind_t::snap,
			                                        axis_lock_t::yaw_only ) ) } == "Pitch locked" &&
			       std::string{ lock_hint( step_of( 0.0f, 0.0f, 9.0f, 90.0f ) ) }.empty( ) &&
			       mini_hint( step ) == "Mini-snap \xC2\xB7 about 50\xC2\xB0 down \xC2\xB7 keep moving" ) )
				return false;

			// the hint says how far, and that the player can keep moving.
			const std::string hint = direction_hint( step_of( 0.0f, -90.0f, -19.9065f, 174.831f, snap_kind_t::mini ) );
			if( !( hint == "Mini-snap \xC2\xB7 about 20\xC2\xB0 up 95\xC2\xB0 right \xC2\xB7 keep moving" ) )
				return false;

			return true;
		}

		bool test_axes( ) {
			return axes_clamp_wrap_lock( ) && axes_turn_and_fixed( ) && axes_mini( ) && axes_mini_locked( ) &&
			       axes_hints( );
		}

		// whatever the views and sensitivity, what is set is finite and in range, or nothing is set.
		bool test_finite( ) {
			constexpr float nan      = std::numeric_limits< float >::quiet_NaN( );
			constexpr float infinity = std::numeric_limits< float >::infinity( );
			snap_values_t   values;

			// a sensitivity or step that isn't finite gives nothing to set.
			const snap_step_t plain = step_of( 0.0f, 0.0f, 10.0f, 10.0f );

			for( const float sensitivity : { 0.0f, -1.0f, nan, infinity } )
				if( snap_values( plain, sensitivity, 500, values ) )
					return false;

			// a step with a view that isn't finite.
			snap_step_t broken = plain;
			broken.m_to_yaw    = nan;
			if( snap_values( broken, 1.0f, 500, values ) )
				return false;

			broken              = plain;
			broken.m_from_pitch = infinity;
			if( snap_values( broken, 1.0f, 500, values ) )
				return false;

			// every pair of views, zero changes and half turns among them, in every kind.
			constexpr float pitches[]{ -89.0f, -45.0f, 0.0f, 0.0001f, 60.0f, 89.0f };
			constexpr float yaws[]{ -180.0f, -90.0f, 0.0f, 0.0001f, 90.0f, 179.999f, 180.0f };

			for( const snap_kind_t kind : { snap_kind_t::snap, snap_kind_t::mini } ) {
				for( const lock_info_t& lock : lock_infos ) {
					for( const float from_pitch : pitches ) {
						for( const float from_yaw : yaws ) {
							for( const float to_pitch : pitches ) {
								for( const float to_yaw : yaws ) {
									const snap_step_t step = step_of( from_pitch, from_yaw, to_pitch, to_yaw, kind,
									                                  lock.m_lock );
									if( !( snap_values( step, 1.0f, 500, values ) &&
									       std::isfinite( values.m_sensitivity ) && std::isfinite( values.m_yaw ) &&
									       values.m_sensitivity > 0.0f && values.m_yaw >= 0.0f &&
									       values.m_divider >= 1 &&
									       ( kind != snap_kind_t::mini ||
									         values.m_sensitivity * default_turn <= default_mini_size * 1.0001f ) ) )
										return false;
								}
							}
						}
					}
				}
			}

			return true;
		}

		// a route is used only where its places and category say.
		bool test_route_holds( ) {
			const std::vector< snap_route_t > routes = srconfigs_routes( );

			// Column Blocker's is challenge mode's.
			const snap_route_t*    column = find_route( routes, "sp_a2_column_blocker" );
			const settings::here_t cm{ single_player | challenge_mode, "sp_a2_column_blocker" };
			const settings::here_t fullgame_run{ single_player | fullgame, "sp_a2_column_blocker" };
			if( !( column && route_holds( *column, cm, "sp_cm" ) && !route_holds( *column, fullgame_run, "fullgame" ) &&
			       !route_holds( *column, { single_player | challenge_mode, "sp_a2_bts4" }, "sp_cm" ) ) )
				return false;

			// solocoop's route only in solocoop, the others everywhere else.
			const settings::here_t solo{ coop | blue | fullgame, "mp_coop_fan" };
			std::size_t            in_solo{ };
			std::size_t            in_coop{ };

			for( const snap_route_t& route : routes ) {
				in_solo += route_holds( route, solo, "solocoop" ) ? 1 : 0;
				in_coop += route_holds( route, solo, "amc" ) ? 1 : 0;
			}

			return in_solo == 1 && in_coop == 1;
		}

		// the values kept while armed are the cvars' own texts and come back
		// verbatim: 0.76 stays 0.76, never 0.759999990.
		bool test_saved_values( ) {

			for( const char* sensitivity : { "0.76", "1.2", "3" } ) {
				const saved_mouse_t saved{ kept_text( sensitivity, 9.0 ), kept_text( "0.022", 9.0 ),
				                           kept_text( "1", 9.0 ), std::string{} };
				saved_mouse_t       back{ };
				if( !( saved.m_sensitivity == sensitivity &&
				       saved_text( saved ) == std::string{ sensitivity } + " 0.022 1" &&
				       parse_saved( saved_text( saved ).c_str( ), back ) && back.m_sensitivity == sensitivity &&
				       back.m_yaw == "0.022" && back.m_customaccel == "1" &&
				       kept_value( back.m_sensitivity ) == static_cast< float >( std::atof( sensitivity ) ) ) )
					return false;
			}

			// m_rawinput is kept as a fourth value.
			saved_mouse_t       back{ };
			const saved_mouse_t raw{ "0.76", "0.022", "0", "0" };
			if( !( saved_text( raw ) == "0.76 0.022 0 0" && parse_saved( "0.76 0.022 0 0", back ) &&
			       back.m_rawinput == "0" ) )
				return false;

			// an older config's 9 digits (and no m_rawinput) still read; text
			// that isn't one number is never kept or sent to the console.
			if( !( parse_saved( "0.759999990 0.0219999999 0", back ) && back.m_sensitivity == "0.759999990" &&
			       back.m_rawinput.empty( ) && kept_value( back.m_sensitivity ) == 0.76f ) )
				return false;

			if( !( kept_text( "1; quit", 0.5 ) == "0.5" && kept_text( " 2", 2.0 ) == "2" &&
			       kept_text( "", 3.0 ) == "3" && kept_text( "nan", 1.0 ) == "1" &&
			       kept_text( nullptr, 0.76f ) == "0.76" && number_text( "1e3" ) && !number_text( "1 2" ) &&
			       !number_text( "inf" ) ) )
				return false;

			if( !( !parse_saved( "", back ) && !parse_saved( "1 2", back ) && !parse_saved( "0 0.022 0", back ) &&
			       !parse_saved( "nan 0.022 0", back ) && !parse_saved( "1 2 3 4 5", back ) &&
			       !parse_saved( "1 0.022 x", back ) && !parse_saved( "1;quit 0.022 0", back ) ) )
				return false;

			if( !( value_command( "sensitivity", 1.23456789 ) == "sensitivity 1.2345679" &&
			       value_command( "m_yaw", 0.022 ) == "m_yaw 0.022" &&
			       value_command( "sensitivity", 0.0001f ) == "sensitivity 0.0001" ) )
				return false;

			return true;
		}

		struct chunk_random_t {
			std::uint32_t m_state;

			std::int32_t next( std::int32_t below ) noexcept {
				m_state = m_state * 1664525u + 1013904223u;
				return static_cast< std::int32_t >( ( m_state >> 8 ) % static_cast< std::uint32_t >( below ) );
			}
		};

		// a hand movement through points as raw reads, split at random: each
		// read some of the way toward the next point, y wobbling as a real
		// hand does.
		std::vector< std::pair< int, int > > hand_reads( const std::vector< std::int32_t >& points,
		                                                 std::uint32_t                      seed ) {
			chunk_random_t                       random{ seed };
			std::vector< std::pair< int, int > > reads;
			std::int32_t                         at{ };

			for( const std::int32_t point : points ) {
				while( at != point ) {
					std::int32_t step = point - at;
					const auto   most = 1 + random.next( 60 );
					step              = step > most ? most : step < -most ? -most : step;

					// now and then a read a little past where the hand was headed.
					if( random.next( 8 ) == 0 && point - at - step != 0 )
						step += ( step > 0 ? 1 : -1 ) * random.next( 3 );

					reads.emplace_back( step, random.next( 41 ) - 20 );
					at += step;
				}
			}

			return reads;
		}

		// Crazy Box's turn (srconfigs' cm route: 2 degrees a count, pitch held
		// at sensitivity 0.0001): out past 98 degrees and back, however the
		// reads split the hand, gives the counts of where the hand is (a
		// sensor of 120 raw counts a count, the hand at -90 in the middle of
		// one) and lands back on -90, pitch where it was. The game's
		// float math, read by read.
		bool test_turn_round_trip( ) {
			const std::vector< snap_route_t > routes = read_route_folder( base_folder( ), true );
			const snap_route_t*               box    = find_route( routes, "sp_a3_crazy_box", "cm" );
			if( !box || box->m_steps.size( ) != 3 || box->m_steps[ 1 ].m_kind != snap_kind_t::turn )
				return false;

			// the turn, and the dividers it arms.
			const snap_step_t& step = box->m_steps[ 1 ];
			snap_values_t      values;

			if( !snap_values( step, 0.76f, 500, values ) )
				return false;

			const axis_dividers_t dividers = snap_dividers( step, values, 0.76f, 0.022f, true );

			// 2 / ( 0.76 * 0.022 ) = 119.6 raw counts a turn count; pitch the row's 500.
			if( !( dividers.m_x == 120 && dividers.m_y == 500 && values.m_sensitivity == 0.0001f &&
			       values.m_yaw == 20000.0f ) )
				return false;

			const view_t start{ 24.2f, -90.0f };

			for( std::uint32_t seed = 1; seed <= 200; ++seed ) {
				CountDivider divider;
				divider.set( dividers.m_x, dividers.m_y );

				// out past four counts' worth, then back home to within a count.
				const std::int32_t out  = 480 + static_cast< std::int32_t >( seed * 7 % 119 );
				const std::int32_t home = static_cast< std::int32_t >( seed * 13 % 239 ) - 119;
				view_t             view = start;
				std::int64_t       raw{ };
				std::int64_t       given{ };

				for( const auto& [ x, y ] : hand_reads( { out, home }, seed ) ) {
					int game_x = x;
					int game_y = y;
					divider.apply( game_x, game_y );
					view = apply_counts( view, values, game_x, game_y );
					raw += x;
					given += game_x;
					const std::int64_t bin = raw + 60 >= 0 ? ( raw + 60 ) / 120 : -( ( 59 - raw ) / 120 );
					if( !( given == bin && close( view.m_pitch, start.m_pitch, 0.001f ) &&
					       close( wrap_yaw( view.m_yaw - ( start.m_yaw - 2.0f * static_cast< float >( bin ) ) ), 0.0f,
					              0.0001f ) ) )
						return false;
				}

				if( !( raw == home &&
				       ( home < -60 || home >= 60 || ( given == 0 && close( view.m_yaw, -90.0f, 0.0001f ) ) ) ) )
					return false;
			}

			// its first snap (1 down, yaw locked) never turns yaw, whatever x does.
			const snap_step_t& down = box->m_steps[ 0 ];
			if( !( snap_values( down, 0.76f, 500, values ) ) )
				return false;

			const axis_dividers_t first = snap_dividers( down, values, 0.76f, 0.022f, true );
			CountDivider          divider;
			divider.set( first.m_x, first.m_y );
			view_t view{ 0.0f, -90.0f };

			for( const auto& [ x, y ] : hand_reads( { 900, -700, 40 }, 99 ) ) {
				int game_x = x;
				int game_y = y;
				divider.apply( game_x, game_y );
				view = apply_counts( view, values, game_x, game_y );
				if( !( view.m_yaw == -90.0f ) )
					return false;
			}

			return values.m_yaw == 0.0f;
		}

		// a mini-snap's counts come from the net hand movement: fed in any
		// chunking, with overshoots and reversals, the same movement always
		// gives the same game counts and the same angle, on the target.
		bool test_mini_chunkings( ) {
			const snap_step_t step = step_of( 0.0f, -90.0f, -19.9065f, 174.831f, snap_kind_t::mini );
			snap_values_t     values;

			if( !snap_values( step, 2.0f, 500, values ) )
				return false;

			const axis_dividers_t dividers = snap_dividers( step, values, 2.0f, 0.022f, true );
			if( !( dividers.m_x == 45 && dividers.m_y == 45 && values.m_counts_x == 48 && values.m_counts_y == -10 ) )
				return false;

			// where those counts land.
			const view_t from{ 0.0f, -90.0f };
			const view_t landed = apply_counts( from, values, values.m_counts_x, values.m_counts_y );

			if( !( lands( step, 2.0f ) ) )
				return false;

			for( std::uint32_t seed = 1; seed <= 200; ++seed ) {
				CountDivider divider;
				divider.set( dividers.m_x, dividers.m_y );

				// x out past the snap and back to it; y on its own path, up past and back.
				const auto   x_reads = hand_reads( { 2400 + static_cast< std::int32_t >( seed % 50 ),
				                                     2155 + static_cast< std::int32_t >( seed % 10 ) },
				                                   seed );
				const auto   y_reads = hand_reads( { -540 - static_cast< std::int32_t >( seed % 30 ),
				                                     -445 - static_cast< std::int32_t >( seed % 10 ) },
				                                   seed + 1000 );
				std::int64_t game_x{ };
				std::int64_t game_y{ };
				view_t       view = from;

				const std::size_t reads = std::max( x_reads.size( ), y_reads.size( ) );
				for( std::size_t read = 0; read < reads; ++read ) {
					int x = read < x_reads.size( ) ? x_reads[ read ].first : 0;
					int y = read < y_reads.size( ) ? y_reads[ read ].first : 0;
					divider.apply( x, y );
					game_x += x;
					game_y += y;
					view = apply_counts( view, values, x, y );
				}

				// the same counts every time; the angle they make is the one,
				// and the game's float, read by read, stays on it.
				if( !( game_x == 48 && game_y == -10 &&
				       apply_counts( from, values, static_cast< std::int32_t >( game_x ),
				                     static_cast< std::int32_t >( game_y ) )
				               .m_yaw == landed.m_yaw &&
				       close( view.m_pitch, landed.m_pitch, 0.0005f ) &&
				       close( wrap_yaw( view.m_yaw - landed.m_yaw ), 0.0f, 0.0005f ) ) )
					return false;
			}

			return true;
		}

		// the dividers a plain snap between two views arms; {0, 0} when it has no values.
		axis_dividers_t dividers_of( float from_pitch, float from_yaw, float to_pitch, float to_yaw, axis_lock_t lock,
		                             float own, float yaw ) {
			const snap_step_t step = step_of( from_pitch, from_yaw, to_pitch, to_yaw, snap_kind_t::snap, lock );
			snap_values_t     values;

			if( !snap_values( step, own, 500, values ) )
				return { 0, 0 };

			return auto_dividers( values, own, yaw );
		}

		// the auto count divider: per axis, the raw counts the
		// player's own sensitivity needs to turn the step's angle, rounded, at
		// least 1; an axis the step doesn't turn stays 1:1.
		bool test_auto_divider( ) {
			// 90 degrees of yaw at sensitivity 2, m_yaw 0.022: 90 / 0.044 = 2045.45.
			const axis_dividers_t yaw = dividers_of( 0.0f, 0.0f, 0.0f, 90.0f, axis_lock_t::yaw_only, 2.0f, 0.022f );

			// Crazy Box: 58.448 up (1328.36 counts), 90 right; m_yaw doubled halves x.
			const axis_dividers_t box = dividers_of( 0.0f, -90.0f, -58.448f, -180.0f, axis_lock_t::both, 2.0f, 0.022f );
			const axis_dividers_t fast = dividers_of( 0.0f, -90.0f, -58.448f, -180.0f, axis_lock_t::both, 2.0f,
			                                          0.044f );

			// a tiny turn still needs one count; a pitch-only step leaves x 1:1.
			const axis_dividers_t tiny  = dividers_of( 0.0f, 0.0f, -0.01f, 0.01f, axis_lock_t::both, 2.0f, 0.022f );
			const axis_dividers_t pitch = dividers_of( 0.0f, 0.0f, -45.0f, 0.0f, axis_lock_t::pitch_only, 1.0f,
			                                           0.022f );
			snap_values_t         held{ 1.0f, 1.0f, 1, 0, 0 };
			const axis_dividers_t none = auto_dividers( held, 0.0f, 0.022f );

			return yaw.m_x == 2045 && yaw.m_y == 1 && box.m_x == 2045 && box.m_y == 1328 && fast.m_x == 1023 &&
			       fast.m_y == 1328 && tiny.m_x == 1 && tiny.m_y == 1 && pitch.m_x == 1 && pitch.m_y == 2045 &&
			       none.m_x == 1 && none.m_y == 1;
		}

		// the route for where the player is with no pick: the first that holds, the category.
		bool test_route_for( ) {
			// Crazy Box in challenge mode: Easy is first.
			const std::vector< snap_route_t > routes = srconfigs_routes( );
			const settings::here_t            box{ single_player | challenge_mode, "sp_a3_crazy_box" };
			const snap_route_t*               easy = route_for( routes, box, "sp_cm" );

			// no route elsewhere, and the category each way of playing is in.
			return easy && easy->m_variant == "easy" && easy->m_steps.size( ) == 1 &&
			       !route_for( routes, { single_player | challenge_mode, "sp_a1_intro1" }, "sp_cm" ) &&
			       std::string{ srconfigs_category( true, false, false ) } == "sp_cm" &&
			       std::string{ srconfigs_category( true, true, false ) } == "coop_cm" &&
			       std::string{ srconfigs_category( false, true, true ) } == "solocoop" &&
			       std::string{ srconfigs_category( false, true, false ) } == "amc" &&
			       std::string{ srconfigs_category( false, false, false ) } == "fullgame";
		}

		// a load arms only in challenge mode; the hints
		// name the binds, never SAR's aliases.
		bool test_load_and_hints( ) {
			// only a challenge mode load arms.
			if( !( load_may_arm( true ) && !load_may_arm( false ) &&
			       player_hint( "1 down, viewsnap_next" ) == "1 down, then Arm next snap" &&
			       player_hint( "0.000 yaw viewsnap_next" ) == "0.000 yaw, then Arm next snap" ) )
				return false;

			// no hint of the shipped routes names an alias.
			for( const snap_route_t& route : srconfigs_routes( ) ) {
				if( !( player_hint( route.m_intro ).find( "viewsnap" ) == std::string::npos ) )
					return false;

				for( const snap_step_t& step : route.m_steps )
					if( !( player_hint( step.m_hint ).find( "viewsnap" ) == std::string::npos ) )
						return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "viewsnaps srconfigs routes", test_parser },
		    { "viewsnaps every base set snap lands", test_every_route_lands },
		    { "viewsnaps clamp, wrap and one axis", test_axes },
		    { "viewsnaps values stay finite", test_finite },
		    { "viewsnaps route places", test_route_holds },
		    { "viewsnaps saved values", test_saved_values },
		    { "viewsnaps turn round trip lands exactly", test_turn_round_trip },
		    { "viewsnaps mini-snap chunkings", test_mini_chunkings },
		    { "viewsnaps auto count divider", test_auto_divider },
		    { "viewsnaps route for here", test_route_for },
		    { "viewsnaps load arming and hints", test_load_and_hints },
		};
	}

	test_table_t viewsnaps_tests( ) noexcept {
		return make_table( tests );
	}
}
