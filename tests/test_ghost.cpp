#include "run/ghost.h"
#include "demo_files/demo_runner.h"
#include "files.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"
#include "ticks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;
		using ghost::demo_samples;
		using ghost::demo_state_t;
		using ghost::draw_figure;
		using ghost::draw_label;
		using ghost::draw_trail;
		using ghost::ghost_clock;
		using ghost::ghost_header_t;
		using ghost::ghost_opacity;
		using ghost::ghost_path;
		using ghost::ghost_pose;
		using ghost::ghost_source_t;
		using ghost::ghost_sources_t;
		using ghost::in_air;
		using ghost::label_shown;
		using ghost::lerp_angle;
		using ghost::race_colour;
		using ghost::race_comparison;
		using ghost::race_for;
		using ghost::race_label;
		using ghost::race_t;
		using ghost::race_tag;
		using ghost::read_ghost;
		using ghost::sample_at;
		using ghost::sample_t;
		using ghost::trail_points;
		using ghost::write_ghost;

		bool near( float a, float b ) {
			return std::fabs( a - b ) < 0.001f;
		}

		std::vector< sample_t > straight_line( ) {
			// ticks 0, 2, 3, 10: x moves 10 units a tick, yaw turns.
			return { { 0, { 0, 0, 0 }, { 0, 170, 0 } },
			         { 2, { 20, 0, 0 }, { 0, -170, 0 } },
			         { 3, { 30, 0, 0 }, { 0, -160, 0 } },
			         { 10, { 100, 0, 5 }, { 10, 0, 0 } } };
		}

		// every damage to a ghost file is refused with a reason.
		bool refuses_damaged( const ghost_header_t& header, const std::string& bytes ) {
			const std::vector< sample_t > line = straight_line( );

			// a newer version, and samples that go back in time.
			std::string newer     = bytes;
			newer[ 8 ]            = 3;
			std::string backwards = write_ghost( header, std::vector< sample_t >{ line[ 1 ], line[ 0 ] }.data( ), 2 );

			for( const std::string& bad : { std::string{ "P2SRGHST" }, bytes.substr( 0, bytes.size( ) - 1 ),
			                                std::string{ "NOTAGHOSTFILE" } + bytes, newer, backwards } ) {
				ghost_header_t          read{ };
				std::vector< sample_t > samples;
				std::string             error;

				if( read_ghost( bad, read, samples, error ) || error.empty( ) || !samples.empty( ) )
					return false;
			}

			return true;
		}

		// crouching and jumping come back; a file from before they were kept reads without them.
		bool keeps_moves( const ghost_header_t& header ) {
			std::vector< sample_t > moves = straight_line( );
			moves[ 1 ].m_ducked           = true;
			moves[ 2 ].m_airborne         = true;

			ghost_header_t          read{ };
			std::vector< sample_t > samples;
			std::string             error;
			std::string             old = write_ghost( header, moves.data( ), moves.size( ) );

			if( !read_ghost( old, read, samples, error ) || samples[ 0 ].m_ducked || !samples[ 1 ].m_ducked ||
			    samples[ 1 ].m_airborne || !samples[ 2 ].m_airborne )
				return false;

			// make it version 1: drop each sample's last 4 bytes, from the back.
			old[ 8 ] = 1;

			for( std::size_t sample = moves.size( ); sample > 0; --sample )
				old.erase( old.size( ) - ( moves.size( ) - sample ) * 28 - 4, 4 );

			return read_ghost( old, read, samples, error ) && samples.size( ) == 4 && !samples[ 1 ].m_ducked &&
			       near( samples[ 3 ].m_position.m_z, 5.0f );
		}

		// a file written reads back exactly; damaged ones say why.
		bool test_format( ) {
			// a ghost written out.
			ghost_header_t header{ };
			copy_text( header.m_map, "sp_a1_intro3" );
			copy_text( header.m_category, "cm" );
			header.m_ticks                      = 600;
			const std::vector< sample_t > line  = straight_line( );
			const std::string             bytes = write_ghost( header, line.data( ), line.size( ) );
			ghost_header_t                read{ };
			std::vector< sample_t >       samples;
			std::string                   error;

			// reads back the same.
			if( !read_ghost( bytes, read, samples, error ) || std::strcmp( read.m_map, "sp_a1_intro3" ) != 0 ||
			    std::strcmp( read.m_category, "cm" ) != 0 || read.m_ticks != 600 ||
			    !near( read.m_interval_per_tick, default_interval_per_tick ) || read.m_source != ghost_source_t::attempt ||
			    samples.size( ) != 4 || samples[ 3 ].m_tick != 10 || !near( samples[ 3 ].m_position.m_z, 5.0f ) ||
			    !near( samples[ 1 ].m_angles.m_y, -170.0f ) )
				return false;

			if( !keeps_moves( header ) || !refuses_damaged( header, bytes ) )
				return false;

			// workshop map names don't make folders.
			const std::string path = ghost_path( "/data", "workshop/123/name", "cm" );
			return path.find( "ghosts" ) != std::string::npos &&
			       path.find( "workshop_123_name.ghost" ) != std::string::npos;
		}

		// replay follows the tick: forward, between samples, skipped and repeated ticks, a jump back, and both ends.
		bool test_replay( ) {
			const std::vector< sample_t > line = straight_line( );
			std::size_t                   cursor{ };
			vector_t                      position{ }, angles{ };

			// reads the line at a tick, going on from the last read.
			const auto at = [ & ]( double tick ) {
				return sample_at( line.data( ), line.size( ), tick, cursor, position, angles );
			};

			// halfway from 170 to -170 the short way.
			if( !at( 1.0 ) || !near( position.m_x, 10.0f ) || !near( angles.m_y, 180.0f ) )
				return false;

			// a repeated tick.
			if( !at( 1.0 ) || !near( position.m_x, 10.0f ) )
				return false;

			// a skip past samples.
			if( !at( 6.5 ) || !near( position.m_x, 65.0f ) || !near( position.m_z, 2.5f ) || cursor != 2 )
				return false;

			// a jump back.
			if( !at( 2.0 ) || !near( position.m_x, 20.0f ) || cursor != 1 )
				return false;

			// before the start, after the end.
			if( !at( -5.0 ) || !near( position.m_x, 0.0f ) || !at( 400.0 ) || !near( position.m_x, 100.0f ) )
				return false;

			// no samples at all, and angles that wrap.
			std::size_t none{ };

			return !sample_at( nullptr, 0, 1.0, none, position, angles ) &&
			       near( lerp_angle( 350.0f, 10.0f, 0.5f ), 360.0f ) &&
			       near( lerp_angle( 10.0f, 350.0f, 0.25f ), 5.0f );
		}

		// the client's parts the ghost needs: events, a store and the CM timer.
		struct rig_t {
			Events m_events;
			Store  m_store;

			// a WorldDraw is too big for a test's stack. Before the ghost:
			// the ghost clears its shapes off it when it goes.
			std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
			timer::Timer                 m_timer;
			ghost::Ghost                 m_ghost;
			game_state_t                 m_state{ };
			std::size_t                  m_racing_shapes{ };  // the most shapes seen during an attempt

			// board_run: the timer's board runs (timer_sources_t::m_board_run); null: none.
			bool install(
			    const char* folder, ghost_sources_t sources = { },
			    bool ( *board_run )( void*, const char*, timer::comparison_t, timer::board_run_t& ) = nullptr ) {
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;
				sources.m_events            = &m_events;
				sources.m_timer             = &m_timer;
				sources.m_user_data         = folder;
				sources.m_draw              = m_draw.get( );
				timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
				timer_sources.m_board_run = board_run;

				const bool installed = m_store.open( folder ) && m_timer.install( timer_sources ) &&
				                       m_ghost.install( sources );
				m_ghost.set_enabled( true );

				return installed;
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
			}

			// the store's worker has the attempt: the next start reads the PB.
			void settle( ) {
				flush( m_store );
				m_ghost.flush( );
			}

			void load( const char* map ) {
				copy_text( m_state.m_map, map );
				m_events.dispatch( map_loaded_event_t{ map } );
				settle( );
			}

			// an attempt of length ticks, one frame a tick (every third repeated, which adds nothing), finished or
			// reset. the player runs along x, side units off it: on the ghost's own path it would be drawn faded out.
			void attempt( std::int32_t start, std::int32_t length, bool finished, float side = 0.0f ) {
				m_events.dispatch( cm_timer_start_event_t{ start } );

				for( std::int32_t tick = start; tick <= start + length; ++tick ) {
					m_state.m_tick                  = tick;
					m_state.m_player.m_position.m_x = static_cast< float >( tick - start );
					m_state.m_player.m_position.m_y = side;
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
					m_racing_shapes = std::max( m_racing_shapes, m_draw->count( ) );

					if( tick % 3 == 0 )
						m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
				}

				m_events.dispatch( cm_timer_stop_event_t{ start + length, length, finished } );
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
				settle( );
			}
		};

		// a local attempt's samples are the player's origin, the feet, whether
		// standing or ducked: recorded as they are, with no eye offset.
		bool test_local_feet( ) {
			const TempFolder folder{ "ghost_feet" };
			rig_t            rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			for( const bool ducked : { false, true } ) {
				rig.m_state.m_player.m_position.m_z = ducked ? 160.0f : 100.0f;
				rig.m_state.m_player.m_ducked       = ducked;
				rig.attempt( 1000, ducked ? 20 : 30, true );  // the second is faster, so it replaces the first

				// the saved samples stand where the player stood.
				std::string             bytes;
				ghost_header_t          header{ };
				std::vector< sample_t > samples;
				std::string             error;

				if( !read_file( ghost_path( folder.path( ), "sp_a1_intro3", "cm" ), bytes ) ||
				    !read_ghost( bytes, header, samples, error ) || samples.empty( ) ||
				    !near( samples.front( ).m_position.m_z, rig.m_state.m_player.m_position.m_z ) ||
				    !near( samples.back( ).m_position.m_z, rig.m_state.m_player.m_position.m_z ) )
					return false;
			}

			return true;
		}

		// a first finish makes the ghost; slower and reset attempts race it, a faster one replaces it.
		bool records_pb_ghost( rig_t& rig, const char* folder ) {
			rig.load( "sp_a1_intro3" );

			if( rig.m_ghost.ghost_ready( ) )
				return false;

			// the first finish.
			rig.attempt( 1000, 600, true );

			if( !rig.m_ghost.ghost_ready( ) || rig.m_ghost.ghost_samples( ) != 601 ||
			    rig.m_ghost.ghost_header( ).m_ticks != 600 ||
			    !fs::exists( fs::u8path( ghost_path( folder, "sp_a1_intro3", "cm" ) ) ) )
				return false;

			// the ghost draws into its own layer (its trail's ribbons, a body, a head, a view beam and its "PB" label)
			// while racing, beside a trigger box that stays, and is gone between attempts.
			rig.m_draw->add_box( draw_layer_t::triggers, { { }, { 8, 8, 8 }, 0.0f }, 0xFFFFFFFFu );
			rig.attempt( 3000, 700, true, 200.0f );
			rig.attempt( 5000, 100, false, 200.0f );

			if( rig.m_ghost.ghost_header( ).m_ticks != 600 || rig.m_ghost.drawn( ) < 700 ||
			    rig.m_racing_shapes != 1 + trail_points + 3 + 1 || rig.m_draw->count( ) != 1 )
				return false;

			// a faster finish.
			rig.m_draw->clear( draw_layer_t::triggers );
			rig.attempt( 7000, 500, true );

			return rig.m_ghost.ghost_header( ).m_ticks == 500 && rig.m_ghost.ghost_samples( ) == 501;
		}

		// a PB becomes the ghost and its file, and the next start loads it.
		bool test_pb_ghost( ) {
			const TempFolder folder{ "ghost" };

			{
				rig_t rig;

				if( !rig.install( folder.path( ) ) || !records_pb_ghost( rig, folder.path( ) ) )
					return false;

				rig.m_ghost.remove( );
			}

			// a fresh start reads the 500 tick ghost back from disk.
			rig_t rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			if( !rig.m_ghost.ghost_ready( ) || rig.m_ghost.ghost_header( ).m_ticks != 500 ||
			    rig.m_ghost.ghost_samples( ) != 501 )
				return false;

			// another map has no ghost, and doesn't draw this one.
			rig.load( "sp_a1_intro4" );
			const std::uint32_t draws = rig.m_ghost.drawn( );
			rig.m_racing_shapes       = 0;
			rig.attempt( 9000, 50, false );

			char status[ 200 ];
			rig.m_ghost.status( status, sizeof( status ) );

			return !rig.m_ghost.ghost_ready( ) && rig.m_ghost.drawn( ) == draws && rig.m_racing_shapes == 0 &&
			       std::strstr( status, "no ghost for sp_a1_intro4" ) != nullptr;
		}

		robot_t played_robot( void* context ) {
			return *static_cast< robot_t* >( context );
		}

		bool coop_ghost_saved( const char* folder, robot_t whose ) {
			return fs::exists( fs::u8path( ghost_path( folder, "mp_coop_doors", "cm", whose ) ) );
		}

		bool status_says( rig_t& rig, const char* text ) {
			char line[ 200 ];
			rig.m_ghost.status( line, sizeof( line ) );

			return std::strstr( line, text ) != nullptr;
		}

		// control passes to the other robot, and its ghost is read.
		void play_as( rig_t& rig, robot_t& robot, robot_t next ) {
			robot = next;
			rig.frame( );
			rig.settle( );
		}

		// coop: each robot races its own ghost, never the other's; an attempt that controlled both (splitscreen) leaves
		// none.
		bool test_robot_ghosts( ) {
			const TempFolder folder{ "ghost_robots" };
			robot_t          robot{ robot_t::blue };
			ghost_sources_t  sources{ };
			sources.m_context = &robot;
			sources.m_robot   = played_robot;
			rig_t rig;

			if( !rig.install( folder.path( ), sources ) )
				return false;

			// blue finishes: only blue's file.
			rig.load( "mp_coop_doors" );
			rig.attempt( 1000, 600, true );
			const bool blue = coop_ghost_saved( folder.path( ), robot_t::blue ) &&
			                  !coop_ghost_saved( folder.path( ), robot_t::orange ) &&
			                  !coop_ghost_saved( folder.path( ), robot_t::none ) &&
			                  status_says( rig, "blue PB ghost for" );

			// orange has none yet, then its own; blue's is still there.
			play_as( rig, robot, robot_t::orange );
			const bool none = !rig.m_ghost.ghost_ready( ) && status_says( rig, "no orange ghost for" );
			rig.attempt( 3000, 500, true );
			const bool orange = coop_ghost_saved( folder.path( ), robot_t::orange ) &&
			                    rig.m_ghost.ghost_header( ).m_ticks == 500;
			play_as( rig, robot, robot_t::blue );
			const bool back = rig.m_ghost.ghost_header( ).m_ticks == 600 && rig.m_ghost.ghost_ready( );

			// control changes hands mid-attempt: the other's ghost joins, and
			// the faster time saves no ghost.
			rig.m_events.dispatch( cm_timer_start_event_t{ 5000 } );
			rig.m_state.m_tick = 5010;
			rig.frame( );
			play_as( rig, robot, robot_t::orange );
			rig.m_state.m_tick = 5020;
			rig.frame( );
			const bool switched = rig.m_ghost.ghost_header( ).m_ticks == 500;
			rig.m_events.dispatch( cm_timer_stop_event_t{ 5400, 400, true } );
			rig.settle( );
			const bool mixed = rig.m_ghost.ghost_header( ).m_ticks == 500;

			if( !( blue && none && orange && back && switched && mixed ) )
				std::printf( "  blue=%d none=%d orange=%d back=%d switched=%d mixed=%d\n", blue, none, orange, back,
				             switched, mixed );

			return blue && none && orange && back && switched && mixed;
		}

		// practice attempts are never PBs; switched off, nothing records; a damaged file is ignored with its reason in
		// the status.
		bool test_ghost_rules( ) {
			const TempFolder folder{ "ghost_rules" };
			rig_t            rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_laser_intro" );

			// a practice finish.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.attempt( 100, 300, true );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			if( rig.m_ghost.ghost_ready( ) )
				return false;

			// switched off.
			rig.m_ghost.set_enabled( false );
			rig.attempt( 1000, 300, true );
			char status[ 200 ];
			rig.m_ghost.status( status, sizeof( status ) );

			if( rig.m_ghost.ghost_ready( ) || rig.m_ghost.recorded_samples( ) != 0 ||
			    std::strcmp( status, "off" ) != 0 )
				return false;

			// a long path must leave the reason for ignoring a damaged ghost readable.
			rig.m_ghost.set_enabled( true );
			const std::string map  = "workshop/123/" + std::string( 84, 'a' );
			const std::string path = ghost_path( folder.path( ), map.c_str( ), "cm" );
			fs::create_directories( fs::u8path( path ).parent_path( ) );
			if( !write_file( path, "P2SRGHST and then nonsense" ) )
				return false;

			rig.load( map.c_str( ) );
			rig.m_ghost.status( status, sizeof( status ) );

			return !rig.m_ghost.ghost_ready( ) && std::strstr( status, "ignored" ) != nullptr &&
			       std::strstr( status, "not a ghost file" ) != nullptr && std::strstr( status, "#91" ) == nullptr;
		}

		// a board run's demo as a ghost: ticks from its first position, standing where the demo's view origin is (the
		// feet, at any height), facing the way it moves; a repeated tick and a standstill add nothing new.
		bool test_demo_samples( ) {
			const demos::demo_position_t positions[]{ { 100, { 0, 0, 100 } },
			                                          { 102, { 0, 20, 100 } },
			                                          { 102, { 5, 5, 5 } },
			                                          { 104, { 0, 20, 100 } },
			                                          { 106, { -20, 20, 164 } } };

			// the places and ticks.
			std::vector< sample_t > samples;
			const std::size_t       count = demo_samples( positions, 5, samples );
			const bool              made  = count == 4 && samples[ 0 ].m_tick == 0 && samples[ 3 ].m_tick == 6 &&
			                  near( samples[ 0 ].m_position.m_z, 100.0f ) &&
			                  near( samples[ 3 ].m_position.m_z, 164.0f ) && near( samples[ 1 ].m_position.m_y, 20.0f );

			// the way they face.
			const bool facing = near( samples[ 0 ].m_angles.m_y, 90.0f ) && near( samples[ 1 ].m_angles.m_y, 90.0f ) &&
			                    near( samples[ 2 ].m_angles.m_y, 180.0f ) &&
			                    near( samples[ 3 ].m_angles.m_y, 180.0f ) && near( samples[ 0 ].m_angles.m_x, 0.0f );
			const bool empty = demo_samples( nullptr, 0, samples ) == 0 && samples.empty( );

			return made && facing && empty;
		}

		// the ghost races what the splits compare against: the PB (the board run's demo while that run is the PB), the
		// WR, the chosen board run; best segments are no single run, so they race the PB.
		bool test_race_choice( ) {
			using timer::comparison_t;

			// the race for a comparison.
			const bool picked = race_for( comparison_t::personal_best, false ) == race_t::local_pb &&
			                    race_for( comparison_t::personal_best, true ) == race_t::board_pb &&
			                    race_for( comparison_t::world_record, false ) == race_t::world_record &&
			                    race_for( comparison_t::world_record, true ) == race_t::world_record &&
			                    race_for( comparison_t::board_run, true ) == race_t::board_run;
			const bool best = race_for( comparison_t::best_segments, false ) == race_t::local_pb &&
			                  race_for( comparison_t::best_segments, true ) == race_t::board_pb;

			// and back, with its name.
			const bool asked = race_comparison( race_t::board_pb ) == comparison_t::personal_best &&
			                   race_comparison( race_t::world_record ) == comparison_t::world_record &&
			                   race_comparison( race_t::board_run ) == comparison_t::board_run;
			const bool named = std::strcmp( race_label( race_t::local_pb ), "PB" ) == 0 &&
			                   std::strcmp( race_label( race_t::board_pb ), "PB" ) == 0 &&
			                   std::strcmp( race_label( race_t::world_record ), "WR" ) == 0 &&
			                   std::strcmp( race_label( race_t::board_run ), "board run" ) == 0;

			return picked && best && asked && named;
		}

		// the look: gone when the camera is inside it, whole at a few metres, half as solid far away; a figure (body,
		// head, view beam) over a trail that narrows and fades out; nothing new at no opacity.
		bool test_ghost_look( ) {
			// opacity by distance.
			const bool faded = ghost_opacity( 0.0f ) == 0.0f && ghost_opacity( 32.0f ) == 0.0f &&
			                   ghost_opacity( 72.0f ) > 0.0f && ghost_opacity( 72.0f ) < 1.0f &&
			                   near( ghost_opacity( 300.0f ), 1.0f ) && near( ghost_opacity( 5000.0f ), 0.5f ) &&
			                   ghost_opacity( 1500.0f ) < 1.0f && ghost_opacity( 1500.0f ) > 0.5f;

			// the figure and a trail, seen from 200 units.
			auto                draw = std::make_unique< WorldDraw >( );
			const vector_t      trail[ 3 ]{ { -10, 0, 0 }, { -20, 0, 0 }, { -30, 0, 0 } };
			const view_matrix_t view{ { { 0, -1, 0, 0 },
			                            { 0, 0, 1, -40 },
			                            { 1, 0, 0, 200 },
			                            { 1, 0, 0, 200 } } };  // 200 units in front, looking along x
			auto                frame = std::make_unique< screen_frame_t >( );
			draw_trail( *draw, { 0, 0, 0 }, trail, 3, 1.0f );
			draw_figure( *draw, { 0, 0, 0 }, { 0, 90, 0 }, false, 1.0f );
			const std::size_t shapes = draw->count( );

			// it fades in over the first frames.
			draw->frame( *frame, view, 1280, 720, 0.0 );
			draw->frame( *frame, view, 1280, 720, 0.2 );
			std::size_t           triangles = frame->m_triangles;
			const shape_vertex_t* vertices  = frame->m_vertices.data( );

			// two capsules (the body with the two triangles where its outline
			// goes from one end's circle to the other's, the head a ball) and
			// four ribbons (three of trail, the beam).
			const bool drawn = shapes == 6 && triangles == 2 * outline_points * 7 + 2 + 4 * 4;

			draw->clear( draw_layer_t::ghost );
			draw_figure( *draw, { 0, 0, 0 }, { 0, 0, 0 }, false, 0.5f );
			draw->frame( *frame, view, 1280, 720, 0.21 );
			triangles = frame->m_triangles;

			// half as solid: the rim's alpha halves.
			std::uint32_t most = 0;

			for( std::size_t index = 0; index < triangles * 3; ++index )
				most = std::max( most, vertices[ index ].m_colour >> 24 );

			return faded && drawn && draw->count( ) == 3 && most == 0x73u;
		}

		// the player model: the robot's own, how it stands, and its colour: the accent at about half its brightness
		// (the game brightens the model), half-opaque, scaled by opacity.
		bool test_ghost_model( ) {
			// a model for each robot.
			const bool models =
			    std::strcmp( default_player_model( robot_t::none ), "models/player/chell/player.mdl" ) == 0 &&
			    std::strcmp( default_player_model( robot_t::blue ), "models/player/ballbot/ballbot.mdl" ) == 0 &&
			    std::strcmp( default_player_model( robot_t::orange ), "models/player/eggbot/eggbot.mdl" ) == 0;

			// a pose for each way of moving.
			sample_t            sample{ 0, { 1, 2, 3 }, { 30, 90, 0 } };
			const player_pose_t stands = ghost_pose( sample, { }, 1.5, 1.0f );
			const player_pose_t runs   = ghost_pose( sample, { 0, 175, 0 }, 0.0, 0.5f );  // forward
			const player_pose_t strafe = ghost_pose( sample, { 175, 0, 0 }, 0.0, 1.0f );  // to its right
			sample.m_airborne          = true;
			const player_pose_t jumps  = ghost_pose( sample, { 0, 175, 100 }, 0.0, 1.0f );
			sample.m_ducked            = true;
			const player_pose_t tucks  = ghost_pose( sample, { 0, 175, 100 }, 0.0, 1.0f );
			sample.m_airborne          = false;
			const player_pose_t ducks  = ghost_pose( sample, { }, 0.0, 1.0f );
			const player_pose_t sneaks = ghost_pose( sample, { 0, 60, 0 }, 0.0, 1.0f );

			return models && stands.m_animation == player_animation_t::stand && near( stands.m_yaw, 90 ) &&
			       near( stands.m_position.m_z, 3 ) && near( stands.m_cycle, 0.5f ) && stands.m_colour == 0x80375F80u &&
			       runs.m_animation == player_animation_t::run && near( runs.m_move_x, 1 ) &&
			       near( runs.m_move_y, 0 ) && ( runs.m_colour >> 24 ) == ( stands.m_colour >> 24 ) / 2 &&
			       near( strafe.m_move_x, 0 ) && near( strafe.m_move_y, 1 ) &&
			       jumps.m_animation == player_animation_t::air && tucks.m_animation == player_animation_t::air &&
			       ducks.m_animation == player_animation_t::crouch &&
			       sneaks.m_animation == player_animation_t::crouch_walk;
		}

		// whether the ghost of a run that was in the air ('a') or on the ground ('g') on each tick is shown so.
		std::string shown_stances( const char* run ) {
			std::vector< sample_t > samples;

			for( std::int32_t tick = 0; run[ tick ]; ++tick )
				samples.push_back( { tick, { }, { }, false, run[ tick ] == 'a' } );

			std::string shown;

			for( std::size_t at = 0; at < samples.size( ); ++at )
				shown += in_air( samples.data( ), samples.size( ), at ) ? 'a' : 'g';

			return shown;
		}

		// a jump shows from its first tick to its last. a step down, and the moment on the ground between two hops, don't.
		bool test_ghost_in_air( ) {
			const bool jump = shown_stances( "ggggggggaaaaaaaaaaaagggggggg" ) == "ggggggggaaaaaaaaaaaagggggggg";
			const bool step = shown_stances( "ggggggggaaagggggggg" ) == "ggggggggggggggggggg";
			const bool hops = shown_stances( "gggggggaaaaaaaaaggaaaaaaaaa" ) == "gggggggaaaaaaaaaaaaaaaaaaaa";

			return jump && step && hops;
		}

		// a demo's places know how the player stood: its packets' ticks, here 500 behind the server's, say when. what
		// comes after the last state read stays on the ground.
		bool test_ghost_demo_stances( ) {
			std::vector< demos::runner_state_t >  states;
			std::vector< demos::server_tick_t >   ticks;
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick < 10; ++tick ) {
				const bool grounded = tick < 3 || tick > 5;
				if( tick < 9 )
					states.push_back( { tick + 500, 0.0f, tick == 7, grounded } );

				ticks.push_back( { tick, tick + 500 } );
				positions.push_back( { tick, {} } );
			}

			demos::take_stances( states, ticks, positions );
			std::vector< sample_t > samples;
			demo_samples( positions.data( ), positions.size( ), samples );

			std::string stances;

			for( const sample_t& sample : samples )
				stances += sample.m_airborne ? 'a' : sample.m_ducked ? 'd'
				                                                     : 'g';

			return stances == "gggaaagdgg";
		}

		// each race has its own tint and label. the model takes the colour at half its brightness; the label shows once
		// the ghost is solid enough and hides only when it fades well out.
		bool test_ghost_race_look( ) {
			// the label's text and colour.
			const bool tags = std::strcmp( race_tag( race_t::local_pb ), "PB" ) == 0 &&
			                  std::strcmp( race_tag( race_t::board_pb ), "PB" ) == 0 &&
			                  std::strcmp( race_tag( race_t::world_record ), "WR" ) == 0 &&
			                  std::strcmp( race_tag( race_t::board_run ), "Board run" ) == 0;
			const bool tints = race_colour( race_t::local_pb ) == 0xFF6DBEFFu &&
			                   race_colour( race_t::world_record ) == 0xFFF2C94Cu &&
			                   race_colour( race_t::board_run ) == 0xFF7FD1B9u;

			// the model's tint.
			const sample_t sample{ 0, { 0, 0, 0 }, { 0, 0, 0 } };

			const bool models = ghost_pose( sample, { }, 0.0, 1.0f, race_t::world_record ).m_colour == 0x80796526u &&
			                    ghost_pose( sample, { }, 0.0, 1.0f, race_t::board_run ).m_colour == 0x8040695Du;

			// the WR's label, 200 units in front.
			auto                draw = std::make_unique< WorldDraw >( );
			const view_matrix_t view{ { { 0, -1, 0, 0 }, { 0, 0, 1, -40 }, { 1, 0, 0, 200 }, { 1, 0, 0, 200 } } };
			auto                frame = std::make_unique< screen_frame_t >( );
			draw_label( *draw, { 0, 0, 0 }, false, race_t::world_record );
			draw->frame( *frame, view, 1280, 720, 0.0 );
			draw->frame( *frame, view, 1280, 720, 0.2 );
			const bool labelled = frame->m_label_count == 1 && std::strcmp( frame->m_labels[ 0 ].m_text, "WR" ) == 0 &&
			                      frame->m_labels[ 0 ].m_colour == 0xFFF2C94Cu && frame->m_labels[ 0 ].m_y < 360.0f;

			// shown from a higher opacity than it hides at.
			const bool shown = !label_shown( false, 0.6f ) && label_shown( false, 0.8f ) && label_shown( true, 0.6f ) &&
			                   !label_shown( true, 0.4f );

			if( !( tags && tints && models && labelled && shown ) )
				std::printf(
				    "  tags=%d tints=%d models=%d (%08X %08X) labelled=%d shown=%d\n", tags, tints, models,
				    static_cast< unsigned >( ghost_pose( sample, { }, 0.0, 1.0f, race_t::world_record ).m_colour ),
				    static_cast< unsigned >( ghost_pose( sample, { }, 0.0, 1.0f, race_t::board_run ).m_colour ),
				    labelled, shown );

			return tags && tints && models && labelled && shown;
		}

		bool same_tick( double a, double b ) {
			return a > b - 1e-4 && a < b + 1e-4;
		}

		// the drawn tick moves on by the frame's time between the game's ticks, stays within the tick before the
		// attempt's, and starts again at the attempt's tick when it jumps.
		bool test_ghost_clock( ) {
			constexpr float tick     = default_interval_per_tick;
			const double    first    = ghost_clock( -1.0e9, 100, tick, tick );        // starts at the tick
			const double    between  = ghost_clock( 100.0, 100, tick * 0.4f, tick );  // ahead of the tick: held
			const double    next     = ghost_clock( 100.0, 101, tick * 0.4f, tick );  // moves 0.4 of a tick
			const double    again    = ghost_clock( next, 101, tick * 0.4f, tick );
			const double    behind   = ghost_clock( 99.5, 101, tick * 0.1f, tick );  // never more than a tick behind
			const double    back     = ghost_clock( 300.0, 101, tick, tick );        // a savestate went back
			const double    skipped  = ghost_clock( 100.0, 160, tick, tick );        // a seek went forward
			const double    paused   = ghost_clock( 100.5, 101, 0.0f, tick );        // no time passed
			const double    no_ticks = ghost_clock( 100.5, 101, tick, 0.0f );

			return same_tick( first, 100 ) && same_tick( between, 100 ) && same_tick( next, 100.4 ) &&
			       same_tick( again, 100.8 ) && same_tick( behind, 100 ) && same_tick( back, 101 ) &&
			       same_tick( skipped, 160 ) && same_tick( paused, 100.5 ) && same_tick( no_ticks, 100.5 );
		}

		// the boards' side of a run's demo, as the test sets it.
		struct fake_boards_t {
			demo_state_t        m_state{ demo_state_t::downloading };
			std::string         m_path;
			std::uint32_t       m_revision{ 1 };
			timer::comparison_t m_asked{ timer::comparison_t::count };
			bool                m_record_stands_in{ };
		};

		demo_state_t fake_run_demo( void* context, const char*, timer::comparison_t comparison, robot_t, char* path,
		                            std::size_t size ) {
			auto& fake   = *static_cast< fake_boards_t* >( context );
			fake.m_asked = comparison;

			if( fake.m_state == demo_state_t::ready )
				copy_text( path, size, fake.m_path.c_str( ) );

			return fake.m_state;
		}

		std::uint32_t fake_revision( void* context ) {
			return static_cast< fake_boards_t* >( context )->m_revision;
		}

		bool fake_record_stands_in( void* context, const char* ) {
			return static_cast< fake_boards_t* >( context )->m_record_stands_in;
		}

		// the WR's demo arrives: 30 ticks of walking along x.
		bool deliver_demo( fake_boards_t& boards, const char* folder ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a2_ricochet", 30 );

			for( std::int32_t tick = 0; tick < 30; ++tick )
				add_packet( bytes, sdk::dem_packet, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 64.0f }, 0 );

			add_frame( bytes, sdk::dem_stop, 30 );
			boards.m_path = std::string{ folder } + "/wr.dem";

			if( !write_file( boards.m_path, std::string( bytes.begin( ), bytes.end( ) ) ) )
				return false;

			boards.m_state = demo_state_t::ready;
			++boards.m_revision;

			return true;
		}

		// no ghost while the WR's demo downloads, then it loads and races.
		bool wr_ghost_arrives( rig_t& rig, fake_boards_t& boards, const char* folder ) {
			// the WR's demo downloads: no ghost, and the status says so.
			char status[ 200 ];
			rig.m_timer.set_comparison( timer::comparison_t::world_record );
			rig.frame( );
			rig.m_ghost.status( status, sizeof( status ) );
			const bool waiting = rig.m_ghost.race( ) == race_t::world_record &&
			                     boards.m_asked == timer::comparison_t::world_record && !rig.m_ghost.ghost_ready( ) &&
			                     std::strcmp( status, "no WR ghost for sp_a2_ricochet: its demo is downloading" ) == 0;

			// it arrived: it loads and races.
			if( !deliver_demo( boards, folder ) )
				return false;

			rig.frame( );
			rig.settle( );
			rig.m_ghost.status( status, sizeof( status ) );
			const bool wr = rig.m_ghost.ghost_ready( ) && rig.m_ghost.ghost_samples( ) == 30 &&
			                rig.m_ghost.ghost_header( ).m_source == ghost_source_t::demo &&
			                std::strstr( status, "WR ghost for sp_a2_ricochet, 30 samples" ) &&
			                std::strstr( status, "from the WR's demo" );

			if( !( waiting && wr ) )
				std::printf( "  waiting=%d wr=%d status='%s'\n", waiting, wr, status );

			return waiting && wr;
		}

		// the WR's ghost stays through a new PB, restarts, resets, practice and another chamber.
		bool wr_ghost_stays( rig_t& rig, const char* folder ) {
			// a new local PB is saved but the WR's ghost stays.
			rig.attempt( 1000, 120, true );
			const bool kept = rig.m_ghost.race( ) == race_t::world_record && rig.m_ghost.ghost_samples( ) == 30 &&
			                  fs::exists( fs::u8path( ghost_path( folder, "sp_a2_ricochet", "cm" ) ) );

			// restarts (the map loads again) and a practice finish keep it too,
			// and so does a reset.
			rig.load( "sp_a2_ricochet" );
			rig.attempt( 1200, 60, false );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.load( "sp_a2_ricochet" );
			rig.attempt( 1400, 50, true );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool restarted = rig.m_ghost.race( ) == race_t::world_record && rig.m_ghost.ghost_samples( ) == 30;

			// another chamber and back: the WR from the first attempt on.
			rig.load( "sp_a1_intro4" );
			rig.load( "sp_a2_ricochet" );
			const bool back = rig.m_ghost.race( ) == race_t::world_record && rig.m_ghost.ghost_ready( ) &&
			                  rig.m_ghost.ghost_samples( ) == 30;

			if( !( kept && restarted && back ) )
				std::printf( "  kept=%d restarted=%d back=%d\n", kept, restarted, back );

			return kept && restarted && back;
		}

		// a new comparison waits for the attempt's end; a chosen run without a demo gives no ghost.
		bool comparison_changes( rig_t& rig, fake_boards_t& boards ) {
			char status[ 200 ];

			// switched mid-attempt to best segments: the WR races on to the
			// attempt's end, then the local PB (best segments race the PB).
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.m_timer.set_comparison( timer::comparison_t::best_segments );
			rig.frame( );
			const bool held = rig.m_ghost.race( ) == race_t::world_record && rig.m_ghost.ghost_ready( );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2010, 10, false } );
			rig.frame( );
			rig.settle( );
			rig.m_ghost.status( status, sizeof( status ) );
			const bool pb = rig.m_ghost.race( ) == race_t::local_pb && rig.m_ghost.ghost_samples( ) == 121 &&
			                std::strstr( status, "PB ghost for sp_a2_ricochet, 121 samples" ) &&
			                !std::strstr( status, "demo" );

			// the chosen run has no demo on the board: no ghost, and why.
			boards.m_state = demo_state_t::no_demo;
			rig.m_timer.set_comparison( timer::comparison_t::board_run );
			rig.frame( );
			rig.m_ghost.status( status, sizeof( status ) );
			const bool missing =
			    !rig.m_ghost.ghost_ready( ) && boards.m_asked == timer::comparison_t::board_run &&
			    std::strcmp( status, "no board run ghost for sp_a2_ricochet: it has no demo on the board" ) == 0;

			if( !( held && pb && missing ) )
				std::printf( "  held=%d pb=%d missing=%d status='%s'\n", held, pb, missing, status );

			return held && pb && missing;
		}

		// what the ghost's label says on the screen in an attempt from start; empty without one.
		std::string drawn_label( rig_t& rig, std::int32_t start ) {
			rig.m_events.dispatch( cm_timer_start_event_t{ start } );
			rig.m_state.m_tick              = start;
			rig.m_state.m_player.m_position = { 0, 200, 0 };  // off the ghost's way, or it is faded out
			rig.frame( );

			// 200 units in front of the view, long enough to fade in.
			const view_matrix_t view{ { { 0, -1, 0, 0 }, { 0, 0, 1, -40 }, { 1, 0, 0, 200 }, { 1, 0, 0, 200 } } };
			auto                screen = std::make_unique< screen_frame_t >( );
			rig.m_draw->frame( *screen, view, 1280, 720, 0.0 );
			rig.m_draw->frame( *screen, view, 1280, 720, 0.2 );
			const std::string label = screen->m_label_count == 1 ? screen->m_labels[ 0 ].m_text : "";

			rig.m_events.dispatch( cm_timer_stop_event_t{ start, 0, false } );
			rig.frame( );

			return label;
		}

		// the WR races as the WR while it stands in for the chosen run, and the chosen run as itself once the board
		// has it, though the demo here is the same.
		bool stand_in_is_the_wr( rig_t& rig, fake_boards_t& boards ) {
			// the chosen run isn't on the board.
			boards.m_state            = demo_state_t::ready;
			boards.m_record_stands_in = true;
			++boards.m_revision;
			rig.frame( );
			rig.settle( );
			const bool record = rig.m_ghost.race( ) == race_t::world_record &&
			                    boards.m_asked == timer::comparison_t::world_record &&
			                    text_is( drawn_label( rig, 3000 ).c_str( ), "WR" );

			// now it is.
			boards.m_record_stands_in = false;
			++boards.m_revision;
			rig.frame( );
			rig.settle( );
			const bool chosen = rig.m_ghost.race( ) == race_t::board_run &&
			                    boards.m_asked == timer::comparison_t::board_run &&
			                    text_is( drawn_label( rig, 4000 ).c_str( ), "Board run" );

			return record && chosen;
		}

		// where the run whose way the route line has ends, in ticks; -1 without one.
		std::int32_t route_end( const rig_t& rig ) {
			const route_line::route_t* route = rig.m_ghost.route( );
			return route ? route->m_path.back( ).m_ticks : -1;
		}

		// a new PB has its way at once, and with the route line on, a comparison picked mid-attempt in Practice
		// changes the run at once.
		bool test_ghost_route( ) {
			const TempFolder folder{ "ghost_route" };
			fake_boards_t    boards;
			ghost_sources_t  sources{ };
			sources.m_run_demo       = fake_run_demo;
			sources.m_board_revision = fake_revision;
			sources.m_context        = &boards;
			rig_t rig;

			if( !rig.install( folder.path( ), sources ) || !deliver_demo( boards, folder.path( ) ) )
				return false;

			// the PB, 120 units along x.
			rig.load( "sp_a2_ricochet" );
			const bool none = route_end( rig ) == -1;
			rig.attempt( 1000, 120, true );
			rig.settle( );
			const std::uint32_t pb_revision = rig.m_ghost.run_revision( );
			const bool          pb          = route_end( rig ) > 110;

			// mid-attempt, the WR: 30 ticks of its demo.
			rig.m_ghost.set_needed( true );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.frame( );
			rig.m_timer.set_comparison( timer::comparison_t::world_record );
			rig.frame( );
			rig.settle( );
			const bool wr = rig.m_ghost.race( ) == race_t::world_record && route_end( rig ) > 20 &&
			                route_end( rig ) < 40 && rig.m_ghost.run_revision( ) != pb_revision;

			if( !( none && pb && wr ) )
				std::printf( "  none=%d pb=%d wr=%d\n", none, pb, wr );

			return none && pb && wr;
		}

		// the race follows the comparison: the WR's demo once downloaded (none and why while it isn't), the local PB
		// for best segments; a new PB doesn't push the WR out; a comparison changed while a ghost races waits for the
		// attempt's end.
		bool test_ghost_races( ) {
			const TempFolder folder{ "ghost_races" };
			fake_boards_t    boards;
			ghost_sources_t  sources{ };
			sources.m_run_demo         = fake_run_demo;
			sources.m_record_stands_in = fake_record_stands_in;
			sources.m_board_revision   = fake_revision;
			sources.m_context          = &boards;
			rig_t rig;

			if( !rig.install( folder.path( ), sources ) )
				return false;

			rig.load( "sp_a2_ricochet" );

			// each step goes on from the one before.
			return wr_ghost_arrives( rig, boards, folder.path( ) ) && wr_ghost_stays( rig, folder.path( ) ) &&
			       comparison_changes( rig, boards ) && stand_in_is_the_wr( rig, boards );
		}

		// where the ghost of these samples is along x at a tick; missing when it has no place.
		float x_at( const std::vector< sample_t >& samples, double tick, float missing = -1.0f ) {
			std::size_t cursor{ };
			vector_t    position{ }, angles{ };

			if( !sample_at( samples.data( ), samples.size( ), tick, cursor, position, angles ) )
				return missing;

			return position.m_x;
		}

		// a single player board run's ghost runs on the run's clock: its demo starts 4 ticks after the run's timer
		// (demos::run_start_tick). A demo without the timer is placed by the run's time, back from its end.
		bool test_ghost_run_clock( ) {
			// a demo with the timer: walked from tick 0, the timer started 4 ticks before.
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick < 30; ++tick )
				positions.push_back( { tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f } } );

			demos::keep_run_from( positions, -4 );
			std::vector< sample_t > samples;
			demo_samples( positions.data( ), positions.size( ), samples );
			const bool timed = samples.size( ) == 31 && near( x_at( samples, 0.0 ), 0.0f ) &&
			                   near( x_at( samples, 4.0 ), 0.0f ) && near( x_at( samples, 14.0 ), 100.0f ) &&
			                   near( x_at( samples, 33.0 ), 290.0f );

			// a demo without it.
			const TempFolder                      folder{ "ghost_run_clock" };
			const std::string                     file = std::string{ folder.path( ) } + "/run.dem";
			std::vector< demos::demo_position_t > read;
			const bool                            untimed = write_file( file, walking_demo( "sp_a3_speed_ramp" ) ) &&
			                     demos::read_run_positions_file( file, true, 40, read ) && read.size( ) == 31 &&
			                     read.front( ).m_tick == -11 &&
			                     demo_samples( read.data( ), read.size( ), samples ) == 31 && samples[ 1 ].m_tick == 11;

			if( !( timed && untimed ) )
				std::printf( "  run clock: timed %d (%.1f %.1f) untimed %d\n", timed,
				             static_cast< double >( x_at( samples, 4.0 ) ),
				             static_cast< double >( x_at( samples, 14.0 ) ), untimed );

			return timed && untimed;
		}

		// a frame at a tick, and where the ghost stands along x then.
		float shown_at( rig_t& rig, std::int32_t tick ) {
			rig.m_state.m_tick = tick;
			rig.frame( );

			return rig.m_ghost.shown_position( ).m_x;
		}

		// the ghost is where its runner was at the timer's time: for a
		// demo that started late, through a savestate that takes the timer
		// back, and while a watched demo plays and seeks.
		bool test_ghost_timeline( ) {
			// a 700 tick run whose demo missed the first 600.
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick <= 100; ++tick )
				positions.push_back( { tick, { static_cast< float >( tick ), 0.0f, 0.0f } } );

			demos::keep_run( positions, 700 );

			// it stands at its first place until the demo starts.
			std::vector< sample_t > samples;
			demo_samples( positions.data( ), positions.size( ), samples );
			const bool late = near( x_at( samples, 0.0 ), 0.0f ) && near( x_at( samples, 600.0 ), 0.0f ) &&
			                  near( x_at( samples, 640.0 ), 40.0f ) && near( x_at( samples, 900.0 ), 100.0f );

			const TempFolder folder{ "ghost_timeline" };
			rig_t            rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a ghost of 100 ticks, one unit a tick.
			rig.load( "sp_a1_intro3" );
			rig.attempt( 1000, 100, true );

			// a savestate taken 40 ticks in loads 50 ticks later.
			timer::timer_snapshot_t saved{ };
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			bool savestate = near( shown_at( rig, 2040 ), 40.0f );
			rig.m_timer.save_state( saved );
			savestate = savestate && near( shown_at( rig, 2090 ), 90.0f ) && rig.m_timer.restore_state( saved ) &&
			            near( shown_at( rig, 2041 ), 41.0f );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2060, 60, false } );

			// a demo's run, 5 ticks in at its first frame, then a seek back.
			rig.m_state.m_demo_playback = true;
			rig.m_timer.watch( "sp_a1_intro3" );
			rig.m_timer.set_watched_run( { 5, 100, nullptr, 0 } );
			shown_at( rig, 3000 );
			const bool watched = near( shown_at( rig, 3030 ), 35.0f ) && near( shown_at( rig, 3010 ), 15.0f );

			if( !( late && savestate && watched ) )
				std::printf( "  late=%d savestate=%d watched=%d x=%g\n", late, savestate, watched,
				             static_cast< double >( rig.m_ghost.shown_position( ).m_x ) );

			return late && savestate && watched;
		}

		void add_moment( std::vector< demos::demo_moment_t >& moments, std::int32_t tick, std::int32_t command,
		                 float x ) {
			demos::demo_moment_t one{ };
			one.m_tick         = tick;
			one.m_command_tick = command;
			one.m_position     = { x, 0.0f, 0.0f };
			moments.push_back( one );
		}

		// the samples of the run that started on this server tick.
		std::size_t coop_samples( const std::vector< demos::demo_moment_t >& moments, std::int32_t start,
		                          std::vector< sample_t >& samples ) {
			std::vector< demos::demo_position_t > positions;
			demos::coop_positions( moments, start, positions );

			return demo_samples( positions.data( ), positions.size( ), samples );
		}

		// a coop run's demo is placed from where its timer started, not back from its end: a host's demo ticks skip
		// ahead where the game waited and it ends some ticks after the finish.
		bool test_coop_run_clock( ) {
			// the timer read 1 s (60 ticks) on server tick 400: it started at 340.
			const std::vector< demos::runner_state_t > timer{
			    { 380, -1.0f, false, true }, { 400, 1.0f, false, true }, { 401, 1.0f + 1.0f / 60.0f, false, true } };
			std::vector< demos::demo_moment_t > moments;

			// the host's: one a tick, x the run's tick it shows. the run
			// starts on server tick 120 and lasts 200.
			add_moment( moments, 0, 0, -1.0f );  // before any command

			for( std::int32_t tick = 1; tick < 50; ++tick )
				add_moment( moments, tick, tick + 100, static_cast< float >( tick + 101 - 120 ) );

			for( std::int32_t tick = 70; tick + 80 < 335; ++tick )
				add_moment( moments, tick, tick + 80, static_cast< float >( tick + 81 - 120 ) );

			const bool starts = demos::coop_run_start( timer, moments, 200 ) == 340 &&
			                    demos::coop_run_start( { }, moments, 200 ) == 135 &&
			                    demos::coop_run_start( { }, moments, 0 ) == -1 &&
			                    demos::coop_run_start( { }, { }, 200 ) == -1;

			// the host's samples from the run's start.
			std::vector< sample_t > samples;

			const bool host = coop_samples( moments, 120, samples ) > 0 && samples.front( ).m_tick == 0 &&
			                  near( x_at( samples, 0.0, -1000.0f ), 0.0f ) &&
			                  near( x_at( samples, 10.0, -1000.0f ), 10.0f ) &&
			                  near( x_at( samples, 100.0, -1000.0f ), 100.0f ) &&
			                  near( x_at( samples, 200.0, -1000.0f ), 200.0f );

			// the guest's: one every third tick, its first commands after the
			// start (it waits at its first place), x as above.
			moments.clear( );
			add_moment( moments, 0, 0, -1.0f );

			for( std::int32_t tick = 1; tick < 100; tick += 3 )
				add_moment( moments, tick, tick + 125, static_cast< float >( tick + 126 - 120 ) );

			const bool guest = coop_samples( moments, 120, samples ) > 0 && samples.front( ).m_tick == 0 &&
			                   near( x_at( samples, 0.0, -1000.0f ), 7.0f ) &&
			                   near( x_at( samples, 7.0, -1000.0f ), 7.0f ) &&
			                   near( x_at( samples, 50.0, -1000.0f ), 50.0f ) &&
			                   near( x_at( samples, 51.5, -1000.0f ), 51.5f );

			// one after the demo: no ghost; no start: the whole demo.
			const bool none = coop_samples( moments, 1000, samples ) == 0 && coop_samples( moments, -1, samples ) > 0 &&
			                  near( samples.front( ).m_position.m_x, 7.0f );

			if( !( starts && host && guest && none ) )
				std::printf( "  starts=%d host=%d guest=%d none=%d\n", starts, host, guest, none );

			return starts && host && guest && none;
		}

		// a packet of orange's demo: its client made its last command for lead ticks after the server's own.
		void add_guest_packet( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::int32_t server,
		                       std::int32_t lead ) {
			add_tick_command( bytes, tick, server - 1 + lead );

			coop_packet_t packet{ };
			packet.m_tick        = tick;
			packet.m_server_tick = static_cast< std::uint32_t >( server );
			packet.m_origin      = { static_cast< float >( server - 150 ), 0.0f, 0.0f };
			packet.m_conditions  = -1;

			// the run's timer, 12 ticks in.
			if( server == 162 )
				packet.m_seconds = 12.0f / 60.0f;

			add_coop_packet( bytes, packet );
		}

		// packets without a server tick, while its client waits for the server: only its own clock goes on.
		void add_waiting_packets( std::vector< std::uint8_t >& bytes, std::int32_t& tick, std::int32_t command, float x ) {
			for( int packet = 0; packet < 3; ++packet, tick += 3 ) {
				add_tick_command( bytes, tick, command + packet * 3 );
				add_packet( bytes, sdk::dem_packet, tick, { x, 0.0f, 0.0f }, 0 );
			}
		}

		// orange's demo of a run from server tick 150, x the run's tick. its client waits for the server at 198 and at
		// the end. in between its clock is 6 ticks ahead, and later 7 behind.
		std::string oranges_coop_demo( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_doors", 400 );
			add_coop_start( bytes, 1 );
			std::int32_t tick{ 1 };

			for( std::int32_t server = 150; server <= 198; server += 3, tick += 3 )
				add_guest_packet( bytes, tick, server, 0 );

			add_waiting_packets( bytes, tick, 200, 48.0f );

			for( std::int32_t server = 201; server <= 450; server += 3, tick += 3 )
				add_guest_packet( bytes, tick, server, server < 300 ? 6 : -7 );

			add_waiting_packets( bytes, tick, 445, 300.0f );
			add_frame( bytes, sdk::dem_stop, tick );

			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// whether orange's ghost is where the server had them on each tick of the run, which starts at the demo's timer
		// or the run's time before its end.
		bool runs_on_server_ticks( const std::string& file, bool by_timer ) {
			std::vector< demos::demo_position_t > positions;
			if( !demos::read_run_positions_file( file, by_timer, 300, positions ) )
				return false;

			std::vector< sample_t > samples;
			demo_samples( positions.data( ), positions.size( ), samples );

			for( std::int32_t tick = 0; tick <= 300; ++tick ) {
				const float x = x_at( samples, tick );

				if( !near( x, static_cast< float >( tick ) ) ) {
					std::printf( "  at %.1f on tick %d of the run\n", static_cast< double >( x ), tick );
					return false;
				}
			}

			return true;
		}

		// whatever their client's clock said.
		bool test_orange_run_clock( ) {
			const TempFolder  folder{ "ghost_orange_clock" };
			const std::string file = std::string{ folder.path( ) } + "/orange.dem";

			return write_file( file, oranges_coop_demo( ) ) && runs_on_server_ticks( file, true ) &&
			       runs_on_server_ticks( file, false );
		}

		// blue's demo and the robot the player is.
		struct coop_context_t {
			fake_boards_t* m_boards;
			robot_t*       m_robot;
		};

		demo_state_t coop_run_demo( void* context, const char*, timer::comparison_t, robot_t, char* path,
		                            std::size_t size ) {
			const auto& fake = *static_cast< coop_context_t* >( context )->m_boards;
			copy_text( path, size, fake.m_path.c_str( ) );

			return fake.m_state;
		}

		robot_t coop_robot( void* context ) {
			return *static_cast< coop_context_t* >( context )->m_robot;
		}

		// the boards know the WR's time.
		bool coop_wr( void*, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			run.m_ticks = 300;

			return comparison == timer::comparison_t::world_record;
		}

		void add_coop_tick( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::int32_t command ) {
			add_tick_command( bytes, tick, command );
			add_packet( bytes, sdk::dem_packet, tick, { static_cast< float >( command + 1 - 150 ), 0.0f, 0.0f }, 0 );
		}

		// blue's demo of a 300 tick run from server tick 150, x the run's tick. its own ticks skip 20 at 70 ticks into
		// the run; it has no timer, so the run's time places it.
		std::vector< std::uint8_t > blues_coop_demo( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_doors", 400 );
			add_player( bytes, 0, 2 );

			for( std::int32_t tick = 0; tick < 120; ++tick )
				add_coop_tick( bytes, tick, tick + 100 );

			for( std::int32_t tick = 140; tick + 80 < 450; ++tick )
				add_coop_tick( bytes, tick, tick + 80 );

			add_frame( bytes, sdk::dem_stop, 370 );

			return bytes;
		}

		// the player runs as the demo does; how far the ghost ever is from them.
		float run_the_wrs_run( rig_t& rig ) {
			float worst{ };
			rig.m_events.dispatch( cm_timer_start_event_t{ 5000 } );

			for( std::int32_t tick = 5000; tick <= 5300; ++tick ) {
				rig.m_state.m_tick                  = tick;
				rig.m_state.m_player.m_position.m_x = static_cast< float >( tick - 5000 );
				rig.frame( );
				worst = std::max(
				    worst, std::fabs( rig.m_ghost.shown_position( ).m_x - rig.m_state.m_player.m_position.m_x ) );
			}

			return worst;
		}

		// a coop WR's demo races on the run's clock: a run the same as it keeps the ghost on the player. the demo is
		// blue's, so an orange player gets no ghost from it, and the status says why.
		bool test_coop_demo( ) {
			const TempFolder folder{ "ghost_coop_demo" };

			const std::vector< std::uint8_t > bytes = blues_coop_demo( );

			fake_boards_t boards;
			boards.m_state = demo_state_t::ready;
			boards.m_path  = std::string{ folder.path( ) } + "/wr.dem";
			robot_t         robot{ robot_t::blue };
			coop_context_t  context{ &boards, &robot };
			ghost_sources_t sources{ };
			sources.m_run_demo = coop_run_demo;
			sources.m_robot    = coop_robot;
			sources.m_context  = &context;

			rig_t rig;

			if( !write_file( boards.m_path, std::string( bytes.begin( ), bytes.end( ) ) ) ||
			    !rig.install( folder.path( ), sources, coop_wr ) )
				return false;

			// race the WR.
			rig.load( "mp_coop_doors" );
			rig.m_timer.set_comparison( timer::comparison_t::world_record );
			rig.frame( );
			rig.settle( );

			// the player runs the WR's run: the ghost stays on them.
			bool        on_player = rig.m_ghost.ghost_ready( ) && rig.m_ghost.race( ) == race_t::world_record;
			const float worst     = run_the_wrs_run( rig );

			char status[ 256 ];
			rig.m_ghost.status( status, sizeof( status ) );
			on_player = on_player && worst < 0.01f && std::strstr( status, ", 0 units from you" ) != nullptr;
			rig.m_events.dispatch( cm_timer_stop_event_t{ 5300, 300, false } );
			rig.frame( );

			// orange races only orange's run.
			robot = robot_t::orange;
			rig.frame( );
			rig.settle( );
			rig.m_ghost.status( status, sizeof( status ) );
			const bool other = !rig.m_ghost.ghost_ready( ) &&
			                   std::strstr( status, "the WR's demo is the blue player's, not orange's" ) != nullptr;

			if( !( on_player && other ) )
				std::printf( "  on_player=%d (worst %.1f) other=%d status='%s'\n", on_player,
				             static_cast< double >( worst ), other, status );

			return on_player && other;
		}

		constexpr test_t tests[]{
		    { "ghost coop run clock", test_coop_run_clock },
		    { "ghost coop demo", test_coop_demo },
		    { "ghost orange's run clock", test_orange_run_clock },
		    { "ghost timeline", test_ghost_timeline },
		    { "ghost run clock", test_ghost_run_clock },
		    { "ghost race choice", test_race_choice },
		    { "ghost look", test_ghost_look },
		    { "ghost model", test_ghost_model },
		    { "ghost race look", test_ghost_race_look },
		    { "ghost clock", test_ghost_clock },
		    { "ghost races", test_ghost_races },
		    { "ghost demo samples", test_demo_samples },
		    { "ghost in the air", test_ghost_in_air },
		    { "ghost demo stances", test_ghost_demo_stances },
		    { "ghost route", test_ghost_route },
		    { "ghost format", test_format },
		    { "ghost replay", test_replay },
		    { "ghost pb", test_pb_ghost },
		    { "ghost robots", test_robot_ghosts },
		    { "ghost local feet", test_local_feet },
		    { "ghost rules", test_ghost_rules },
		};
	}

	// ghost tests go here, in this file only.
	test_table_t ghost_tests( ) noexcept {
		return make_table( tests );
	}
}
