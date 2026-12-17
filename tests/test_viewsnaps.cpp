#include "test_support.h"
#include "tests.h"
#include "viewsnaps/routes.h"
#include "viewsnaps/snap_math.h"
#include "viewsnaps/srconfigs_routes.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace viewsnaps;
		using namespace settings::only_in;

		std::vector< snap_route_t > srconfigs_routes( ) {
			return parse_srconfigs_routes( read_text( fixture_path( "fixtures/sar_import/srconfigs/srconfigs/viewsnap.cfg" ) ) );
		}

		const snap_route_t* find_route( const std::vector< snap_route_t >& routes, const char* map, const char* variant = "" ) {
			for( const snap_route_t& route : routes ) {
				if( route.m_places.m_maps.size( ) == 1 && route.m_places.m_maps[ 0 ] == map && route.m_variant == variant )
					return &route;
			}

			return nullptr;
		}

		snap_step_t step_of( float from_pitch, float from_yaw, float to_pitch, float to_yaw, snap_kind_t kind = snap_kind_t::full ) {
			snap_step_t step;
			step.m_from_pitch = from_pitch;
			step.m_from_yaw   = from_yaw;
			step.m_to_pitch   = to_pitch;
			step.m_to_yaw     = to_yaw;
			step.m_kind       = kind;

			return step;
		}

		bool close( float left, float right, float within = 0.0001f ) {
			return std::fabs( left - right ) <= within;
		}

		// the view one arm and its counts give, against the step's target.
		bool lands( const snap_step_t& step, float player_sensitivity ) {
			snap_values_t values;
			if( !snap_values( step, player_sensitivity, 500, values ) )
				return false;

			const view_t after = apply_counts( { clamp_pitch( step.m_from_pitch ), step.m_from_yaw }, values, values.m_counts_x, values.m_counts_y );
			const bool   pitch = step.m_kind == snap_kind_t::yaw_only || close( after.m_pitch, clamp_pitch( step.m_to_pitch ) );
			const bool   yaw   = step.m_kind == snap_kind_t::pitch_only || close( wrap_yaw( after.m_yaw - step.m_to_yaw ), 0.0f );
			if( !pitch || !yaw )
				std::printf( "    %g %g -> %g %g landed %.6f %.6f\n", step.m_from_pitch, step.m_from_yaw, step.m_to_pitch, step.m_to_yaw, after.m_pitch, after.m_yaw );
			return pitch && yaw;
		}

		bool test_parser( ) {
			const std::vector< snap_route_t > routes = srconfigs_routes( );
			bool                              ok     = routes.size( ) == 23;
			for( const snap_route_t& route : routes )
				ok = ok && route.m_builtin && !route.m_name.empty( ) && route.m_places.m_maps.size( ) == 1;

			// cm_only, the intro and its hints.
			const snap_route_t* column = find_route( routes, "sp_a2_column_blocker" );
			ok                         = ok && column && column->m_name == "Column Blocker" && column->m_places.m_where == challenge_mode && column->m_steps.size( ) == 6 && !column->m_auto_arm &&
			     column->m_intro == "do start, viewsnap_next" && column->m_steps[ 1 ].m_kind == snap_kind_t::turn && column->m_steps[ 1 ].m_turn == 2.0f &&
			     column->m_steps[ 2 ].m_hint == "1 down 1 left orange" && column->m_steps[ 3 ].m_from_pitch == -89.0f && column->m_steps[ 3 ].m_to_yaw == -179.765f;

			// non_cm_only, and its reset_sens-only step on the next map is no route.
			const snap_route_t* bts2 = find_route( routes, "sp_a2_bts2" );
			ok                       = ok && bts2 && bts2->m_places.m_where == fullgame && bts2->m_steps.size( ) == 2;
			const snap_route_t* bts3 = find_route( routes, "sp_a2_bts3" );
			ok                       = ok && bts3 && bts3->m_places.m_where == challenge_mode && bts3->m_steps.size( ) == 1 && bts3->m_steps[ 0 ].m_kind == snap_kind_t::fixed &&
			     bts3->m_steps[ 0 ].m_to_pitch == 1844.0f && bts3->m_steps[ 0 ].m_to_yaw == 0.022f && bts3->m_steps[ 0 ].m_divider == 0;

			// no filter, and a route srconfigs arms at a load.
			const snap_route_t* bts4   = find_route( routes, "sp_a2_bts4" );
			const snap_route_t* flings = find_route( routes, "sp_a3_speed_flings" );
			ok                         = ok && bts4 && bts4->m_places.m_where == anywhere && bts4->m_steps.size( ) == 2 && !bts4->m_auto_arm && flings && flings->m_auto_arm && flings->m_intro.empty( );

			// the hand-written sens_horiz_only_snap and minisnaps.
			const snap_route_t* intro = find_route( routes, "sp_a2_intro" );
			ok                        = ok && intro && intro->m_steps[ 0 ].m_kind == snap_kind_t::turn && close( intro->m_steps[ 0 ].m_turn, 0.439453f, 0.00001f );
			const snap_route_t* jump  = find_route( routes, "sp_a3_jump_intro" );
			ok                        = ok && jump && jump->m_places.m_where == fullgame && jump->m_steps[ 0 ].m_mini == 2.0f && jump->m_steps[ 0 ].m_hint == "minisnap seamshot";

			// choices: cond on srconfigs' svars, with cm_only and non_cm_only.
			const snap_route_t* easy   = find_route( routes, "sp_a3_crazy_box", "easy" );
			const snap_route_t* hard   = find_route( routes, "sp_a3_crazy_box", "hard" );
			const snap_route_t* cm     = find_route( routes, "sp_a3_crazy_box", "cm" );
			const snap_route_t* waffle = nullptr;
			std::size_t         waffles{ };
			for( const snap_route_t& route : routes ) {
				if( route.m_variant == "waffle" ) {
					++waffles;
					if( route.m_places.m_where == challenge_mode )
						waffle = &route;
				}
			}
			ok = ok && easy && hard && cm && easy->m_choice == "viewsnap_crazy_box" && easy->m_steps.size( ) == 1 && hard->m_steps.size( ) == 2 && cm->m_steps.size( ) == 3;
			ok = ok && waffles == 2 && waffle && waffle->m_steps.size( ) == 4 && waffle->m_steps[ 0 ].m_mini == 2.0f && waffle->m_steps[ 1 ].m_mini == 0.0f;

			// cat_only and non_cat_only, and the colours.
			std::size_t fans{ };
			bool        fan = true;
			for( const snap_route_t& route : routes ) {
				if( route.m_places.m_maps[ 0 ] != "mp_coop_fan" )
					continue;
				++fans;
				fan = fan && route.m_category == "solocoop";
				if( !route.m_not_category )
					fan = fan && route.m_places.m_where == ( fullgame | coop ) && route.m_steps.size( ) == 2 && route.m_steps[ 1 ].m_hint == "Orange 1 down 1 right";
				else
					fan = fan && ( route.m_places.m_where & colours ) && route.m_steps.size( ) == 1;
			}
			ok = ok && fans == 3 && fan;
			if( !ok )
				std::printf( "    %zu routes\n", routes.size( ) );

			return ok;
		}

		bool test_every_route_lands( ) {
			const std::vector< snap_route_t > routes = srconfigs_routes( );
			std::size_t                       snaps{ };
			bool                              ok = !routes.empty( );
			for( const snap_route_t& route : routes ) {
				for( const snap_step_t& step : route.m_steps ) {
					if( step.m_kind != snap_kind_t::full )
						continue;
					++snaps;
					for( const float sensitivity : { 0.5f, 1.0f, 2.37f, 6.0f } )
						ok = lands( step, sensitivity ) && ok;
				}
			}

			return ok && snaps >= 30;
		}

		bool test_axes( ) {
			snap_values_t values;
			bool          ok = true;

			// past the clamp: the view stops at it, and a from past it starts there.
			snap_step_t step = step_of( 0.0f, 0.0f, -95.0f, 0.0f );
			ok               = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == -1 && values.m_counts_x == 0 && values.m_yaw == 0.0f;
			ok               = ok && apply_counts( { 89.0f, 0.0f }, values, 0, 5 ).m_pitch == 89.0f;
			step             = step_of( 120.0f, 10.0f, 20.0f, 10.0f );
			ok               = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == -1 && values.m_divider == 500;

			// the short way across 180, both ways.
			step = step_of( 0.0f, 170.0f, 0.0f, -170.0f );
			ok   = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_x == -1 && values.m_counts_y == 0;
			step = step_of( 5.0f, -175.0f, 5.0f, 175.0f );
			ok   = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_x == 1;

			// pitch only: horizontal counts don't turn.
			step = step_of( 10.0f, 30.0f, 40.0f, 100.0f, snap_kind_t::pitch_only );
			ok   = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_yaw == 0.0f && values.m_counts_x == 0 &&
			     apply_counts( { 10.0f, 30.0f }, values, 7, 1 ).m_yaw == 30.0f;

			// yaw only: a stray vertical count barely turns.
			step = step_of( 10.0f, 30.0f, 40.0f, 100.0f, snap_kind_t::yaw_only );
			ok   = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == 0 && values.m_sensitivity == held_sensitivity &&
			     close( apply_counts( { 10.0f, 30.0f }, values, 0, 1 ).m_pitch, 10.0f, 0.00001f );

			// a turn: pitch held, two degrees a count, the hand's way as far as the player's own two degrees.
			step        = { };
			step.m_kind = snap_kind_t::turn;
			step.m_turn = 2.0f;
			ok          = ok && snap_values( step, 2.5f, 500, values ) && values.m_sensitivity == held_sensitivity && values.m_divider == 36 &&
			     close( apply_counts( { 0.0f, 0.0f }, values, 1, 0 ).m_yaw, -2.0f );
			step.m_turn = 0.0f;
			ok          = ok && snap_values( step, 2.5f, 500, values ) && values.m_divider == 1 && close( apply_counts( { 0.0f, 0.0f }, values, 1, 0 ).m_yaw, -0.055f );

			// set_sens as given, its own divider or the row's.
			step           = step_of( 0.0f, 0.0f, 1844.0f, 0.022f, snap_kind_t::fixed );
			ok             = ok && snap_values( step, 1.0f, 500, values ) && values.m_sensitivity == 1844.0f && values.m_yaw == 0.022f && values.m_divider == 500;
			step.m_divider = 3;
			ok             = ok && snap_values( step, 1.0f, 500, values ) && values.m_divider == 3;

			// a minisnap: several counts of at most m_mini degrees.
			step        = step_of( 0.0f, -90.0f, -19.9065f, 174.831f );
			step.m_mini = 2.0f;
			ok          = ok && lands( step, 1.0f ) && snap_values( step, 1.0f, 500, values ) && values.m_counts_y == -10 && values.m_counts_x == 48;

			return ok;
		}

		bool test_finite( ) {
			constexpr float nan      = std::numeric_limits< float >::quiet_NaN( );
			constexpr float infinity = std::numeric_limits< float >::infinity( );
			snap_values_t   values;
			bool            ok = true;

			// a sensitivity or step that isn't finite gives nothing to set.
			const snap_step_t plain = step_of( 0.0f, 0.0f, 10.0f, 10.0f );
			for( const float sensitivity : { 0.0f, -1.0f, nan, infinity } )
				ok = ok && !snap_values( plain, sensitivity, 500, values );
			snap_step_t broken  = plain;
			broken.m_to_yaw     = nan;
			ok                  = ok && !snap_values( broken, 1.0f, 500, values );
			broken              = plain;
			broken.m_from_pitch = infinity;
			ok                  = ok && !snap_values( broken, 1.0f, 500, values );

			// every pair of views, zero changes and half turns among them, in every kind.
			constexpr float pitches[]{ -89.0f, -45.0f, 0.0f, 0.0001f, 60.0f, 89.0f };
			constexpr float yaws[]{ -180.0f, -90.0f, 0.0f, 0.0001f, 90.0f, 179.999f, 180.0f };
			for( const snap_kind_t kind : { snap_kind_t::full, snap_kind_t::pitch_only, snap_kind_t::yaw_only } ) {
				for( const float mini : { 0.0f, 2.0f } ) {
					for( const float from_pitch : pitches ) {
						for( const float from_yaw : yaws ) {
							for( const float to_pitch : pitches ) {
								for( const float to_yaw : yaws ) {
									snap_step_t step = step_of( from_pitch, from_yaw, to_pitch, to_yaw, kind );
									step.m_mini      = mini;
									ok               = ok && snap_values( step, 1.0f, 500, values ) && std::isfinite( values.m_sensitivity ) && std::isfinite( values.m_yaw ) &&
									     values.m_sensitivity > 0.0f && values.m_yaw >= 0.0f && values.m_divider >= 1;
								}
							}
						}
					}
				}
			}

			return ok;
		}

		bool test_route_holds( ) {
			const std::vector< snap_route_t > routes = srconfigs_routes( );
			const snap_route_t*               column = find_route( routes, "sp_a2_column_blocker" );
			const settings::here_t            cm{ single_player | challenge_mode, "sp_a2_column_blocker" };
			const settings::here_t            fullgame_run{ single_player | fullgame, "sp_a2_column_blocker" };
			bool                              ok = column && route_holds( *column, cm, "sp_cm" ) && !route_holds( *column, fullgame_run, "fullgame" ) &&
			          !route_holds( *column, { single_player | challenge_mode, "sp_a2_bts4" }, "sp_cm" );

			// solocoop's route only in solocoop, the others everywhere else.
			const settings::here_t solo{ coop | blue | fullgame, "mp_coop_fan" };
			std::size_t            in_solo{ };
			std::size_t            in_coop{ };
			for( const snap_route_t& route : routes ) {
				in_solo += route_holds( route, solo, "solocoop" ) ? 1 : 0;
				in_coop += route_holds( route, solo, "amc" ) ? 1 : 0;
			}

			return ok && in_solo == 1 && in_coop == 1;
		}

		constexpr test_t tests[]{
		    { "viewsnaps srconfigs routes", test_parser },
		    { "viewsnaps every srconfigs snap lands", test_every_route_lands },
		    { "viewsnaps clamp, wrap and one axis", test_axes },
		    { "viewsnaps values stay finite", test_finite },
		    { "viewsnaps route places", test_route_holds },
		};
	}

	// viewsnaps tests go here, in this file only.
	test_table_t viewsnaps_tests( ) noexcept {
		return make_table( tests );
	}
}
