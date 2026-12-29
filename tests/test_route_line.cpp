#include "files.h"
#include "run/ghost.h"
#include "run/route_line.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// the route line: thinning a run, following the player along it, and what is drawn.
namespace p2sr::tests {
	namespace {
		using ghost::sample_t;
		using route_line::build_route;
		using route_line::corner_t;
		using route_line::draw_route;
		using route_line::Follower;
		using route_line::max_shapes;
		using route_line::place_t;
		using route_line::point_at;
		using route_line::route_t;
		using route_line::RouteLine;
		using route_line::ticks_ahead;
		using route_line::ticks_behind;

		constexpr float frame_seconds{ 1.0f / 300.0f };

		// a run of one sample a tick, built a move at a time.
		struct run_t {
			std::vector< sample_t > m_samples{ { 0, { 0.0f, 0.0f, 0.0f }, {} } };

			void move( std::int32_t ticks, const vector_t& step ) {
				for( std::int32_t tick = 0; tick < ticks; ++tick ) {
					sample_t next = m_samples.back( );
					++next.m_tick;
					next.m_position.m_x += step.m_x;
					next.m_position.m_y += step.m_y;
					next.m_position.m_z += step.m_z;
					m_samples.push_back( next );
				}
			}

			route_t route( ) const {
				route_t route;
				build_route( m_samples.data( ), m_samples.size( ), route );

				return route;
			}
		};

		bool at( const corner_t& corner, float tick, const vector_t& place ) {
			return std::fabs( corner.m_tick - tick ) < 3.0f && apart( corner.m_position, place ) < 9.0f;
		}

		// a straight way has a corner every 64 units, a turn is a short curve, and standing still
		// takes no length of the line.
		bool test_thinning( ) {
			run_t run;
			run.move( 50, { 4.0f, 0.0f, 0.0f } );

			if( run.route( ).m_corners.size( ) != 5 )
				return false;

			run.move( 600, { } );
			run.move( 50, { 0.0f, 4.0f, 0.0f } );

			const route_t                  route   = run.route( );
			const std::vector< corner_t >& corners = route.m_corners;

			// the turn, rounded.
			for( const corner_t& corner : corners ) {
				if( apart( corner.m_position, { 200.0f, 0.0f, 0.0f } ) < 2.0f )
					return false;
			}

			return corners.size( ) > 9 && corners.size( ) < 20 && at( corners.front( ), 0.0f, { 0.0f, 0.0f, 0.0f } ) &&
			       at( corners.back( ), 100.0f, { 200.0f, 200.0f, 0.0f } );
		}

		// a portal trip breaks the line; a fast fall and a hard landing don't.
		bool test_portal_breaks( ) {
			run_t run;
			run.move( 30, { 4.0f, 0.0f, 0.0f } );
			run.move( 1, { 0.0f, 300.0f, 0.0f } );
			run.move( 30, { 4.0f, 0.0f, 0.0f } );

			// falling at the game's top speed, then along the floor.
			run.move( 30, { 0.0f, 0.0f, -58.0f } );
			run.move( 30, { 4.0f, 0.0f, 0.0f } );

			const route_t route = run.route( );
			std::size_t   breaks{ };

			for( const corner_t& corner : route.m_corners )
				breaks += corner.m_after_portal ? 1 : 0;

			if( breaks != 1 )
				return false;

			// the last corner before the portal, and the first after it.
			std::size_t portal_exit = 1;

			while( !route.m_corners[ portal_exit ].m_after_portal )
				++portal_exit;

			return at( route.m_corners[ portal_exit - 1 ], 30.0f, { 120.0f, 0.0f, 0.0f } ) &&
			       at( route.m_corners[ portal_exit ], 31.0f, { 120.0f, 300.0f, 0.0f } );
		}

		// however winding the way is, the whole line has shapes enough: its corners are as many as fit, no more.
		bool test_shape_limit( ) {
			run_t winding;

			for( int turn = 0; turn < 200; ++turn )
				winding.move( 9, { 5.0f, turn % 2 == 0 ? 20.0f : -20.0f, 0.0f } );

			auto          draw    = std::make_unique< WorldDraw >( );
			const route_t route   = winding.route( );
			std::size_t   largest = 0;

			for( float tick = 0.0f; tick < 1200.0f; tick += 7.0f ) {
				draw->clear( draw_layer_t::route );
				const std::size_t shapes = draw_route( *draw, route, tick, overlay::accent );
				if( shapes != draw->count( ) )
					return false;

				// all of it drawn: the corners in its length, the piece it starts in and its two fades.
				std::size_t corners = 0;

				for( const corner_t& corner : route.m_corners ) {
					if( corner.m_tick > tick - ticks_behind && corner.m_tick < tick + ticks_ahead )
						++corners;
				}

				if( shapes < corners + 1 || shapes > corners + 3 || shapes > max_shapes )
					return false;

				largest = std::max( largest, shapes );
			}

			return largest > max_shapes / 2;
		}

		// the longest run, a portal trip every tick for half an hour, has a route from its start to its end.
		bool test_longest_run( ) {
			run_t trips;

			for( std::size_t tick = 1; tick < ghost::max_samples; ++tick )
				trips.move( 1, { 8.0f, tick % 2 == 0 ? 500.0f : -500.0f, 0.0f } );

			const route_t route = trips.route( );
			const auto    last  = static_cast< std::int32_t >( ghost::max_samples ) - 1;

			// its points are further apart, as many as there is room for.
			const std::size_t points = route.m_path.size( );
			return points > timer::max_path_points / 8 && points <= timer::max_path_points &&
			       route.m_line_ticks.size( ) == points && route.m_path.front( ).m_ticks == 0 &&
			       route.m_path.back( ).m_ticks > last - 200;
		}

		// moves the player there a frame at a time; the largest step the line's start made in one, or -1 when the
		// line went away.
		float walk( Follower& follower, const route_t& route, const vector_t& from, const vector_t& to, int frames ) {
			float largest{ };

			for( int frame = 1; frame <= frames; ++frame ) {
				// the game moves the player once a tick, every fifth frame.
				const int      stepped = frame - frame % 5;
				const float    share   = static_cast< float >( stepped ) / static_cast< float >( frames );
				const float    before  = follower.tick( );
				const vector_t player  = between( from, to, share );
				if( frame % 5 == 0 )
					follower.find( route, player );

				if( !follower.glide( frame_seconds ) )
					return -1.0f;

				largest = std::max( largest, std::fabs( follower.tick( ) - before ) );
			}

			return largest;
		}

		// the line starts at a slow player, glides when they turn back, and waits when they leave the route.
		bool test_following( ) {
			run_t run;
			run.move( 400, { 4.0f, 0.0f, 0.0f } );
			const route_t route = run.route( );

			// half the run's speed, beside its way.
			Follower    follower;
			const float walked = walk( follower, route, { 0.0f, 40.0f, 0.0f }, { 800.0f, 40.0f, 0.0f }, 2000 );
			const bool  slow   = walked >= 0.0f && walked < 0.5f && std::fabs( follower.tick( ) - 200.0f ) < 8.0f;

			// standing still, it comes to rest.
			walk( follower, route, { 800.0f, 40.0f, 0.0f }, { 800.0f, 40.0f, 0.0f }, 300 );
			const float rest = walk( follower, route, { 800.0f, 40.0f, 0.0f }, { 800.0f, 40.0f, 0.0f }, 300 );

			// back, and off the route.
			const float back = walk( follower, route, { 800.0f, 40.0f, 0.0f }, { 600.0f, 40.0f, 0.0f }, 500 );
			const bool  near = std::fabs( follower.tick( ) - 150.0f ) < 8.0f;
			walk( follower, route, { 600.0f, 40.0f, 0.0f }, { 600.0f, 900.0f, 0.0f }, 500 );
			const bool waits = std::fabs( follower.tick( ) - 150.0f ) < 3.0f;

			return slow && rest >= 0.0f && rest < 0.01f && back >= 0.0f && back < 0.6f && near && waits;
		}

		// a restart takes the line away, and brings it back at the player.
		bool test_restarted( ) {
			run_t run;
			run.move( 400, { 4.0f, 0.0f, 0.0f } );
			const route_t route = run.route( );

			// far along the route, then at its start.
			Follower follower;
			walk( follower, route, { 0.0f, 0.0f, 0.0f }, { 1200.0f, 0.0f, 0.0f }, 1500 );
			if( std::fabs( follower.tick( ) - 300.0f ) > 8.0f )
				return false;

			follower.start_at( 0 );
			follower.find( route, vector_t{ } );
			int away{ };

			while( away < 100 && !follower.glide( frame_seconds ) )
				++away;

			// as long as the fade takes.
			const float seconds = static_cast< float >( away ) * frame_seconds;
			return std::fabs( seconds - overlay::fade_seconds ) < 0.02f && follower.tick( ) < 1.0f;
		}

		// there and back along one line: 200 ticks each way.
		run_t two_passes( ) {
			run_t run;
			run.move( 200, { 4.0f, 0.0f, 0.0f } );
			run.move( 200, { -4.0f, 0.0f, 0.0f } );

			return run;
		}

		// the line's tick for a player at a spot, looked for from where the run was at a tick.
		float tick_from( const route_t& route, std::int32_t tick, const vector_t& spot ) {
			Follower follower;
			follower.start_at( point_at( route, tick ) );
			follower.find( route, spot );
			follower.leave( );
			follower.glide( 1.0f );

			return follower.tick( );
		}

		// where the run comes by twice, the pass nearer to where the search starts wins.
		bool test_two_passes( ) {
			const route_t  route = two_passes( ).route( );
			const vector_t spot{ 200.0f, 0.0f, 0.0f };

			return std::fabs( tick_from( route, 40, spot ) - 50.0f ) < 4.0f &&
			       std::fabs( tick_from( route, 340, spot ) - 350.0f ) < 4.0f;
		}

		// the client's parts the line needs, with a PB on disk and the ghost off.
		struct rig_t {
			Events                       m_events;
			std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
			ghost::Ghost                 m_ghost;
			RouteLine                    m_line;
			game_state_t                 m_state{ };

			robot_t m_robot{ robot_t::none };

			// a PB's file; each robot has its own.
			bool write_pb( const char* folder, const run_t& run, robot_t robot ) {
				ghost::ghost_header_t header{ };
				copy_text( header.m_map, "sp_a1_intro3" );
				copy_text( header.m_category, "cm" );
				header.m_ticks         = 400;
				const std::string path = ghost::ghost_path( folder, "sp_a1_intro3", "cm", robot );
				std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ) );

				return write_file( path, ghost::write_ghost( header, run.m_samples.data( ), run.m_samples.size( ) ) );
			}

			static robot_t robot( void* context ) {
				return static_cast< rig_t* >( context )->m_robot;
			}

			bool install( const char* folder, const run_t& run ) {
				if( !write_pb( folder, run, robot_t::none ) )
					return false;

				ghost::ghost_sources_t sources{ };
				sources.m_events    = &m_events;
				sources.m_user_data = folder;
				sources.m_draw      = m_draw.get( );
				sources.m_robot     = robot;
				sources.m_context   = this;

				if( !m_ghost.install( sources ) || !m_line.install( m_events, m_ghost, m_draw.get( ) ) )
					return false;

				// a challenge mode level.
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
				m_ghost.flush( );

				return true;
			}

			// a frame a tick; the shapes of the last one.
			std::size_t frames( int count ) {
				for( int frame = 0; frame < count; ++frame ) {
					++m_state.m_tick;
					m_events.dispatch( frame_event_t{ 0, default_interval_per_tick, &m_state } );
				}

				return m_draw->count( );
			}

			// the line and an attempt start, at the run's start.
			void start( ) {
				m_ghost.set_needed( true );
				m_line.set_enabled( true );
				m_events.dispatch( cm_timer_start_event_t{ m_state.m_tick } );
			}

			// whether p2sr_status has this text on the line.
			bool says( const char* text ) const {
				char status[ 240 ];
				m_line.status( status, sizeof( status ) );

				return std::strstr( status, text ) != nullptr;
			}

			// the tick of the run p2sr_status says the line starts from; -1 while nothing is drawn.
			int from_tick( ) const {
				char status[ 240 ];
				m_line.status( status, sizeof( status ) );
				const char* from = std::strstr( status, "from tick " );

				return from ? std::atoi( from + std::strlen( "from tick " ) ) : -1;
			}
		};

		// 400 ticks straight on.
		run_t straight_run( ) {
			run_t run;
			run.move( 400, { 4.0f, 0.0f, 0.0f } );

			return run;
		}

		// the line shows with the ghost off, goes when switched off, and has nothing outside challenge mode.
		bool test_feature( ) {
			const TempFolder folder{ "route_line" };
			rig_t            rig;

			if( !rig.install( folder.path( ), straight_run( ) ) || rig.frames( 5 ) != 0 || !rig.says( "0 shapes" ) )
				return false;

			// on: the run is followed and recorded, but no ghost is drawn.
			rig.start( );
			const std::size_t shapes = rig.frames( 20 );
			const bool        shows  = shapes > 0 && shapes == rig.m_line.shapes( ) && rig.m_ghost.drawn( ) == 0 &&
			                   rig.m_ghost.recorded_samples( ) == 20;

			// out of challenge mode, and back.
			rig.m_state.m_challenge_mode = false;
			const bool outside           = rig.frames( 5 ) == 0 && rig.says( "challenge mode" );
			rig.m_state.m_challenge_mode = true;

			// while a demo plays, and back.
			rig.m_state.m_demo_playback = true;
			const bool demo             = rig.frames( 5 ) == 0 && rig.says( "demo" );
			rig.m_state.m_demo_playback = false;
			const bool back             = rig.frames( 5 ) > 0;

			rig.m_line.set_enabled( false );
			return shows && outside && demo && back && rig.frames( 1 ) == 0;
		}

		// a savestate brings back the pass of a place the player was on, whatever they did since.
		bool test_savestate( ) {
			const TempFolder folder{ "route_line_savestate" };
			rig_t            rig;

			if( !rig.install( folder.path( ), two_passes( ) ) )
				return false;

			// along the run to its second pass; the line's start is where the run was then.
			rig.start( );
			vector_t& player = rig.m_state.m_player.m_position;

			for( int tick = 0; tick < 350; ++tick ) {
				player.m_x += tick < 200 ? 4.0f : -4.0f;
				rig.frames( 1 );
			}

			rig.frames( 60 );
			const place_t kept   = rig.m_line.save_place( );
			const bool    second = std::abs( rig.from_tick( ) - 350 ) < 6;

			// another attempt, at the same place on the first pass.
			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_state.m_tick } );
			rig.frames( 60 );
			const bool first = std::abs( rig.from_tick( ) - 50 ) < 6;

			// the savestate.
			rig.m_line.restore_place( kept );
			rig.frames( 60 );
			const bool restored = std::abs( rig.from_tick( ) - 350 ) < 6;

			// one from before another run: where that run was at the attempt's time, 340 ticks in.
			rig.m_events.dispatch( cm_timer_start_event_t{ rig.m_state.m_tick - 340 } );
			rig.m_line.restore_place( { kept.m_run + 1, 0 } );
			rig.frames( 60 );
			const bool by_time = std::abs( rig.from_tick( ) - 350 ) < 6;

			return second && first && restored && by_time;
		}

		// another run while the line shows: the old line fades out before the new one comes.
		bool test_replaced( ) {
			const TempFolder folder{ "route_line_replaced" };
			rig_t            rig;
			run_t            other;
			other.move( 300, { 0.0f, 4.0f, 0.0f } );

			if( !rig.write_pb( folder.path( ), other, robot_t::orange ) ||
			    !rig.install( folder.path( ), straight_run( ) ) )
				return false;

			rig.start( );
			const bool shown = rig.frames( 20 ) > 0;

			// the other robot's PB, loaded by the next frame.
			rig.m_robot = robot_t::orange;
			rig.frames( 1 );
			rig.m_ghost.flush( );
			const bool ready = rig.m_ghost.route( ) != nullptr;
			const bool fades = rig.frames( 1 ) == 0 && rig.frames( 3 ) == 0;

			return shown && ready && fades && rig.frames( 20 ) > 0;
		}

		constexpr test_t tests[]{
		    { "route line thinning", test_thinning },
		    { "route line portal breaks", test_portal_breaks },
		    { "route line shapes", test_shape_limit },
		    { "route line following", test_following },
		    { "route line restarted", test_restarted },
		    { "route line feature", test_feature },
		    { "route line longest run", test_longest_run },
		    { "route line two passes", test_two_passes },
		    { "route line savestate", test_savestate },
		    { "route line replaced", test_replaced },
		};
	}

	test_table_t route_line_tests( ) noexcept {
		return make_table( tests );
	}
}
