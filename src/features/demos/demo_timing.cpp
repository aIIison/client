#include "demo_timing.h"

#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demos.h"
#include "files.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

// evens out a coop demo: its packets at the server's pace, or the joining player's view at each packet.
namespace p2sr::demos {
	namespace {
		using ticks_t = std::vector< std::int32_t >;

		// a frame whose tick may be written again.
		struct timed_frame_t {
			std::size_t  m_offset;
			std::int32_t m_tick;
			std::int32_t m_packet;  // its packet, or -1
		};

		struct packet_t {
			std::int32_t m_tick;    // the recording's
			std::int32_t m_server;  // the server's, when known
			bool         m_timed;
			std::size_t  m_view_offset;
			vector_t     m_view;
		};

		// the value in the middle of a list that isn't empty.
		std::int32_t median( ticks_t values ) {
			const auto middle = values.begin( ) + static_cast< std::ptrdiff_t >( values.size( ) / 2 );
			std::nth_element( values.begin( ), middle, values.end( ) );

			return *middle;
		}
	}

	// -- the packets at the server's pace --

	namespace {
		// packets the server's clock may take to show that it moved against the recording's (a lost stretch, or the
		// two drifting apart).
		constexpr std::size_t clock_window{ 30 };

		// packets in a row without the server's tick that still take theirs from the ones around them.
		constexpr std::size_t untimed_run{ 4 };

		// the packets between two timed ones get ticks between theirs.
		void time_between( std::vector< packet_t >& packets, std::size_t first, std::size_t last ) {
			const std::int32_t from  = packets[ first ].m_server;
			const std::int32_t step  = packets[ last ].m_server - from;
			const auto         count = static_cast< std::int32_t >( last - first );

			for( std::size_t between = first + 1; between < last; ++between ) {
				packets[ between ].m_server = from + step * static_cast< std::int32_t >( between - first ) / count;
				packets[ between ].m_timed  = true;
			}
		}

		// packets that start with another message get a tick between their neighbours'; a long run of them (the server
		// stood still) keeps none.
		void time_the_rest( std::vector< packet_t >& packets ) {
			std::size_t last = packets.size( );

			for( std::size_t at = 0; at < packets.size( ); ++at ) {
				if( !packets[ at ].m_timed )
					continue;

				if( last < at && at - last <= untimed_run + 1 )
					time_between( packets, last, at );

				last = at;
			}
		}

		// the packets' ticks at the server's pace: its own, moved by how far the recording's are from them. that
		// only changes when none of the next packets has it any more.
		ticks_t server_pace( const std::vector< packet_t >& packets ) {
			// how far the two clocks are apart, at each timed packet.
			ticks_t apart;

			for( const packet_t& packet : packets ) {
				if( packet.m_timed )
					apart.push_back( packet.m_tick - packet.m_server );
			}

			// each packet moves by that; one without the server's tick moves as the one before it.
			ticks_t      ticks;
			std::size_t  timed{ };
			std::int32_t offset{ };
			std::int32_t moved{ };

			for( const packet_t& packet : packets ) {
				if( packet.m_timed ) {
					const std::size_t end   = std::min( timed + clock_window, apart.size( ) );
					const auto        first = apart.begin( ) + static_cast< std::ptrdiff_t >( timed );
					const auto        last  = apart.begin( ) + static_cast< std::ptrdiff_t >( end );
					const auto        range = std::minmax_element( first, last );

					if( timed == 0 || offset < *range.first || offset > *range.second )
						offset = median( ticks_t( first, last ) );

					moved = packet.m_server + offset - packet.m_tick;
					++timed;
				}

				ticks.push_back( packet.m_tick + moved );
			}

			// a tick never comes after the next one's.
			for( std::size_t at = ticks.size( ); at > 1; --at )
				ticks[ at - 2 ] = std::min( ticks[ at - 2 ], ticks[ at - 1 ] );

			return ticks;
		}

		// what a packet came with moves along, and stays before the next one: the latest tick of each frame.
		ticks_t latest_ticks( const std::vector< timed_frame_t >& frames, const ticks_t& ticks ) {
			std::int32_t limit{ INT32_MAX };
			ticks_t      limits( frames.size( ) );

			for( std::size_t at = frames.size( ); at > 0; --at ) {
				const timed_frame_t& frame = frames[ at - 1 ];

				if( frame.m_packet >= 0 )
					limit = ticks[ static_cast< std::size_t >( frame.m_packet ) ];

				limits[ at - 1 ] = limit;
			}

			return limits;
		}

		// every frame's tick again, the packets' at ticks.
		void write_ticks( std::uint8_t* bytes, const std::vector< timed_frame_t >& frames, const ticks_t& ticks ) {
			const ticks_t limits = latest_ticks( frames, ticks );

			std::int32_t moved{ };
			std::int32_t last{ 1 };

			for( std::size_t at = 0; at < frames.size( ); ++at ) {
				const timed_frame_t& frame = frames[ at ];
				std::int32_t         tick  = frame.m_tick + moved;

				if( frame.m_packet >= 0 ) {
					tick  = ticks[ static_cast< std::size_t >( frame.m_packet ) ];
					moved = tick - frame.m_tick;
				}

				// never back in time. the tick is after the frame's command byte.
				last = std::max( last, std::min( tick, limits[ at ] ) );
				std::memcpy( bytes + frame.m_offset + 1, &last, sizeof( last ) );
			}
		}
	}

	// -- when the view was really there --

	namespace {
		// how many ticks from a packet's own its view may have been at.
		constexpr std::array< std::int32_t, 4 > view_shifts{ 0, -1, 1, -2 };
		constexpr std::size_t                   shift_count{ view_shifts.size( ) };

		// the most a change of the view's speed (units a tick) counts: past it is a portal or a drop, which no timing
		// makes smooth.
		constexpr float view_jump{ 20.0f };

		// what a tick away from the packet's own costs, so a still view stays on it, and a tick of change from one
		// packet to the next.
		constexpr float shift_cost{ 0.01f };
		constexpr float change_cost{ 0.15f };
		constexpr float impossible{ 1e9f };

		// a value for every pair of shifts the last two packets can have: [ the one before ][ this one ].
		template < typename value_t >
		using pairs_t = std::array< std::array< value_t, shift_count >, shift_count >;

		// the cheapest way to a packet, by its pair of shifts, and the view's velocity there.
		struct view_step_t {
			pairs_t< float >    m_costs{ };
			pairs_t< vector_t > m_moves{ };
		};

		// a pair's cheapest way: its cost, and the shift of the packet before the pair.
		struct way_t {
			float        m_cost{ impossible };
			std::uint8_t m_earlier{ };
		};

		// what a pair of shifts costs by itself.
		float own_cost( std::size_t before, std::size_t shift ) {
			return change_cost * static_cast< float >( std::abs( view_shifts[ shift ] - view_shifts[ before ] ) ) +
			       shift_cost * static_cast< float >( std::abs( view_shifts[ shift ] ) );
		}

		// the ticks from the packet before at to at, each shifted by one of view_shifts.
		std::int32_t shifted_step( const ticks_t& ticks, std::size_t at, std::size_t before, std::size_t shift ) {
			return ticks[ at ] + view_shifts[ shift ] - ticks[ at - 1 ] - view_shifts[ before ];
		}

		// the view's velocity from the packet before at to at, step ticks apart (on the same tick, as over half of
		// one); false when the shifts put it first.
		bool view_velocity( const std::vector< packet_t >& packets, std::size_t at, std::int32_t step, vector_t& out ) {
			const vector_t& from = packets[ at - 1 ].m_view;
			const vector_t& to   = packets[ at ].m_view;
			const float     part = step > 0 ? 1.0f / static_cast< float >( step ) : 2.0f;

			out = { ( to.m_x - from.m_x ) * part, ( to.m_y - from.m_y ) * part, ( to.m_z - from.m_z ) * part };

			return step >= 0;
		}

		// the second packet's step: no velocity before it to compare with.
		view_step_t first_step( const std::vector< packet_t >& packets, const ticks_t& ticks ) {
			view_step_t first;

			for( std::size_t before = 0; before < shift_count; ++before ) {
				for( std::size_t shift = 0; shift < shift_count; ++shift ) {
					const std::int32_t step  = shifted_step( ticks, 1, before, shift );
					const bool         moves = view_velocity( packets, 1, step, first.m_moves[ before ][ shift ] );

					first.m_costs[ before ][ shift ] = moves ? own_cost( before, shift ) : impossible;
				}
			}

			return first;
		}

		// of all the shifts the packet before the pair can have, the one that costs the least with this velocity.
		way_t cheapest_way( const view_step_t& last_step, const vector_t& move, std::size_t before,
		                    std::size_t shift ) {
			way_t way;

			for( std::size_t earlier = 0; earlier < shift_count; ++earlier ) {
				const vector_t& last = last_step.m_moves[ earlier ][ before ];
				const float     change =
				    std::min( std::hypot( move.m_x - last.m_x, move.m_y - last.m_y, move.m_z - last.m_z ), view_jump );
				const float cost = last_step.m_costs[ earlier ][ before ] + change + own_cost( before, shift );

				if( cost < way.m_cost ) {
					way.m_cost    = cost;
					way.m_earlier = static_cast< std::uint8_t >( earlier );
				}
			}

			return way;
		}

		// only the differences count: the sums stay small.
		void keep_small( pairs_t< float >& costs ) {
			float least = impossible;

			for( const auto& row : costs )
				least = std::min( least, *std::min_element( row.begin( ), row.end( ) ) );

			for( auto& row : costs ) {
				for( float& cost : row )
					cost -= least;
			}
		}

		// the step from the packet before at to at; came_from gets each pair's way back.
		view_step_t next_step( const std::vector< packet_t >& packets, const ticks_t& ticks, std::size_t at,
		                       const view_step_t& last, pairs_t< std::uint8_t >& came_from ) {
			view_step_t next;

			for( std::size_t before = 0; before < shift_count; ++before ) {
				for( std::size_t shift = 0; shift < shift_count; ++shift ) {
					vector_t&          move = next.m_moves[ before ][ shift ];
					const std::int32_t step = shifted_step( ticks, at, before, shift );
					way_t              way;

					if( view_velocity( packets, at, step, move ) )
						way = cheapest_way( last, move, before, shift );

					next.m_costs[ before ][ shift ] = way.m_cost;
					came_from[ before ][ shift ]    = way.m_earlier;
				}
			}

			keep_small( next.m_costs );

			return next;
		}

		// the ticks the view was really at with each packet: of all the ways to shift each packet's own by one of
		// view_shifts, the one with the smallest changes of the view's velocity.
		ticks_t view_clock( const std::vector< packet_t >& packets, ticks_t ticks ) {
			if( packets.size( ) < 3 )
				return ticks;

			// forward, packet by packet, for every pair of shifts the last two can have.
			std::vector< pairs_t< std::uint8_t > > came_from( packets.size( ) );
			view_step_t                            step = first_step( packets, ticks );

			for( std::size_t at = 2; at < packets.size( ); ++at )
				step = next_step( packets, ticks, at, step, came_from[ at ] );

			// the cheapest pair at the end.
			std::size_t before{ }, shift{ };

			for( std::size_t first = 0; first < shift_count; ++first ) {
				for( std::size_t second = 0; second < shift_count; ++second ) {
					if( step.m_costs[ first ][ second ] < step.m_costs[ before ][ shift ] ) {
						before = first;
						shift  = second;
					}
				}
			}

			// and back along the way to it.
			for( std::size_t at = packets.size( ); at > 0; --at ) {
				const std::size_t earlier = at > 2 ? came_from[ at - 1 ][ before ][ shift ] : 0;

				ticks[ at - 1 ] += view_shifts[ shift ];
				shift  = before;
				before = earlier;
			}

			return ticks;
		}
	}

	// -- the view at each packet --

	namespace {
		// the view at tick, part of the way from one packet's (at from) to the next one's (at to).
		vector_t view_between( const vector_t& a, const vector_t& b, std::int32_t from, std::int32_t to,
		                       std::int32_t tick ) {
			const float part = static_cast< float >( tick - from ) / static_cast< float >( to - from );

			return { a.m_x + ( b.m_x - a.m_x ) * part, a.m_y + ( b.m_y - a.m_y ) * part,
			         a.m_z + ( b.m_z - a.m_z ) * part };
		}

		// the view at each packet's own tick, from where it was on its clock.
		void even_view( std::vector< packet_t >& packets ) {
			ticks_t ticks, late;

			for( const packet_t& packet : packets )
				ticks.push_back( packet.m_tick );

			const ticks_t clock = view_clock( packets, ticks );

			// how late the view's clock is, all in all.
			for( std::size_t at = 0; at < packets.size( ); ++at )
				late.push_back( clock[ at ] - ticks[ at ] );

			const std::int32_t delay = median( std::move( late ) );

			const std::vector< packet_t > recorded = packets;
			std::size_t                   from{ };

			for( packet_t& packet : packets ) {
				const std::int32_t tick = packet.m_tick + delay;

				// the two recorded views around that tick.
				while( from + 1 < clock.size( ) && clock[ from + 1 ] <= tick )
					++from;

				if( from + 1 == clock.size( ) || clock[ from ] > tick )
					continue;

				const vector_t view = view_between( recorded[ from ].m_view, recorded[ from + 1 ].m_view, clock[ from ],
				                                    clock[ from + 1 ], tick );

				// one that comes out far from the recording's (a portal in between) stays the recording's.
				const float apart = std::hypot( view.m_x - packet.m_view.m_x, view.m_y - packet.m_view.m_y,
				                                view.m_z - packet.m_view.m_z );

				if( apart < view_jump * 2.0f )
					packet.m_view = view;
			}
		}

		void write_views( std::uint8_t* bytes, const std::vector< packet_t >& packets ) {
			for( const packet_t& packet : packets )
				std::memcpy( bytes + packet.m_view_offset, &packet.m_view, sizeof( packet.m_view ) );
		}
	}

	// -- a whole demo --

	namespace {
		// a demo's frames from its sync tick on, and its packets.
		struct recording_t {
			const std::uint8_t*          m_bytes{ };
			bool                         m_synced{ };
			std::vector< timed_frame_t > m_frames;
			std::vector< packet_t >      m_packets;

			// always true: every frame is looked at.
			bool take( const frame_t& frame ) {
				m_synced = m_synced || frame.m_command == command_sync_tick;

				if( !m_synced || frame.m_tick <= 0 )
					return true;

				timed_frame_t timed{ frame.m_offset, frame.m_tick, -1 };

				if( frame.m_command == command_packet ) {
					timed.m_packet = static_cast< std::int32_t >( m_packets.size( ) );
					add_packet( frame );
				}

				m_frames.push_back( timed );

				return true;
			}

			// the view is after the packet's flags.
			void add_packet( const frame_t& frame ) {
				const std::uint8_t* view = frame.m_info + 4;

				packet_t packet{ };
				packet.m_tick        = frame.m_tick;
				packet.m_timed       = packet_server_tick( frame, packet.m_server );
				packet.m_view_offset = static_cast< std::size_t >( view - m_bytes );
				std::memcpy( &packet.m_view, view, sizeof( packet.m_view ) );

				m_packets.push_back( packet );
			}
		};

		// most packets come more than a tick after the one before: the joining player's recording.
		bool sparse( const std::vector< packet_t >& packets ) {
			std::size_t apart{ };

			for( std::size_t at = 1; at < packets.size( ); ++at )
				apart += packets[ at ].m_tick - packets[ at - 1 ].m_tick > 1 ? 1 : 0;

			return apart * 2 > packets.size( );
		}
	}

	bool even_playback( std::uint8_t* bytes, std::size_t size ) {
		// a coop demo says which robot it plays.
		if( recorded_robot( bytes, size ) == robot_t::none )
			return false;

		// its frames and packets, in file order.
		recording_t demo{ };
		demo.m_bytes = bytes;

		const bool whole = walk_frames( bytes, size, header_size, false,
		                                [ & ]( const frame_t& frame ) { return demo.take( frame ); } );

		if( !whole || demo.m_packets.empty( ) )
			return false;

		// the joining player's: the packets stay, the view moves.
		if( sparse( demo.m_packets ) ) {
			even_view( demo.m_packets );
			write_views( bytes, demo.m_packets );
			return true;
		}

		// any other: the packets move to the server's pace.
		time_the_rest( demo.m_packets );
		write_ticks( bytes, demo.m_frames, server_pace( demo.m_packets ) );

		return true;
	}

	std::string even_demo( const std::string& path, const std::string& folder ) {
		std::string bytes;

		if( !read_demo( path, bytes ) )
			return path;

		if( !even_playback( reinterpret_cast< std::uint8_t* >( bytes.data( ) ), bytes.size( ) ) )
			return path;

		// the two newest copies stay, so the one the game still reads is never written over.
		static bool second{ };
		second = !second;

		const std::string copy = folder + ( second ? "/playing_2.dem" : "/playing_1.dem" );

		return write_file( copy, bytes ) ? copy : path;
	}
}
