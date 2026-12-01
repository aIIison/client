#include "ghost/ghost.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer/timer.h"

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
		using namespace ghost;

		bool near( float a, float b ) {
			return std::fabs( a - b ) < 0.001f;
		}

		std::vector< sample_t > straight_line( ) {
			// ticks 0, 2, 3, 10: x moves 10 units a tick, yaw turns.
			return { { 0, { 0, 0, 0 }, { 0, 170, 0 } }, { 2, { 20, 0, 0 }, { 0, -170, 0 } }, { 3, { 30, 0, 0 }, { 0, -160, 0 } }, { 10, { 100, 0, 5 }, { 10, 0, 0 } } };
		}

		// a file written reads back exactly; damaged ones say why.
		bool test_format( ) {
			ghost_header_t header{ };
			copy_text( header.m_map, "sp_a1_intro3" );
			copy_text( header.m_category, "cm" );
			header.m_ticks                      = 600;
			const std::vector< sample_t > line  = straight_line( );
			const std::string             bytes = write_ghost( header, line.data( ), line.size( ) );
			ghost_header_t                read{ };
			std::vector< sample_t >       samples;
			std::string                   error;
			if( !read_ghost( bytes, read, samples, error ) || std::strcmp( read.m_map, "sp_a1_intro3" ) != 0 || std::strcmp( read.m_category, "cm" ) != 0 ||
			    read.m_ticks != 600 || !near( read.m_interval_per_tick, 1.0f / 60.0f ) || read.m_source != ghost_source_t::attempt || samples.size( ) != 4 ||
			    samples[ 3 ].m_tick != 10 || !near( samples[ 3 ].m_position.m_z, 5.0f ) || !near( samples[ 1 ].m_angles.m_y, -170.0f ) )
				return false;

			// every damage is refused with a reason.
			std::string newer     = bytes;
			newer[ 8 ]            = 2;
			std::string backwards = write_ghost( header, std::vector< sample_t >{ line[ 1 ], line[ 0 ] }.data( ), 2 );
			for( const std::string& bad : { std::string{ "P2SRGHST" }, bytes.substr( 0, bytes.size( ) - 1 ), std::string{ "NOTAGHOSTFILE" } + bytes, newer, backwards } ) {
				error.clear( );
				if( read_ghost( bad, read, samples, error ) || error.empty( ) || !samples.empty( ) )
					return false;
			}

			// workshop map names don't make folders.
			const std::string path = ghost_path( "/data", "workshop/123/name", "cm" );
			return path.find( "ghosts" ) != std::string::npos && path.find( "workshop_123_name.ghost" ) != std::string::npos;
		}

		// replay follows the tick: forward, between samples, skipped and repeated
		// ticks, a jump back, and both ends.
		bool test_replay( ) {
			const std::vector< sample_t > line = straight_line( );
			std::size_t                   cursor{ };
			vector_t                      position{ }, angles{ };
			const auto                    at = [ & ]( double tick ) {
                return sample_at( line.data( ), line.size( ), tick, cursor, position, angles );
			};

			if( !at( 1.0 ) || !near( position.m_x, 10.0f ) || !near( angles.m_y, 180.0f ) )  // halfway from 170 to -170 the short way
				return false;
			if( !at( 1.0 ) || !near( position.m_x, 10.0f ) )  // a repeated tick
				return false;
			if( !at( 6.5 ) || !near( position.m_x, 65.0f ) || !near( position.m_z, 2.5f ) || cursor != 2 )  // a skip past samples
				return false;
			if( !at( 2.0 ) || !near( position.m_x, 20.0f ) || cursor != 1 )  // a jump back
				return false;
			if( !at( -5.0 ) || !near( position.m_x, 0.0f ) || !at( 400.0 ) || !near( position.m_x, 100.0f ) )  // before the start, after the end
				return false;

			std::size_t none{ };
			return !sample_at( nullptr, 0, 1.0, none, position, angles ) && near( lerp_angle( 350.0f, 10.0f, 0.5f ), 360.0f ) && near( lerp_angle( 10.0f, 350.0f, 0.25f ), 5.0f );
		}

		// the client's parts the ghost needs: events, a store and the CM timer.
		struct rig_t {
			Events       m_events;
			Store        m_store;
			timer::Timer m_timer;
			ghost::Ghost m_ghost;
			game_state_t m_state{ };
			// a WorldDraw is too big for a test's stack.
			std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
			std::size_t                  m_racing_shapes{ };  // the most shapes seen during an attempt

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;
				const bool ok               = m_store.open( folder ) && m_timer.install( { &m_events, &m_store, nullptr } ) &&
				                m_ghost.install( { &m_events, &m_timer, folder, m_draw.get( ) } );
				m_ghost.set_enabled( true );
				return ok;
			}

			// the store's worker has the attempt: the next start reads the PB.
			void settle( ) {
				std::string  body;
				std::int64_t fetched_at{ };
				m_store.cached_response( "flush", body, fetched_at );
				m_ghost.flush( );
			}

			void load( const char* map ) {
				copy_text( m_state.m_map, map );
				m_events.dispatch( map_loaded_event_t{ map } );
				settle( );
			}

			// an attempt of length ticks, one frame a tick (every third tick
			// repeated, to show repeats add nothing); finished or reset.
			void attempt( std::int32_t start, std::int32_t length, bool finished ) {
				m_events.dispatch( cm_timer_start_event_t{ start } );
				for( std::int32_t tick = start; tick <= start + length; ++tick ) {
					m_state.m_tick                  = tick;
					m_state.m_player.m_position.m_x = static_cast< float >( tick - start );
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

		// a PB becomes the ghost and its file; a slower or reset attempt
		// doesn't replace it; a faster one does; the next start loads it.
		bool test_pb_ghost( ) {
			const TempFolder folder{ "ghost" };
			{
				rig_t rig;
				if( !rig.install( folder.path( ) ) )
					return false;
				rig.load( "sp_a1_intro3" );
				if( rig.m_ghost.has_ghost( ) )
					return false;

				rig.attempt( 1000, 600, true );
				if( !rig.m_ghost.has_ghost( ) || rig.m_ghost.ghost_samples( ) != 601 || rig.m_ghost.ghost_header( ).m_ticks != 600 ||
				    !fs::exists( fs::u8path( ghost_path( folder.path( ), "sp_a1_intro3", "cm" ) ) ) )
					return false;

				// slower and reset attempts race the ghost but don't replace it.
				// the ghost draws into its own layer (a box and a view line) while
				// racing, beside a trigger box that stays, and is gone between attempts.
				rig.m_draw->add_box( draw_layer_t::triggers, { }, { 8, 8, 8 }, 0.0f, 0xFFFFFFFFu );
				rig.attempt( 3000, 700, true );
				rig.attempt( 5000, 100, false );
				if( rig.m_ghost.ghost_header( ).m_ticks != 600 || rig.m_ghost.drawn( ) < 700 || rig.m_racing_shapes != 3 || rig.m_draw->count( ) != 1 )
					return false;
				rig.m_draw->clear( draw_layer_t::triggers );

				rig.attempt( 7000, 500, true );
				if( rig.m_ghost.ghost_header( ).m_ticks != 500 || rig.m_ghost.ghost_samples( ) != 501 )
					return false;
				rig.m_ghost.remove( );
			}

			// a fresh start reads the 500 tick ghost back from disk.
			rig_t rig;
			if( !rig.install( folder.path( ) ) )
				return false;
			rig.load( "sp_a1_intro3" );
			if( !rig.m_ghost.has_ghost( ) || rig.m_ghost.ghost_header( ).m_ticks != 500 || rig.m_ghost.ghost_samples( ) != 501 )
				return false;

			// another map has no ghost, and doesn't draw this one.
			rig.load( "sp_a1_intro4" );
			const std::uint32_t draws = rig.m_ghost.drawn( );
			rig.m_racing_shapes       = 0;
			rig.attempt( 9000, 50, false );
			char status[ 200 ];
			rig.m_ghost.status( status, sizeof( status ) );
			return !rig.m_ghost.has_ghost( ) && rig.m_ghost.drawn( ) == draws && rig.m_racing_shapes == 0 && std::strstr( status, "no ghost for sp_a1_intro4" ) != nullptr;
		}

		// practice attempts are never PBs; switched off, nothing records; a
		// damaged file is ignored with its reason in the status.
		bool test_ghost_rules( ) {
			const TempFolder folder{ "ghost_rules" };
			rig_t            rig;
			if( !rig.install( folder.path( ) ) )
				return false;
			rig.load( "sp_a2_laser_intro" );

			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.attempt( 100, 300, true );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( rig.m_ghost.has_ghost( ) )
				return false;

			rig.m_ghost.set_enabled( false );
			rig.attempt( 1000, 300, true );
			char status[ 200 ];
			rig.m_ghost.status( status, sizeof( status ) );
			if( rig.m_ghost.has_ghost( ) || rig.m_ghost.recorded_samples( ) != 0 || std::strcmp( status, "off" ) != 0 )
				return false;
			rig.m_ghost.set_enabled( true );

			const std::string path = ghost_path( folder.path( ), "sp_a2_laser_intro", "cm" );
			fs::create_directories( fs::u8path( path ).parent_path( ) );
			write_file( path, "P2SRGHST and then nonsense" );
			rig.load( "sp_a2_laser_intro" );
			rig.m_ghost.status( status, sizeof( status ) );
			return !rig.m_ghost.has_ghost( ) && std::strstr( status, "ignored" ) != nullptr && std::strstr( status, "#91" ) == nullptr;
		}

		// a board run's demo as a ghost (#360): ticks from its first position,
		// feet under the eye, facing the way it moves; a repeated tick and a
		// standstill add nothing new.
		bool test_demo_samples( ) {
			const demos::demo_position_t positions[]{ { 100, { 0, 0, 64 } }, { 102, { 0, 20, 64 } }, { 102, { 5, 5, 5 } }, { 104, { 0, 20, 64 } }, { 106, { -20, 20, 128 } } };
			std::vector< sample_t >      samples;
			const std::size_t            count = demo_samples( positions, 5, samples );
			const bool                   made  = count == 4 && samples[ 0 ].m_tick == 0 && samples[ 3 ].m_tick == 6 && near( samples[ 0 ].m_position.m_z, 0.0f ) &&
			                  near( samples[ 3 ].m_position.m_z, 64.0f ) && near( samples[ 1 ].m_position.m_y, 20.0f );
			const bool facing = near( samples[ 0 ].m_angles.m_y, 90.0f ) && near( samples[ 1 ].m_angles.m_y, 90.0f ) && near( samples[ 2 ].m_angles.m_y, 180.0f ) &&
			                    near( samples[ 3 ].m_angles.m_y, 180.0f ) && near( samples[ 0 ].m_angles.m_x, 0.0f );
			const bool empty = demo_samples( nullptr, 0, samples ) == 0 && samples.empty( );
			return made && facing && empty;
		}

		constexpr test_t tests[]{
		    { "ghost demo samples", test_demo_samples },
		    { "ghost format", test_format },
		    { "ghost replay", test_replay },
		    { "ghost pb", test_pb_ghost },
		    { "ghost rules", test_ghost_rules },
		};
	}

	// ghost tests go here, in this file only.
	test_table_t ghost_tests( ) noexcept {
		return make_table( tests );
	}
}
