#include "clock.h"
#include "config.h"
#include "events.h"
#include "files.h"
#include "raw_mouse.h"
#include "test_support.h"
#include "tests.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/snap_math.h"
#include "viewsnaps/srconfigs_routes.h"
#include "viewsnaps/viewsnap_logic.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace viewsnaps;
		using namespace settings::only_in;

		std::vector< snap_route_t > srconfigs_routes( ) {
			return parse_srconfigs_routes(
			    read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) ) );
		}

		// the base set the client ships (tools/viewsnaps_import writes it).
		std::string base_folder( ) {
			return fixture_path( "../src/features/viewsnaps/base" );
		}

		const snap_route_t* find_route( const std::vector< snap_route_t >& routes, const char* map,
		                                const char* variant = "" ) {
			for( const snap_route_t& route : routes ) {
				if( route.m_places.m_maps.size( ) == 1 && route.m_places.m_maps[ 0 ] == map &&
				    route.m_variant == variant )
					return &route;
			}

			return nullptr;
		}

		snap_step_t step_of( float from_pitch, float from_yaw, float to_pitch, float to_yaw,
		                     snap_kind_t kind = snap_kind_t::snap, axis_lock_t lock = axis_lock_t::both ) {
			snap_step_t step;
			step.m_from_pitch = from_pitch;
			step.m_from_yaw   = from_yaw;
			step.m_to_pitch   = to_pitch;
			step.m_to_yaw     = to_yaw;
			step.m_kind       = kind;
			step.m_lock       = lock;

			return step;
		}

		bool close( float left, float right, float within = 0.0001f ) {
			return std::fabs( left - right ) <= within;
		}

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

		// an engine for the restore paths: the console sets a cvar's text
		// verbatim, as the game does, and the float is read from it.
		struct engine_rig_t {
			Events                               m_events;
			Config                               m_config;
			viewsnaps::Viewsnaps                 m_snaps;
			std::map< std::string, std::string > m_cvars{ { "sensitivity", "3" },
			                                              { "m_yaw", "0.022" },
			                                              { "m_customaccel", "0" },
			                                              { "m_rawinput", "1" },
			                                              { "m_pitch", "0.022" } };
			std::vector< std::string >           m_commands;
			bool                                 m_challenge{ true };
			std::uint32_t                        m_divider_x{ 1 };
			std::uint32_t                        m_divider_y{ 1 };

			void run_console( ) {
				for( const std::string& command : m_commands ) {
					const std::size_t space = command.find( ' ' );
					if( space != std::string::npos )
						m_cvars[ command.substr( 0, space ) ] = command.substr( space + 1 );
				}

				m_commands.clear( );
			}

			static bool run_command( void* context, const char* command ) {
				static_cast< engine_rig_t* >( context )->m_commands.emplace_back( command );

				return true;
			}

			static bool read_cvar( void* context, const char* name, float& value ) {
				std::string text;

				if( !read_cvar_text( context, name, text ) )
					return false;

				value = static_cast< float >( std::atof( text.c_str( ) ) );

				return true;
			}

			static bool read_cvar_text( void* context, const char* name, std::string& text ) {
				const auto& self  = *static_cast< const engine_rig_t* >( context );
				const auto  found = self.m_cvars.find( name );

				if( found == self.m_cvars.end( ) )
					return false;

				text = found->second;

				return true;
			}

			static void where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
				challenge = static_cast< engine_rig_t* >( context )->m_challenge;
				here     = { challenge ? single_player | challenge_mode : single_player | fullgame, "sp_a3_crazy_box" };
				category = challenge ? "sp_cm" : "fullgame";
			}

			static void set_divider( void* context, std::uint32_t x, std::uint32_t y ) {
				auto& self       = *static_cast< engine_rig_t* >( context );
				self.m_divider_x = x;
				self.m_divider_y = y;
			}

			bool install( ) {
				static const std::string routes = base_folder( );
				viewsnaps::sources_t     sources{ };
				sources.m_events      = &m_events;
				sources.m_config      = &m_config;
				sources.m_context     = this;
				sources.m_base_folder = routes.c_str( );
				sources.m_run         = run_command;
				sources.m_cvar        = read_cvar;
				sources.m_cvar_text   = read_cvar_text;
				sources.m_where       = where;
				sources.m_set_divider = set_divider;

				return m_snaps.install( sources );
			}

			// the player's own values, exactly as they set them (raw input off too).
			bool own( const char* sensitivity ) const {
				return m_cvars.at( "sensitivity" ) == sensitivity && m_cvars.at( "m_yaw" ) == "0.022" &&
				       m_cvars.at( "m_customaccel" ) == "1" && m_cvars.at( "m_rawinput" ) == "0";
			}
		};

		// armed: the console has the snap's values, with acceleration off and raw input on.
		bool armed( engine_rig_t& rig, const char* sensitivity ) {
			rig.run_console( );

			return rig.m_snaps.armed( ) && rig.m_cvars[ "sensitivity" ] != sensitivity &&
			       rig.m_cvars[ "m_customaccel" ] == "0" && rig.m_cvars[ "m_rawinput" ] == "1";
		}

		// a key press arms; Reset mouse, a restart and a run's timer reset put the values back.
		bool restores_on_reset( engine_rig_t& rig, const char* sensitivity ) {
			// a key press arms, Reset mouse puts it back.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.run_console( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			// a restart and a run's timer reset.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( restart_event_t{ "sp_a3_crazy_box", 2 } );
			rig.run_console( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.run_console( );
			if( !( !rig.m_snaps.armed( ) && rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// the CM restart: the load puts the values back and arms again; the level end's reset whose commands still wait
		// in the console when the next load arms keeps the player's own.
		bool restores_on_cm_restart( engine_rig_t& rig, const char* sensitivity ) {
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			// the load sends the player's value back, then arms.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( std::find( rig.m_commands.begin( ), rig.m_commands.end( ),
			                  std::string{ "sensitivity " } + sensitivity ) != rig.m_commands.end( ) &&
			       armed( rig, sensitivity ) ) )
				return false;

			// a level end's reset, then the next load.
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 3 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( armed( rig, sensitivity ) && rig.m_snaps.action( "reset" ) ) )
				return false;

			rig.run_console( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			return true;
		}

		// quitting, and a crash while armed: the next start's first frame.
		bool restores_on_quit_and_crash( engine_rig_t& rig, const char* sensitivity ) {
			// quitting while armed.
			if( !( rig.m_snaps.action( "next" ) && armed( rig, sensitivity ) ) )
				return false;

			rig.m_snaps.shutdown( );
			rig.run_console( );
			if( !( rig.own( sensitivity ) ) )
				return false;

			// a crash while armed: the next start's first frame.
			engine_rig_t next;
			if( !( next.install( ) ) )
				return false;

			if( !( next.m_config.set_text( next.m_config.find( saved_setting ),
			                               ( std::string{ sensitivity } + " 0.022 1 0" ).c_str( ) ) ) )
				return false;

			next.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			next.run_console( );
			if( !( next.own( sensitivity ) ) )
				return false;

			next.m_snaps.remove( );

			return true;
		}

		// Arm at a challenge mode load off: the load arms nothing, and a key press still does.
		bool auto_arm_off_arms_nothing( ) {
			// the row is off.
			engine_rig_t rig;
			if( !( rig.install( ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_snaps.set_enabled( true );
			const setting_id_t auto_arm = rig.m_config.find( auto_arm_setting );
			if( !( auto_arm != invalid_setting && rig.m_config.toggle( auto_arm ) &&
			       rig.m_config.set_toggle( auto_arm, false ) ) )
				return false;

			// the load arms nothing; a key press does.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_snaps.action( "next" ) && rig.m_snaps.armed( ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// every path that disarms puts the player's sensitivity back as the very text they had.
		bool test_restore_verbatim( ) {
			for( const char* sensitivity : { "0.76", "1.2", "3" } ) {
				// the player's own values, with acceleration and raw input as they are not when armed.
				engine_rig_t rig;
				rig.m_cvars[ "sensitivity" ]   = sensitivity;
				rig.m_cvars[ "m_customaccel" ] = "1";
				rig.m_cvars[ "m_rawinput" ]    = "0";

				if( !rig.install( ) )
					return false;

				rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
				rig.m_snaps.set_enabled( true );

				if( !restores_on_reset( rig, sensitivity ) || !restores_on_cm_restart( rig, sensitivity ) ||
				    !restores_on_quit_and_crash( rig, sensitivity ) )
					return false;

				rig.m_snaps.remove( );
			}

			return auto_arm_off_arms_nothing( );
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

		// the player's routes keep every field through the config, floats exactly.
		// kind_infos has one row per kind, in the enum's order, so the
		// editor's kind choice and kind_label follow a new kind.
		bool kinds_in_order( ) {
			for( std::size_t index = 0; index < std::size( kind_infos ); ++index ) {
				if( static_cast< std::size_t >( kind_infos[ index ].m_kind ) != index )
					return false;
			}

			return true;
		}

		bool locks_in_order( ) {
			for( std::size_t index = 0; index < std::size( lock_infos ); ++index ) {
				if( static_cast< std::size_t >( lock_infos[ index ].m_lock ) != index )
					return false;
			}

			return true;
		}

		bool test_player_routes_text( ) {
			std::vector< snap_route_t > routes = srconfigs_routes( );
			routes.resize( 3 );
			routes[ 1 ].m_name                  = "My \"route\" | one";
			routes[ 1 ].m_steps[ 0 ].m_hint     = "1 up, 1 right; then jump";
			routes[ 1 ].m_steps[ 0 ].m_from_yaw = 0.1f;
			routes[ 1 ].m_steps[ 0 ].m_kind     = snap_kind_t::mini;
			routes[ 1 ].m_steps[ 0 ].m_lock     = axis_lock_t::yaw_only;
			routes[ 2 ].m_places.m_maps.clear( );  // names no map: dropped
			const std::vector< snap_route_t > back = parse_routes( routes_text( routes ).c_str( ) );

			if( !( back.size( ) == 2 && parse_routes( "" ).empty( ) && parse_routes( "{ }" ).empty( ) &&
			       parse_routes( "[ { \"name\": \"x\" } ]" ).empty( ) ) )
				return false;

			for( std::size_t index = 0; index < back.size( ); ++index ) {
				const snap_route_t& from = routes[ index ];
				const snap_route_t& to   = back[ index ];

				if( !( !to.m_builtin && to.m_name == from.m_name && to.m_places.m_where == from.m_places.m_where &&
				       to.m_places.m_maps == from.m_places.m_maps && to.m_choice == from.m_choice &&
				       to.m_variant == from.m_variant && to.m_intro == from.m_intro &&
				       to.m_auto_arm == from.m_auto_arm && to.m_category == from.m_category &&
				       to.m_not_category == from.m_not_category && to.m_steps.size( ) == from.m_steps.size( ) ) )
					return false;

				for( std::size_t step = 0; step < to.m_steps.size( ); ++step ) {
					const snap_step_t& a = from.m_steps[ step ];
					const snap_step_t& b = to.m_steps[ step ];
					if( !( a.m_kind == b.m_kind && a.m_from_pitch == b.m_from_pitch && a.m_from_yaw == b.m_from_yaw &&
					       a.m_to_pitch == b.m_to_pitch && a.m_to_yaw == b.m_to_yaw && a.m_turn == b.m_turn &&
					       a.m_lock == b.m_lock && a.m_hint == b.m_hint ) )
						return false;
				}
			}

			// version 2's locked kinds read as a locked snap, its own divider left out.
			const std::vector< snap_route_t > old = parse_routes(
			    "[ { \"name\": \"x\", \"maps\": [ \"m\" ], \"steps\": [ { \"kind\": \"yaw_only\", \"divider\": 750 }, "
			    "{ \"kind\": \"pitch_only\" }, { \"kind\": \"full\" }, { \"kind\": \"turn\", \"lock\": \"yaw\" } ] } "
			    "]" );
			if( !( old.size( ) == 1 && old[ 0 ].m_steps.size( ) == 4 &&
			       old[ 0 ].m_steps[ 0 ].m_kind == snap_kind_t::snap &&
			       old[ 0 ].m_steps[ 0 ].m_lock == axis_lock_t::yaw_only &&
			       old[ 0 ].m_steps[ 1 ].m_lock == axis_lock_t::pitch_only &&
			       old[ 0 ].m_steps[ 2 ].m_kind == snap_kind_t::snap &&
			       old[ 0 ].m_steps[ 2 ].m_lock == axis_lock_t::both &&
			       old[ 0 ].m_steps[ 3 ].m_lock == axis_lock_t::both &&
			       routes_text( old ).find( "divider" ) == std::string::npos ) )
				return false;

			const snap_step_t step = recorded_step( -95.0f, 270.0f, 12.5f, -190.0f );
			return step.m_kind == snap_kind_t::snap && step.m_from_pitch == -89.0f &&
			       close( step.m_from_yaw, -90.0f ) && step.m_to_pitch == 12.5f && close( step.m_to_yaw, 170.0f ) &&
			       step.m_hint == "1 down 1 right" &&
			       direction_hint( step_of( 89.0f, 45.0f, -20.0f, -160.0f ) ) == "1 up 1 left" &&
			       direction_hint( step_of( -89.0f, 0.0f, -80.0f, -10.0f, snap_kind_t::snap,
			                                axis_lock_t::yaw_only ) ) == "1 right" &&
			       std::string{ kind_label( snap_kind_t::mini ) } == "Mini-snap" && kinds_in_order( ) &&
			       locks_in_order( ) && kind_pickable( snap_kind_t::mini ) && !kind_pickable( snap_kind_t::turn ) &&
			       !kind_pickable( snap_kind_t::fixed ) &&
			       std::string{ kind_label( snap_kind_t::fixed ) } == "Set sensitivity";
		}

		// Record snap from this view: in Run mode as in Practice; two presses add a
		// step from the first view to the second to the player's route for
		// the map, which then arms before srconfigs' own.
		struct recorder_rig_t {
			Events                     m_events;
			Config                     m_config;
			viewsnaps::Viewsnaps       m_snaps;
			float                      m_pitch{ 89.0f };
			float                      m_yaw{ 45.0f };
			std::string                m_map{ "sp_a2_bts3" };
			std::vector< std::string > m_toasts;
		};

		// the recorder rig's sources: nothing to read from the console, toasts kept.
		bool accept_command( void*, const char* ) {
			return true;
		}

		bool no_cvar( void*, const char*, float& ) {
			return false;
		}

		void keep_toast( void* context, const char* text, bool ) {
			static_cast< recorder_rig_t* >( context )->m_toasts.emplace_back( text );
		}

		void recorder_where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			here      = { single_player | challenge_mode, static_cast< recorder_rig_t* >( context )->m_map };
			challenge = true;
			category  = "sp_cm";
		}

		bool read_view( void* context, float& pitch, float& yaw ) {
			pitch = static_cast< recorder_rig_t* >( context )->m_pitch;
			yaw   = static_cast< recorder_rig_t* >( context )->m_yaw;

			return true;
		}

		void collect_into_rig( viewsnaps::sources_t& sources ) {
			sources.m_run   = accept_command;
			sources.m_cvar  = no_cvar;
			sources.m_toast = keep_toast;
			sources.m_where = recorder_where;
		}

		// Run mode records too: it only reads the view. on the base set the snap starts a route of the player's,
		// and the whole set, base routes and theirs, becomes their own file.
		bool records_first_snap( recorder_rig_t& rig, std::size_t base_count ) {
			// Run mode records too: it only reads the view (the rig starts in Run mode).
			// on the base set the snap starts a route of the player's, and the
			// whole set becomes their own file: base routes and theirs.
			if( !( base_count > 0 && rig.m_snaps.may_record( ) && rig.m_snaps.action( "record" ) &&
			       rig.m_snaps.recording( ) ) )
				return false;

			// the second press adds the step to a file of the player's.
			rig.m_pitch = -20.0f;
			rig.m_yaw   = 200.0f;
			if( !( rig.m_snaps.record( ) && !rig.m_snaps.recording( ) &&
			       rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user &&
			       rig.m_snaps.map_set( ).size( ) == base_count + 1 ) )
				return false;

			const snap_route_t& mine = *rig.m_snaps.map_set( ).back( );
			if( !( mine.m_places.m_maps.size( ) == 1 && mine.m_places.m_maps[ 0 ] == "sp_a2_bts3" &&
			       mine.m_steps.size( ) == 1 && mine.m_steps[ 0 ].m_from_pitch == 89.0f &&
			       mine.m_steps[ 0 ].m_from_yaw == 45.0f && mine.m_steps[ 0 ].m_to_pitch == -20.0f &&
			       close( mine.m_steps[ 0 ].m_to_yaw, -160.0f ) && !mine.m_builtin &&
			       rig.m_snaps.editing( ) == static_cast< std::int32_t >( base_count ) ) )
				return false;

			return true;
		}

		// a second snap joins the route; an emptied set is still theirs, and Reset to base brings the base set back.
		bool keeps_recorded_set( recorder_rig_t& rig, const std::string& user, std::size_t base_count ) {
			// a second snap goes to the same route, marked for the panel; the map's file keeps the set.
			if( !( rig.m_snaps.recorded_index( ) == 0 && rig.m_snaps.record( ) && rig.m_snaps.record( ) &&
			       rig.m_snaps.map_set( ).back( )->m_steps.size( ) == 2 && rig.m_snaps.recorded_index( ) == 1 ) )
				return false;

			const std::vector< snap_route_t > saved = read_route_folder( user, false );
			if( !( saved.size( ) == base_count + 1 && saved.back( ).m_steps.size( ) == 2 &&
			       std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) ) )
				return false;

			// the player's set replaces the base set as a whole: an empty one is still theirs.
			if( !( rig.m_snaps.save_set( { } ) && rig.m_snaps.map_set( ).empty( ) && !rig.m_snaps.route( ) &&
			       rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user &&
			       std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) ) )
				return false;

			// Reset to base deletes their file only: the base set is back.
			if( !( rig.m_snaps.reset_to_base( ) && rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::base &&
			       rig.m_snaps.map_set( ).size( ) == base_count && rig.m_snaps.route( ) &&
			       rig.m_snaps.route( )->m_builtin &&
			       !std::filesystem::exists( std::filesystem::u8path( user + "/sp_a2_bts3.viewsnaps.json" ) ) &&
			       !rig.m_snaps.reset_to_base( ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a file from before sets: the base routes it didn't replace join it once, after its own, and it is rewritten.
		bool adopts_old_file( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			// a file from before sets sat beside the base routes: the base routes
			// it didn't replace join it once, after its own, and it is rewritten.
			std::vector< snap_route_t > old{ *find_route( srconfigs_routes( ), "sp_a3_crazy_box", "hard" ) };
			old[ 0 ].m_steps.resize( 1 );
			old[ 0 ].m_builtin = false;
			snap_route_t extra = old[ 0 ];
			extra.m_name       = "Mine";
			extra.m_choice.clear( );
			old.push_back( extra );
			std::string text = route_file_text( old, { } );
			text.replace( text.find( "\"version\": " + std::to_string( file_version ) ), 12, "\"version\": 1" );
			if( !( write_file( user + "/sp_a3_crazy_box.viewsnaps.json", text ) && rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_map        = "sp_a3_crazy_box";
			const auto crazy = rig.m_snaps.map_set( );
			if( !( rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::user && crazy.size( ) == 4 &&
			       crazy[ 0 ]->m_variant == "hard" && crazy[ 0 ]->m_steps.size( ) == 1 &&
			       crazy[ 1 ]->m_name == "Mine" && crazy[ 2 ]->m_variant == "easy" && crazy[ 3 ]->m_variant == "cm" ) )
				return false;

			std::string again;
			if( !( read_file( user + "/sp_a3_crazy_box.viewsnaps.json", again ) &&
			       again.find( "\"version\": 3" ) != std::string::npos ) )
				return false;

			rig.m_snaps.remove( );
			if( !( rig.m_snaps.install( sources ) && rig.m_snaps.map_set( ).size( ) == 4 ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a version 2 file keeps its routes and is written again: its yaw_only snap as a pitch-locked one.
		bool rewrites_version_2( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			std::string again;

			// a version 2 file keeps its routes and is written again: its
			// yaw_only snap as a pitch-locked snap, its own divider gone.
			if( !( write_file(
			           user + "/sp_a3_crazy_box.viewsnaps.json",
			           "{ \"version\": 2, \"routes\": [ { \"name\": \"Two\", \"maps\": [ \"sp_a3_crazy_box\" ], "
			           "\"steps\": [ { \"kind\": \"yaw_only\", \"to_yaw\": 90, \"divider\": 750 } ] } ] }" ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_map = "sp_a3_crazy_box";

			if( !( rig.m_snaps.map_set( ).size( ) == 1 &&
			       rig.m_snaps.map_set( )[ 0 ]->m_steps[ 0 ].m_lock == axis_lock_t::yaw_only &&
			       read_file( user + "/sp_a3_crazy_box.viewsnaps.json", again ) &&
			       again.find( "\"version\": 3" ) != std::string::npos &&
			       again.find( "\"lock\": \"yaw\"" ) != std::string::npos &&
			       again.find( "divider" ) == std::string::npos ) )
				return false;

			rig.m_snaps.remove( );
			rig.m_map = "sp_a2_bts3";

			return true;
		}

		// routes an older version kept in the config move into the files, each map's joining its set.
		bool moves_config_routes( recorder_rig_t& rig, viewsnaps::sources_t& sources, const std::string& user ) {
			// routes an older version kept in the config move into the files
			// at the next start, each map's joining its set, and the setting empties.
			std::vector< snap_route_t > old = srconfigs_routes( );
			old.resize( 2 );
			const setting_id_t setting = rig.m_config.find( routes_setting );
			if( !( setting != invalid_setting && rig.m_config.set_text( setting, routes_text( old ).c_str( ) ) &&
			       rig.m_snaps.install( sources ) ) )
				return false;

			if( !( std::string{ rig.m_config.text( setting ) } == "[]" &&
			       std::filesystem::exists(
			           std::filesystem::u8path( user + "/" + old[ 0 ].m_places.m_maps[ 0 ] + ".viewsnaps.json" ) ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// Record snap from this view: two presses add a step from the first view to the second to the player's route
		// for the map, which then arms before srconfigs' own.
		bool test_recorder( ) {
			// a rig with a user folder of its own and a view to record.
			recorder_rig_t       rig;
			TempFolder           data{ "viewsnaps_recorder" };
			const std::string    base = base_folder( );
			const std::string    user = data.file( "viewsnaps/user" );
			viewsnaps::sources_t sources{ };
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = base.c_str( );
			sources.m_user_folder = user.c_str( );
			collect_into_rig( sources );
			sources.m_view = read_view;

			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			// the map starts on the base set's built-in route.
			rig.m_events.dispatch( level_start_event_t{ "sp_a2_bts3", 1 } );
			const snap_route_t* builtin = rig.m_snaps.route( );
			if( !( builtin && builtin->m_builtin ) )
				return false;

			if( !( rig.m_snaps.origin( ) == Viewsnaps::set_origin_t::base && rig.m_snaps.base_available( ) ) )
				return false;

			const std::size_t base_count = rig.m_snaps.map_set( ).size( );

			return records_first_snap( rig, base_count ) && keeps_recorded_set( rig, user, base_count ) &&
			       adopts_old_file( rig, sources, user ) && rewrites_version_2( rig, sources, user ) &&
			       moves_config_routes( rig, sources, user );
		}

		// the route a map arms is picked per map and kept (viewsnaps.picks);
		// Try snap picks the route and arms, and says why when it can't.
		snap_route_t page_route( const char* name, std::size_t steps, bool builtin ) {
			snap_route_t made;
			made.m_name = name;
			made.m_steps.resize( steps );
			made.m_builtin = builtin;

			return made;
		}

		// the Settings page's rows: the player's routes first, a base route its
		// map's own file replaces can't be used, and the pick marks the one in
		// use; without one, the map's first route is (it arms there).
		bool test_page_rows( ) {
			std::vector< route_file_t > yours{
			    { "sp_a2_bts3", 2, { page_route( "Mine", 1, false ), page_route( "Other", 2, false ) } } };
			std::vector< route_file_t > base{
			    { "sp_a2_bts3", 2, { page_route( "Base", 1, true ) } },
			    { "sp_a3_jump_intro", 2, { page_route( "Jump", 3, true ), page_route( "Jump 2", 1, true ) } } };

			std::vector< page_row_t > rows = list_rows(
			    yours, base, picks_set( "", "sp_a2_bts3", pick_key( yours[ 0 ].m_routes[ 1 ] ) ), "sp_a2_bts3" );
			if( !( rows.size( ) == 5 && rows[ 0 ].m_yours && rows[ 0 ].m_first && rows[ 0 ].m_can_use &&
			       !rows[ 0 ].m_used && rows[ 1 ].m_used && !rows[ 1 ].m_first && rows[ 0 ].m_current ) )
				return false;

			if( !( !rows[ 2 ].m_yours && rows[ 2 ].m_first_base && rows[ 2 ].m_replaced && !rows[ 2 ].m_can_use &&
			       !rows[ 2 ].m_used ) )
				return false;

			if( !( !rows[ 3 ].m_current && !rows[ 3 ].m_can_use && rows[ 3 ].m_used && rows[ 4 ].m_can_use &&
			       !rows[ 4 ].m_used && rows[ 4 ].m_index == 4 && !rows[ 3 ].m_first_base && rows[ 4 ].m_route == 1 ) )
				return false;

			// Loaded now marks what arms on the map loaded now: the picked route
			// only, never its map's first route or the base route its file replaces.
			if( !( !rows[ 0 ].m_loaded && rows[ 1 ].m_loaded && !rows[ 2 ].m_loaded && !rows[ 3 ].m_loaded &&
			       !rows[ 4 ].m_loaded ) )
				return false;

			rows = list_rows( yours, base, "", "sp_a2_bts3" );
			if( !( rows[ 0 ].m_loaded && !rows[ 1 ].m_loaded && !rows[ 2 ].m_loaded ) )
				return false;

			rows = list_rows( { }, base, "", "sp_a3_jump_intro" );
			if( !( !rows[ 0 ].m_loaded && rows[ 1 ].m_loaded && !rows[ 2 ].m_loaded ) )
				return false;

			rows = list_rows( { }, base, "", "" );
			if( !( rows.size( ) == 3 && rows[ 0 ].m_first_base && !rows[ 0 ].m_replaced && rows[ 0 ].m_used &&
			       rows[ 1 ].m_used && !rows[ 2 ].m_used ) )
				return false;

			// a pick of a route the map no longer has falls back to its first.
			rows = list_rows( { }, base, picks_set( "", "sp_a3_jump_intro", "srconfigs:Gone" ), "" );
			if( !( rows[ 1 ].m_used && !rows[ 2 ].m_used ) )
				return false;

			return true;
		}

		snap_route_t choice_route( const char* variant, settings::condition_t where, bool builtin,
		                           const char* name = "Secret Panel" ) {
			snap_route_t made;
			made.m_name           = name;
			made.m_choice         = *variant ? "viewsnap_secret_panel" : "";
			made.m_variant        = variant;
			made.m_places.m_where = where;
			made.m_places.m_maps  = { "sp_a1_intro7" };
			made.m_builtin        = builtin;
			made.m_steps.resize( 2 );

			return made;
		}

		// routes of one map that share a name: each is told apart by
		// its variant or place, Use's pick marks only its own choice, and a
		// map's name shows once.
		bool test_page_choices( ) {
			const std::vector< route_file_t > base{
			    { "sp_a1_intro7",
			      2,
			      { choice_route( "pancake", anywhere, true ), choice_route( "syrup", anywhere, true ),
			        choice_route( "waffle", fullgame, true ), choice_route( "waffle", challenge_mode, true ) } },
			    { "mp_coop_tbeam_polarity",
			      2,
			      { choice_route( "", orange, true, "Coop Polarity" ),
			        choice_route( "", blue, true, "Coop Polarity" ) } } };

			// no pick: the first route's choice is in use, the others can be used.
			std::vector< page_row_t > rows = list_rows( { }, base, "", "" );
			if( !( rows.size( ) == 6 && rows[ 0 ].m_used && !rows[ 1 ].m_used && rows[ 1 ].m_can_use &&
			       !rows[ 2 ].m_used && !rows[ 3 ].m_used ) )
				return false;

			if( !( std::string{ rows[ 0 ].m_name } == "Pancake" && std::string{ rows[ 2 ].m_name } == "Waffle" &&
			       std::string{ rows[ 0 ].m_title } == settings::map_label( "sp_a1_intro7" ) ) )
				return false;

			// the polarity routes share their key: both in use in their colour, neither repeats the map's name.
			if( !( rows[ 4 ].m_used && rows[ 5 ].m_used && !rows[ 4 ].m_can_use && !rows[ 5 ].m_can_use &&
			       !rows[ 4 ].m_name[ 0 ] &&
			       std::string{ rows[ 4 ].m_title } == settings::map_label( "mp_coop_tbeam_polarity" ) &&
			       std::string{ rows[ 4 ].m_detail }.find( settings::place_label( { orange, {} } ) ) == 0 &&
			       std::string{ rows[ 5 ].m_detail }.find( settings::place_label( { blue, {} } ) ) == 0 ) )
				return false;

			// both colours arm on the map loaded now, so both are Loaded now.
			rows = list_rows( { }, base, "", "mp_coop_tbeam_polarity" );
			if( !( !rows[ 0 ].m_loaded && rows[ 4 ].m_loaded && rows[ 5 ].m_loaded ) )
				return false;

			// the pick of the second route marks it alone; a waffle pick marks both of its places.
			rows = list_rows( { }, base, picks_set( "", "sp_a1_intro7", pick_key( base[ 0 ].m_routes[ 1 ] ) ), "" );
			if( !( !rows[ 0 ].m_used && rows[ 1 ].m_used && !rows[ 2 ].m_used && rows[ 1 ].m_route == 1 ) )
				return false;

			rows = list_rows( { }, base, picks_set( "", "sp_a1_intro7", pick_key( base[ 0 ].m_routes[ 3 ] ) ), "" );
			if( !( !rows[ 0 ].m_used && !rows[ 1 ].m_used && rows[ 2 ].m_used && rows[ 3 ].m_used ) )
				return false;

			// the player's copy of a base route keeps its pick, and its name stays
			// unrepeated; a route of their own shows its name.
			std::vector< route_file_t > yours{
			    { "mp_coop_tbeam_polarity",
			      2,
			      { choice_route( "", orange, false, "Coop Polarity" ), choice_route( "", blue, false, "Mine" ) } } };
			rows = list_rows( yours, base, picks_set( "", "mp_coop_tbeam_polarity", "srconfigs:Coop Polarity" ), "" );
			if( !( rows[ 0 ].m_used && !rows[ 1 ].m_used && rows[ 1 ].m_can_use && !rows[ 0 ].m_name[ 0 ] &&
			       std::string{ rows[ 1 ].m_name } == "Mine" ) )
				return false;

			if( !( rows[ 6 ].m_replaced && !rows[ 6 ].m_used && !rows[ 7 ].m_used ) )
				return false;

			// a route's own name: its variant, short ones in capitals, else its name.
			snap_route_t named = choice_route( "cm", anywhere, true );
			if( !( route_label( named ) == "CM" &&
			       route_label( choice_route( "pancake", anywhere, true ) ) == "Pancake" ) )
				return false;

			named.m_variant.clear( );
			if( !( route_label( named ) == "Secret Panel" ) )
				return false;

			named.m_name.clear( );
			if( !( route_label( named ) == "Route" && used_pick( { }, "srconfigs:x" ).empty( ) ) )
				return false;

			return true;
		}

		// srconfigs' choice picks first (Easy); picking Hard arms it, is kept across a load and follows the map's
		// settings row. Try snap with viewsnaps off says so.
		bool picks_from_choice( recorder_rig_t& rig ) {
			// srconfigs' choice picks first: Easy, one snap.
			const snap_route_t* easy = rig.m_snaps.route( );
			const snap_route_t* hard = find_route( rig.m_snaps.routes( ), "sp_a3_crazy_box", "hard" );
			if( !( easy && easy->m_variant == "easy" && hard && rig.m_snaps.holds_here( *hard ) ) )
				return false;

			// picking Hard arms it here, and the pick is kept across a load.
			if( !( rig.m_snaps.pick( *hard ) && rig.m_snaps.route( ) == hard ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( rig.m_snaps.route( ) == hard &&
			       picks_get( rig.m_config.text( rig.m_config.find( picks_setting ) ), "sp_a3_crazy_box" ) ==
			           "srconfigs:viewsnap_crazy_box=hard" ) )
				return false;

			// the map's route row (it has three routes) follows the pick and sets it; a map with one route has no row.
			const setting_id_t row = rig.m_config.find( "viewsnap_route_sp_a3_crazy_box" );
			if( !( row != invalid_setting && rig.m_config.info( row )->m_choice_count == 3 &&
			       std::string{ rig.m_config.text( row ) } == "viewsnap_crazy_box=hard" &&
			       // the row is labelled with the map, each choice with the route's own name.
			       std::string{ rig.m_config.info( row )->m_label } == settings::map_label( "sp_a3_crazy_box" ) &&
			       std::string{ rig.m_config.info( row )->m_choices[ 2 ].m_label } == "CM" &&
			       rig.m_config.find( "viewsnap_route_sp_a2_bts3" ) == invalid_setting &&
			       rig.m_config.set_text( row, "viewsnap_crazy_box=cm" ) && rig.m_snaps.route( ) &&
			       rig.m_snaps.route( )->m_variant == "cm" &&
			       picks_get( rig.m_config.text( rig.m_config.find( picks_setting ) ), "sp_a3_crazy_box" ) ==
			           "srconfigs:viewsnap_crazy_box=cm" &&
			       rig.m_snaps.pick( *hard ) && std::string{ rig.m_config.text( row ) } == "viewsnap_crazy_box=hard" ) )
				return false;

			// Try snap with viewsnaps off says so and arms nothing.
			const std::size_t toasts = rig.m_toasts.size( );
			if( !( !rig.m_snaps.try_step( *easy, 0 ) && rig.m_toasts.size( ) == toasts + 1 && !rig.m_snaps.armed( ) &&
			       rig.m_snaps.route( ) == hard ) )
				return false;

			// a route for another map isn't picked.
			const snap_route_t* other = find_route( rig.m_snaps.routes( ), "sp_a2_bts3", "" );
			if( !( other && !rig.m_snaps.pick( *other ) && rig.m_snaps.route( ) == hard ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a value the retired choice settings kept becomes the map's pick once, unless it has one.
		bool moves_retired_choice( recorder_rig_t& rig, viewsnaps::sources_t& sources ) {
			// a value the retired choice settings kept becomes the map's pick
			// once, unless it has one, and the setting empties.
			const setting_id_t picks   = rig.m_config.find( picks_setting );
			const setting_id_t retired = rig.m_config.find( "viewsnap_crazy_box" );
			if( !( retired != invalid_setting && rig.m_config.set_text( picks, "" ) &&
			       rig.m_config.set_text( retired, "CM" ) && rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );
			if( !( rig.m_snaps.route( ) && rig.m_snaps.route( )->m_variant == "cm" &&
			       std::string{ rig.m_config.text( retired ) }.empty( ) &&
			       picks_get( rig.m_config.text( picks ), "sp_a3_crazy_box" ) == "srconfigs:viewsnap_crazy_box=cm" ) )
				return false;

			rig.m_snaps.remove( );
			if( !( rig.m_config.set_text( picks, "sp_a3_crazy_box yours:Mine\n" ) &&
			       rig.m_config.set_text( retired, "hard" ) && rig.m_snaps.install( sources ) &&
			       picks_get( rig.m_config.text( picks ), "sp_a3_crazy_box" ) == "yours:Mine" ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// the route a map arms is picked per map and kept (viewsnaps.picks); Try snap picks the route and arms, and
		// says why when it can't.
		bool test_picks( ) {
			// the kept text of the picks.
			if( !( picks_get( picks_set( picks_set( "", "a", "srconfigs:x=1" ), "b", "yours:B" ), "a" ) ==
			           "srconfigs:x=1" &&
			       picks_get( picks_set( "a srconfigs:x=1\n", "a", "yours:A" ), "a" ) == "yours:A" &&
			       picks_get( "a k\n", "b" ).empty( ) ) )
				return false;

			// a rig on Crazy Box.
			recorder_rig_t       rig;
			const std::string    routes = base_folder( );
			viewsnaps::sources_t sources{ };
			rig.m_map             = "sp_a3_crazy_box";
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = routes.c_str( );
			collect_into_rig( sources );

			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 1 } );

			return picks_from_choice( rig ) && moves_retired_choice( rig, sources );
		}

		// a <map>.viewsnaps.json file and a folder of them, as the trigger sets keep theirs.
		bool test_route_files( ) {
			std::vector< snap_route_t > routes = srconfigs_routes( );
			std::vector< snap_route_t > back;
			if( !( parse_route_file( route_file_text( routes, "credit" ), back ) && back.size( ) == routes.size( ) &&
			       back[ 4 ].m_name == routes[ 4 ].m_name &&
			       back[ 4 ].m_steps.size( ) == routes[ 4 ].m_steps.size( ) ) )
				return false;

			if( !( !parse_route_file( "{ \"version\": " + std::to_string( file_version + 1 ) + ", \"routes\": [ ] }",
			                          back ) &&
			       !parse_route_file( "not json", back ) ) )
				return false;

			// a minisnap kept before the mini kind ("mini" set on a full step) reads as one.
			if( !( parse_route_file( "{ \"version\": 1, \"routes\": [ { \"name\": \"Old\", \"maps\": [ "
			                         "\"sp_a3_jump_intro\" ], \"steps\": [ { \"kind\": \"full\", \"mini\": 2 } ] } ] }",
			                         back ) &&
			       back.size( ) == 1 && back[ 0 ].m_steps[ 0 ].m_kind == snap_kind_t::mini ) )
				return false;

			// one file per map; a map with no routes left loses its file.
			TempFolder        root{ "viewsnaps_files" };
			const std::string folder = root.file( "user" );
			routes = { *find_route( routes, "sp_a1_intro4" ), *find_route( routes, "sp_a3_crazy_box", "easy" ),
			           *find_route( routes, "sp_a3_crazy_box", "hard" ) };
			if( !( write_route_folder( folder, routes ) && read_route_folder( folder, false ).size( ) == 3 ) )
				return false;

			routes.erase( routes.begin( ) );
			if( !( write_route_folder( folder, routes ) && read_route_folder( folder, false ).size( ) == 2 ) )
				return false;

			std::size_t files{ };

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ) ) )
				files += entry.path( ).filename( ).u8string( ).find( ".viewsnaps.json" ) != std::string::npos ? 1 : 0;

			if( !( files == 1 ) )
				return false;

			// a map name that isn't a plain file name is never a path.
			routes[ 0 ].m_places.m_maps = { "../escape" };
			if( !( write_route_folder( folder, routes ) &&
			       !std::filesystem::exists( std::filesystem::u8path( root.file( "escape.viewsnaps.json" ) ) ) ) )
				return false;

			return true;
		}

		// the shipped base set is exactly what tools/viewsnaps_import makes of
		// srconfigs' viewsnap.cfg; run it to regenerate src/features/viewsnaps/base.
		bool test_base_set( ) {
			// the shipped manifest, and the base set made again from srconfigs.
			TempFolder         root{ "viewsnaps_base" };
			const std::string  folder = root.file( "base" );
			upstream::commit_t shipped;
			if( !( upstream::read_manifest( base_folder( ), base_upstream, shipped ) &&
			       shipped.m_commit == "e27e63b48ee462a2efcac97b287f13661dedf105" ) )
				return false;

			if( !( write_base( srconfigs_routes( ), shipped, folder ) ) )
				return false;

			// every shipped file is what was made, and nothing more was made.
			std::size_t     files{ };
			std::error_code error;

			for( const auto& entry :
			     std::filesystem::directory_iterator( std::filesystem::u8path( base_folder( ) ), error ) ) {
				const std::string name = entry.path( ).filename( ).u8string( );
				++files;

				if( read_text( entry.path( ).u8string( ) ) != read_text( folder + "/" + name ) ) {
					std::printf( "    %s differs from what viewsnaps_import makes\n", name.c_str( ) );
					return false;
				}
			}

			std::size_t made{ };

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ), error ) )
				made += entry.is_regular_file( ) ? 1 : 0;

			return files == made && files >= 15 &&
			       read_route_folder( base_folder( ), true ).size( ) == srconfigs_routes( ).size( );
		}

		// ---- the base set in user data, updated online -------------------------------

		// a GitHub that serves one srconfigs commit: its commit and its
		// viewsnap.cfg; anything else is a 404. counts every request.
		struct fake_srconfigs_t {
			std::string                m_commit;
			std::string                m_date;  // the committer date
			std::string                m_cfg;   // viewsnap.cfg's text; empty answers 404
			std::size_t                m_requests{ };
			std::vector< std::string > m_agents;
		};

		fake_srconfigs_t make_srconfigs( const char* commit, const char* date, std::string cfg ) {
			fake_srconfigs_t github;
			github.m_commit = commit;
			github.m_date   = date;
			github.m_cfg    = std::move( cfg );

			return github;
		}

		os::http_response_t fake_fetch( void* context, const os::http_request_t& request ) {
			auto*             github = static_cast< fake_srconfigs_t* >( context );
			const std::string url    = request.m_url;
			++github->m_requests;
			github->m_agents.emplace_back( request.m_user_agent ? request.m_user_agent : "" );

			// the two addresses it serves.
			std::string body;

			if( url == "https://api.github.com/repos/p2sr/srconfigs/commits/HEAD" )
				body = R"({ "sha": ")" + github->m_commit + R"(", "commit": { "committer": { "date": ")" +
				       github->m_date + R"(" } } })";
			else if( url == "https://raw.githubusercontent.com/p2sr/srconfigs/" + github->m_commit +
			                    "/srconfigs/viewsnap.cfg" )
				body = github->m_cfg;

			// anything else is a 404.
			os::http_response_t response;

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			response.m_status = os::http_status_t::ok;
			response.m_code   = 200;

			return response;
		}

		upstream::options_t fake_options( fake_srconfigs_t& github, std::int64_t now ) {
			return { &fake_fetch, &github, "P2SR-Client/test", now, nullptr };
		}

		std::vector< std::string > folder_names( const std::string& folder ) {
			std::vector< std::string > names;
			std::error_code            error;

			for( const auto& entry : std::filesystem::directory_iterator( std::filesystem::u8path( folder ), error ) )
				names.push_back( entry.path( ).filename( ).u8string( ) );

			std::sort( names.begin( ), names.end( ) );
			return names;
		}

		// a shipped base set of srconfigs' routes from commit at committed_at.
		bool write_shipped( const std::string& folder, const char* commit, std::int64_t committed_at ) {
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( folder ), error );

			return write_base( srconfigs_routes( ), { commit, committed_at }, folder );
		}

		// nothing installed yet: the shipped set is read, installed once, and a damaged file is put back.
		bool installs_shipped_base( const std::string& shipped, const std::string& user_data ) {
			const std::string base = installed_base( user_data.c_str( ) );

			// nothing installed yet: the shipped set is read.
			if( !( base_to_read( shipped.c_str( ), user_data.c_str( ) ) == shipped ) )
				return false;

			upstream::install_t installed;
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_sets >= 15 &&
			       installed.m_updated == installed.m_sets && installed.m_problem.empty( ) &&
			       folder_names( base ) == folder_names( shipped ) &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == base ) )
				return false;

			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_updated == 0 ) )
				return false;

			// a damaged file is put back.
			if( !( write_file( base + "/sp_a2_bts3.viewsnaps.json", "broken" ) &&
			       install_base( shipped.c_str( ), user_data.c_str( ), installed ) &&
			       installed.m_updated == installed.m_sets &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ) ==
			           read_text( shipped + "/sp_a2_bts3.viewsnaps.json" ) ) )
				return false;

			return true;
		}

		// viewsnap.cfg with every sar_on_load line but Column Blocker's dropped.
		std::string column_blocker_only( ) {
			const std::string cfg = read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) );
			std::string       column;

			// line by line.
			for( std::size_t at = 0, end = 0; at < cfg.size( ); at = end + 1 ) {
				end                    = std::min( cfg.find( '\n', at ), cfg.size( ) );
				const std::string line = cfg.substr( at, end - at );

				if( line.find( "sar_on_load" ) == std::string::npos ||
				    line.find( "sp_a2_column_blocker" ) != std::string::npos )
					column += line + "\n";
			}

			return column;
		}

		bool on_column_blocker( const snap_route_t& route ) {
			return file_map( route ) == "sp_a2_column_blocker";
		}

		// srconfigs moved on: the newer set replaces the installed one, and is asked for once a day.
		// leaves the fake GitHub's commit in commit.
		bool takes_newer_commit( const std::string& shipped, const std::string& user_data, std::string& commit ) {
			const std::string base = installed_base( user_data.c_str( ) );

			// at 2000 only Column Blocker's routes are left.
			fake_srconfigs_t   github = make_srconfigs( "2222222222222222222222222222222222222222",
			                                            "1970-01-01T00:33:20Z", column_blocker_only( ) );
			upstream::result_t result;
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 ), result ) && result.m_checked &&
			       result.m_updated && result.m_problem.empty( ) && result.m_commit == github.m_commit &&
			       github.m_requests == 2 && github.m_agents[ 0 ] == "P2SR-Client/test" ) )
				return false;

			// the manifest, the files and the routes read are the new commit's.
			upstream::commit_t manifest;
			if( !( upstream::read_manifest( base, base_upstream, manifest ) && manifest.m_commit == github.m_commit &&
			       manifest.m_committed_at == 2000 ) )
				return false;

			if( !( folder_names( base ) ==
			       std::vector< std::string >{ "sp_a2_column_blocker.viewsnaps.json", upstream::manifest_file } ) )
				return false;

			if( !( folder_names( user_data + "/viewsnaps" ) ==
			       std::vector< std::string >{ "base", "update.json", "user" } ) )
				return false;

			if( !( read_text( base + "/sp_a2_column_blocker.viewsnaps.json" ).find( "commit 2222222" ) !=
			       std::string::npos ) )
				return false;

			const std::vector< snap_route_t > all       = srconfigs_routes( );
			const auto                        on_column = std::count_if( all.begin( ), all.end( ), on_column_blocker );
			if( !( on_column > 0 &&
			       read_route_folder( base_to_read( shipped.c_str( ), user_data.c_str( ) ), true ).size( ) ==
			           static_cast< std::size_t >( on_column ) ) )
				return false;

			// within a day nothing is asked; after it, an unchanged upstream changes nothing.
			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + upstream::update_interval - 1 ),
			                    result ) &&
			       !result.m_checked && github.m_requests == 2 ) )
				return false;

			if( !( update_base( user_data.c_str( ), fake_options( github, 50000 + upstream::update_interval ),
			                    result ) &&
			       result.m_checked && !result.m_updated && github.m_requests == 3 ) )
				return false;

			commit = github.m_commit;

			return true;
		}

		// a client shipping the older commit leaves the download alone; one shipping a later commit replaces it.
		bool shipped_replaces_only_older( const std::string& shipped, const std::string& user_data,
		                                  const std::string& commit ) {
			const std::string   base = installed_base( user_data.c_str( ) );
			upstream::install_t installed;
			upstream::commit_t  manifest;

			// a client shipping the older commit leaves the download alone...
			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && installed.m_kept_newer &&
			       installed.m_updated == 0 && installed.m_commit == commit &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == base ) )
				return false;

			// ...and one shipping a later commit is read at once and replaces it.
			if( !( write_shipped( shipped, "3333333333333333333333333333333333333333", 3000 ) &&
			       base_to_read( shipped.c_str( ), user_data.c_str( ) ) == shipped ) )
				return false;

			if( !( install_base( shipped.c_str( ), user_data.c_str( ), installed ) && !installed.m_kept_newer &&
			       installed.m_updated == installed.m_sets &&
			       upstream::read_manifest( base, base_upstream, manifest ) &&
			       manifest.m_commit == "3333333333333333333333333333333333333333" &&
			       folder_names( base ) == folder_names( shipped ) ) )
				return false;

			return true;
		}

		// the shipped set is installed into user data and read from there; a newer srconfigs commit replaces it once a
		// day; an older shipped set never undoes that, a newer one does; viewsnaps/user/ never changes.
		bool test_base_install_and_update( ) {
			TempFolder        root{ "viewsnaps_update" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );

			if( !write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) )
				return false;

			// the player's own routes, which must survive every update.
			const std::string user_file = user_data + "/viewsnaps/user/sp_a2_bts3.viewsnaps.json";
			std::error_code   error;
			std::filesystem::create_directories( std::filesystem::u8path( user_data + "/viewsnaps/user" ), error );
			if( !( write_file( user_file, "{ \"version\": 3, \"routes\": [] }\n" ) ) )
				return false;

			// each step goes on from the one before.
			std::string commit;

			if( !( installs_shipped_base( shipped, user_data ) && takes_newer_commit( shipped, user_data, commit ) &&
			       shipped_replaces_only_older( shipped, user_data, commit ) ) )
				return false;

			return read_text( user_file ) == "{ \"version\": 3, \"routes\": [] }\n";
		}

		os::http_response_t offline_fetch( void*, const os::http_request_t& ) {
			os::http_response_t response;
			response.m_status = os::http_status_t::network_error;

			return response;
		}

		// the update failed saying why, and base/ is the shipped one with nothing left beside it.
		bool base_unchanged( const upstream::result_t& result, const char* problem, const std::string& user_data,
		                     const std::string& bts3 ) {
			const std::string  base = installed_base( user_data.c_str( ) );
			upstream::commit_t manifest;

			return !result.m_updated && result.m_problem.find( problem ) != std::string::npos &&
			       upstream::read_manifest( base, base_upstream, manifest ) &&
			       manifest.m_commit == "1111111111111111111111111111111111111111" &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ) == bts3 &&
			       folder_names( user_data + "/viewsnaps" ) == std::vector< std::string >{ "base", "update.json" };
		}

		// a download that fails anywhere leaves base/ as it was, says why, and
		// leaves nothing behind; a check that fails still counts for the day.
		bool test_base_update_failures( ) {
			TempFolder          root{ "viewsnaps_update_bad" };
			const std::string   user_data = root.file( "user data" );
			const std::string   shipped   = root.file( "shipped" );
			const std::string   base      = installed_base( user_data.c_str( ) );
			upstream::install_t installed;
			if( !( write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) &&
			       install_base( shipped.c_str( ), user_data.c_str( ), installed ) ) )
				return false;

			const std::string bts3 = read_text( base + "/sp_a2_bts3.viewsnaps.json" );

			fake_srconfigs_t   github = make_srconfigs( "2222222222222222222222222222222222222222",
			                                            "1970-01-01T00:33:20Z", "" );
			std::int64_t       now    = 100000;
			upstream::result_t result;

			// viewsnap.cfg answers 404.
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_checked &&
			       base_unchanged( result, "404", user_data, bts3 ) ) )
				return false;

			// the failed check still counts: nothing is asked again today.
			const std::size_t asked = github.m_requests;
			if( !( update_base( user_data.c_str( ), fake_options( github, now + 60 ), result ) && !result.m_checked &&
			       github.m_requests == asked ) )
				return false;

			// a file with no routes in it.
			now += upstream::update_interval;
			github.m_cfg = "// nothing here\n";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( result, "doesn't convert", user_data, bts3 ) ) )
				return false;

			// an unreadable commit answer, and no network at all.
			now += upstream::update_interval;
			github.m_cfg  = read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) );
			github.m_date = "yesterday";
			if( !( !update_base( user_data.c_str( ), fake_options( github, now ), result ) &&
			       base_unchanged( result, "unreadable", user_data, bts3 ) ) )
				return false;

			now += upstream::update_interval;
			upstream::options_t offline = fake_options( github, now );
			offline.m_fetch             = offline_fetch;

			if( !( !update_base( user_data.c_str( ), offline, result ) &&
			       base_unchanged( result, "network error", user_data, bts3 ) ) )
				return false;

			// with all fixed, it goes through.
			now += upstream::update_interval;
			github.m_date = "1970-01-01T00:33:20Z";

			return update_base( user_data.c_str( ), fake_options( github, now ), result ) && result.m_updated &&
			       read_text( base + "/sp_a2_bts3.viewsnaps.json" ).find( "commit 2222222" ) != std::string::npos;
		}

		// the worker asks the network only when given update options; the
		// row that allows it is on by default.
		bool test_base_update_worker( ) {
			TempFolder        root{ "viewsnaps_update_worker" };
			const std::string user_data = root.file( "user data" );
			const std::string shipped   = root.file( "shipped" );
			if( !( write_shipped( shipped, "1111111111111111111111111111111111111111", 1000 ) ) )
				return false;

			fake_srconfigs_t github = make_srconfigs( "1111111111111111111111111111111111111111",
			                                          "1970-01-01T00:16:40Z", "" );

			// without update options nothing is asked.
			BaseInstaller off;
			if( !( off.start( shipped.c_str( ), user_data.c_str( ) ) ) )
				return false;

			off.stop( );
			if( !( off.done( ) && !off.update_asked( ) && github.m_requests == 0 &&
			       off.result( ).m_updated == off.result( ).m_sets && off.result( ).m_sets > 0 ) )
				return false;

			// with them it asks once.
			BaseInstaller             on;
			const upstream::options_t options = fake_options( github, 1000000 );
			if( !( on.start( shipped.c_str( ), user_data.c_str( ), &options ) ) )
				return false;

			on.stop( );
			if( !( on.done( ) && on.update_asked( ) && on.update_result( ).m_checked &&
			       !on.update_result( ).m_updated && on.update_result( ).m_problem.empty( ) &&
			       github.m_requests == 1 ) )
				return false;

			// the row is on by default and turns it off.
			Config             config;
			const bool         enabled = base_updates_enabled( config );
			const setting_id_t setting = config.find( "viewsnaps_base_updates" );
			if( !( enabled && setting != invalid_setting &&
			       std::string{ config.info( setting )->m_section } == section && config.set_toggle( setting, false ) &&
			       !base_updates_enabled( config ) ) )
				return false;

			return true;
		}

		// turning the feature on leaves m_rawinput alone; arming sets it to 1
		// and Reset mouse puts the player's 0 back. like srconfigs, an armed
		// snap never notices the mouse: nothing says it landed and the next
		// snap arms only when the player asks.
		struct flow_rig_t {
			Events                     m_events;
			Config                     m_config;
			viewsnaps::Viewsnaps       m_snaps;
			float                      m_rawinput{ 0.0f };
			std::uint32_t              m_divider_x{ 1 };
			std::uint32_t              m_divider_y{ 1 };
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_commands;
		};

		bool flow_run( void* context, const char* command ) {
			auto& self = *static_cast< flow_rig_t* >( context );
			self.m_commands.emplace_back( command );

			if( std::string( command ).rfind( "m_rawinput ", 0 ) == 0 )
				self.m_rawinput = std::strtof( command + 11, nullptr );

			return true;
		}

		bool flow_cvar( void* context, const char* name, float& value ) {
			const std::string cvar = name;
			value                  = cvar == "m_rawinput"    ? static_cast< flow_rig_t* >( context )->m_rawinput
			                         : cvar == "sensitivity" ? 3.0f
			                         : cvar == "m_filter"    ? 0.0f
			                                                 : 0.022f;

			return true;
		}

		void flow_toast( void* context, const char* text, bool ) {
			static_cast< flow_rig_t* >( context )->m_toasts.emplace_back( text );
		}

		void flow_where( void*, settings::here_t& here, bool& challenge, std::string& category ) {
			here      = { single_player, "sp_a2_bts4" };
			challenge = false;
			category  = "fullgame";
		}

		void flow_divider( void* context, std::uint32_t x, std::uint32_t y ) {
			auto& self       = *static_cast< flow_rig_t* >( context );
			self.m_divider_x = x;
			self.m_divider_y = y;
		}

		// the armed snap shows its hint and stays however the player moves; the player arms the next, then resets.
		bool arms_and_steps( flow_rig_t& rig ) {
			// the first step's hint, and a divider armed for it.
			if( !( rig.m_snaps.hint( ).m_title == "Snap" && rig.m_snaps.hint( ).m_step == 1 &&
			       rig.m_snaps.hint( ).m_steps == 2 && rig.m_snaps.hint( ).m_label == "Move" &&
			       !rig.m_snaps.hint( ).m_move.empty( ) && rig.m_snaps.hint( ).m_note.empty( ) &&
			       rig.m_snaps.hint( ).m_shown ) )
				return false;

			if( !( rig.m_divider_x > 1 || rig.m_divider_y > 1 ) )
				return false;

			// frames pass and the player moves: nothing advances, the same snap stays armed.
			for( std::uint64_t frame = 2; frame < 100; ++frame )
				rig.m_events.dispatch( frame_event_t{ frame, 0.016f, nullptr } );

			if( !( rig.m_snaps.armed( ) && rig.m_snaps.hint( ).m_step == 1 ) )
				return false;

			// the player arms the next snap, then resets: the mouse comes back.
			if( !( rig.m_snaps.action( "next" ) && rig.m_snaps.hint( ).m_step == 2 &&
			       rig.m_snaps.hint( ).m_steps == 2 ) )
				return false;

			if( !( rig.m_snaps.action( "reset" ) && !rig.m_snaps.armed( ) && rig.m_divider_x == 1 &&
			       rig.m_divider_y == 1 && rig.m_rawinput == 0.0f ) )
				return false;

			return true;
		}

		// a restarted map and a reset run disarm and put the mouse values back at once.
		bool disarms_on_reset( flow_rig_t& rig ) {
			// a restarted map and a reset run disarm and put the mouse values back at once.
			for( int reset = 0; reset < 2; ++reset ) {
				if( !( rig.m_snaps.action( "next" ) && rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 ) )
					return false;

				rig.m_commands.clear( );

				if( reset == 0 )
					rig.m_events.dispatch( restart_event_t{ "sp_a2_bts4", 2 } );
				else
					rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 100 } );

				const bool sensitivity = std::find( rig.m_commands.begin( ), rig.m_commands.end( ),
				                                    std::string{ "sensitivity 3" } ) != rig.m_commands.end( );
				if( !( !rig.m_snaps.armed( ) && sensitivity && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
					return false;
			}

			return true;
		}

		// turning the feature on leaves m_rawinput alone; arming sets it to 1 and Reset mouse puts the player's 0 back.
		// like srconfigs, an armed snap never notices the mouse: the next one arms only when the player asks.
		bool test_arm_flow( ) {
			flow_rig_t           rig;
			const std::string    routes = base_folder( );
			viewsnaps::sources_t sources{ };

			// everything goes to the flow rig.
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = routes.c_str( );
			sources.m_run         = flow_run;
			sources.m_cvar        = flow_cvar;
			sources.m_toast       = flow_toast;
			sources.m_where       = flow_where;
			sources.m_set_divider = flow_divider;

			// in a map with the feature on.
			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a2_bts4", 1 } );
			rig.m_snaps.set_enabled( true );

			// the hint, like viewsnaps, is on by default.
			const setting_id_t hint = rig.m_config.find( hint_setting );
			if( !( hint != invalid_setting && rig.m_config.toggle( hint ) &&
			       feature_info( feature_t::viewsnaps ).m_default == 1 ) )
				return false;

			// the mouse is untouched until Arm next snap.
			if( !( rig.m_rawinput == 0.0f && rig.m_toasts.empty( ) ) )
				return false;

			if( !( rig.m_snaps.route( ) && rig.m_snaps.route( )->m_steps.size( ) == 2 && rig.m_snaps.action( "next" ) &&
			       rig.m_snaps.armed( ) && rig.m_rawinput == 1.0f ) )
				return false;

			if( !( arms_and_steps( rig ) && disarms_on_reset( rig ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// a challenge mode load arms Crazy Box's first snap at its map load,
		// before any frame of the map reads the mouse; the restart and
		// the timer reset told at the level start that follows, and the start
		// itself, leave it armed and set the divider no second time. a level
		// end's timer reset puts the mouse back, and a fullgame load arms
		// nothing at either event.
		struct cm_rig_t : flow_rig_t {
			bool         m_challenge{ true };
			std::int32_t m_divider_sets{ };
			float        m_sensitivity{ 3.0f };
			float        m_yaw{ 0.022f };

			// the console runs the queued commands, as the game does later in its frame.
			void run_console( ) {
				for( const std::string& command : m_commands ) {
					const std::size_t space = command.find( ' ' );
					const std::string name  = command.substr( 0, space );
					const float       value =
                        space == std::string::npos ? 0.0f : std::strtof( command.c_str( ) + space + 1, nullptr );

					if( name == "sensitivity" )
						m_sensitivity = value;
					else if( name == "m_yaw" )
						m_yaw = value;
				}

				m_commands.clear( );
			}
		};

		bool cm_run( void* context, const char* command ) {
			static_cast< cm_rig_t* >( context )->m_commands.emplace_back( command );

			return true;
		}

		bool cm_cvar( void* context, const char* name, float& value ) {
			const auto&       self = *static_cast< const cm_rig_t* >( context );
			const std::string cvar = name;
			value                  = cvar == "sensitivity"  ? self.m_sensitivity
			                         : cvar == "m_yaw"      ? self.m_yaw
			                         : cvar == "m_rawinput" ? 1.0f
			                                                : 0.022f;

			return cvar != "m_filter" && cvar != "m_customaccel";
		}

		void cm_where( void* context, settings::here_t& here, bool& challenge, std::string& category ) {
			challenge = static_cast< cm_rig_t* >( context )->m_challenge;
			here      = { challenge ? single_player | challenge_mode : single_player | fullgame, "sp_a3_crazy_box" };
			category  = challenge ? "sp_cm" : "fullgame";
		}

		void cm_divider( void* context, std::uint32_t x, std::uint32_t y ) {
			auto& self       = *static_cast< cm_rig_t* >( context );
			self.m_divider_x = x;
			self.m_divider_y = y;
			++self.m_divider_sets;
		}

		// the map load arms, setting the divider before the level's first frame; a CM restart's level start changes
		// nothing.
		bool load_arms_before_first_frame( cm_rig_t& rig ) {
			// the map load arms: the divider is set before the level's first frame.
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 1 &&
			       std::find( rig.m_commands.begin( ), rig.m_commands.end( ), std::string{ "m_customaccel 0" } ) !=
			           rig.m_commands.end( ) ) )
				return false;

			// a CM restart's level start: the restart and its timer reset come first; nothing changes.
			rig.m_events.dispatch( restart_event_t{ "sp_a3_crazy_box", 2 } );
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 100 } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 2 } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 1 ) )
				return false;

			rig.run_console( );
			if( !( rig.m_sensitivity != 3.0f ) )
				return false;

			return true;
		}

		// the level end's timer reset disarms; its commands still wait in the console when the next map load arms,
		// which keeps the player's values.
		bool level_end_disarms( cm_rig_t& rig ) {
			// the level end's timer reset disarms; its commands still wait in the
			// console when the next map load arms, which keeps the player's values.
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 200 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
				return false;

			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_x * rig.m_divider_y > 1 && rig.m_divider_sets == 3 ) )
				return false;

			rig.run_console( );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 3 } );
			if( !( rig.m_snaps.armed( ) && rig.m_divider_sets == 3 ) )
				return false;

			// Reset mouse gives the player's own back.
			if( !( rig.m_snaps.action( "reset" ) && !rig.m_snaps.armed( ) ) )
				return false;

			rig.run_console( );
			if( !( rig.m_sensitivity == 3.0f && rig.m_yaw == 0.022f ) )
				return false;

			return true;
		}

		// outside challenge mode neither event arms.
		bool fullgame_load_arms_nothing( cm_rig_t& rig ) {
			// outside challenge mode neither event arms.
			rig.m_challenge = false;
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a3_crazy_box" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a3_crazy_box", 4 } );
			if( !( !rig.m_snaps.armed( ) && rig.m_divider_x == 1 && rig.m_divider_y == 1 ) )
				return false;

			return true;
		}

		// a challenge mode load arms Crazy Box's first snap at its map load, before any frame of the map reads the
		// mouse. a level end's timer reset puts the mouse back, and a fullgame load arms nothing.
		bool test_cm_load_arms_first( ) {
			cm_rig_t             rig;
			const std::string    routes = base_folder( );
			viewsnaps::sources_t sources{ };
			rig.m_rawinput = 1.0f;

			// everything goes to the CM rig.
			sources.m_events      = &rig.m_events;
			sources.m_config      = &rig.m_config;
			sources.m_context     = &rig;
			sources.m_base_folder = routes.c_str( );
			sources.m_run         = cm_run;
			sources.m_cvar        = cm_cvar;
			sources.m_where       = cm_where;
			sources.m_set_divider = cm_divider;

			// the feature on, no map yet.
			if( !( rig.m_snaps.install( sources ) ) )
				return false;

			rig.m_events.dispatch( frame_event_t{ 1, 0.016f, nullptr } );
			rig.m_snaps.set_enabled( true );

			if( !( load_arms_before_first_frame( rig ) && level_end_disarms( rig ) &&
			       fullgame_load_arms_nothing( rig ) ) )
				return false;

			rig.m_snaps.remove( );

			return true;
		}

		// opt-in, like the triggers' live test: an empty file named
		// p2sr_live_tests in the working directory asks the real GitHub once.
		// a base set marked as older than any commit makes the update due.
		bool test_base_update_live( ) {
			std::error_code error;

			if( !std::filesystem::exists( "p2sr_live_tests", error ) )
				return true;

			// an installed set older than any commit.
			TempFolder        root{ "viewsnaps_update_live" };
			const std::string user_data = root.file( "user data" );
			const std::string base      = installed_base( user_data.c_str( ) );
			std::filesystem::create_directories( std::filesystem::u8path( base ), error );
			write_file( base + "/" + upstream::manifest_file,
			            upstream::write_manifest( base_upstream, { "0000000000000000000000000000000000000000", 1 } ) );

			// ask the real GitHub.
			upstream::result_t        result;
			const upstream::options_t options{ nullptr, nullptr, "P2SR-Client/live-test", unix_time( ), nullptr };
			const bool                ok     = update_base( user_data.c_str( ), options, result );
			const std::size_t         routes = read_route_folder( base, true ).size( );
			std::printf( "  live update: %s, %s, %zu routes%s%s\n", ok ? "ok" : "failed", result.m_commit.c_str( ),
			             routes, result.m_problem.empty( ) ? "" : ": ", result.m_problem.c_str( ) );

			return ok && result.m_updated && routes >= 15;
		}

		constexpr test_t tests[]{
		    { "viewsnaps srconfigs routes", test_parser },
		    { "viewsnaps every base set snap lands", test_every_route_lands },
		    { "viewsnaps clamp, wrap and one axis", test_axes },
		    { "viewsnaps values stay finite", test_finite },
		    { "viewsnaps route places", test_route_holds },
		    { "viewsnaps saved values", test_saved_values },
		    { "viewsnaps restore the exact sensitivity", test_restore_verbatim },
		    { "viewsnaps turn round trip lands exactly", test_turn_round_trip },
		    { "viewsnaps mini-snap chunkings", test_mini_chunkings },
		    { "viewsnaps auto count divider", test_auto_divider },
		    { "viewsnaps route for here", test_route_for },
		    { "viewsnaps load arming and hints", test_load_and_hints },
		    { "viewsnaps a CM load arms before the first input", test_cm_load_arms_first },
		    { "viewsnaps player routes in the config", test_player_routes_text },
		    { "viewsnaps record snap from this view", test_recorder },
		    { "viewsnaps route picked per map", test_picks },
		    { "viewsnaps route files", test_route_files },
		    { "viewsnaps page rows", test_page_rows },
		    { "viewsnaps page route choices", test_page_choices },
		    { "viewsnaps base set matches srconfigs", test_base_set },
		    { "viewsnaps base set installed and updated", test_base_install_and_update },
		    { "viewsnaps base update failures", test_base_update_failures },
		    { "viewsnaps base update worker", test_base_update_worker },
		    { "viewsnaps base update live", test_base_update_live },
		    { "viewsnaps raw input and arming by hand", test_arm_flow },
		};
	}

	// viewsnaps tests go here, in this file only.
	test_table_t viewsnaps_tests( ) noexcept {
		return make_table( tests );
	}
}
