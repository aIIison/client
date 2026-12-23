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

namespace p2sr::demos {
	namespace {
		// packets the server's clock may take to show that it moved against
		// the recording's (a lost stretch, or the two drifting apart).
		constexpr std::size_t clock_window{ 30 };
		// packets in a row without the server's tick that still take theirs
		// from the ones around them.
		constexpr std::size_t untimed_run{ 4 };
		// how many ticks from a packet's own its view may have been at.
		constexpr std::array< std::int32_t, 4 > view_shifts{ 0, -1, 1, -2 };
		constexpr std::size_t                   shift_count{ view_shifts.size( ) };
		// the most a change of the view's speed (units a tick) counts: past it
		// is a portal or a drop, which no timing makes smooth.
		constexpr float view_jump{ 20.0f };
		// what a tick away from the packet's own costs, so a still view stays on
		// it, and a tick of change from one packet to the next.
		constexpr float shift_cost{ 0.01f };
		constexpr float change_cost{ 0.15f };
		constexpr float impossible{ 1e9f };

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

		using ticks_t = std::vector< std::int32_t >;

		// packets that start with another message get a tick between their
		// neighbours'; a long run of them (the server stood still) keeps none.
		void time_the_rest( std::vector< packet_t >& packets ) {
			std::size_t last = packets.size( );

			for( std::size_t at = 0; at < packets.size( ); ++at ) {
				if( !packets[ at ].m_timed )
					continue;

				if( last < at && at - last <= untimed_run + 1 ) {
					const std::int32_t from = packets[ last ].m_server;
					const std::int32_t step = packets[ at ].m_server - from;

					for( std::size_t between = last + 1; between < at; ++between ) {
						packets[ between ].m_server = from + step * static_cast< std::int32_t >( between - last ) /
						                                         static_cast< std::int32_t >( at - last );
						packets[ between ].m_timed = true;
					}
				}

				last = at;
			}
		}

		// the packets' ticks at the server's pace: its own, moved by how far the
		// recording's are from them. that only changes when none of the next
		// packets has it any more.
		ticks_t server_pace( const std::vector< packet_t >& packets ) {
			ticks_t apart, ticks;

			for( const packet_t& packet : packets ) {
				if( packet.m_timed )
					apart.push_back( packet.m_tick - packet.m_server );
			}

			ticks_t      window;
			std::size_t  timed{ };
			std::int32_t offset{ };
			std::int32_t moved{ };

			for( const packet_t& packet : packets ) {
				if( packet.m_timed ) {
					const auto first = apart.begin( ) + static_cast< std::ptrdiff_t >( timed );
					const auto last  = apart.begin( ) +
					                  static_cast< std::ptrdiff_t >( std::min( timed + clock_window, apart.size( ) ) );
					const auto range = std::minmax_element( first, last );

					if( timed == 0 || offset < *range.first || offset > *range.second ) {
						window.assign( first, last );

						const auto middle = window.begin( ) + static_cast< std::ptrdiff_t >( window.size( ) / 2 );
						std::nth_element( window.begin( ), middle, window.end( ) );
						offset = *middle;
					}

					moved = packet.m_server + offset - packet.m_tick;
					++timed;
				}

				ticks.push_back( packet.m_tick + moved );
			}

			for( std::size_t at = ticks.size( ); at > 1; --at )
				ticks[ at - 2 ] = std::min( ticks[ at - 2 ], ticks[ at - 1 ] );

			return ticks;
		}

		// the ticks from the packet before at to at, each shifted by one of view_shifts.
		std::int32_t shifted_step( const ticks_t& ticks, std::size_t at, std::size_t before, std::size_t shift ) {
			return ticks[ at ] + view_shifts[ shift ] - ticks[ at - 1 ] - view_shifts[ before ];
		}

		// the view's velocity from the packet before at to at, step ticks apart
		// (on the same tick, as over half of one); false when the shifts put it first.
		bool view_velocity( const std::vector< packet_t >& packets, std::size_t at, std::int32_t step, vector_t& out ) {
			const vector_t& from = packets[ at - 1 ].m_view;
			const vector_t& to   = packets[ at ].m_view;
			const float     part = step > 0 ? 1.0f / static_cast< float >( step ) : 2.0f;

			out = { ( to.m_x - from.m_x ) * part, ( to.m_y - from.m_y ) * part, ( to.m_z - from.m_z ) * part };

			return step >= 0;
		}

		// the ticks the view was really at with each packet: of all the ways to
		// shift each packet's own by one of view_shifts, the one with the
		// smallest changes of the view's velocity. worked out packet by packet,
		// for every pair of shifts the last two can have.
		ticks_t view_clock( const std::vector< packet_t >& packets, ticks_t ticks ) {
			using pairs_t = std::array< std::array< float, shift_count >, shift_count >;
			using from_t  = std::array< std::array< std::uint8_t, shift_count >, shift_count >;

			if( packets.size( ) < 3 )
				return ticks;

			const auto own_cost = []( std::size_t before, std::size_t shift ) {
				return change_cost * static_cast< float >( std::abs( view_shifts[ shift ] - view_shifts[ before ] ) ) +
				       shift_cost * static_cast< float >( std::abs( view_shifts[ shift ] ) );
			};

			pairs_t  costs{ };
			vector_t moves[ shift_count ][ shift_count ]{ };

			for( std::size_t before = 0; before < shift_count; ++before ) {
				for( std::size_t shift = 0; shift < shift_count; ++shift )
					costs[ before ][ shift ] = view_velocity( packets, 1, shifted_step( ticks, 1, before, shift ),
					                                          moves[ before ][ shift ] )
					                               ? own_cost( before, shift )
					                               : impossible;
			}

			std::vector< from_t > came_from( packets.size( ) );

			for( std::size_t at = 2; at < packets.size( ); ++at ) {
				pairs_t  next{ };
				vector_t next_moves[ shift_count ][ shift_count ]{ };

				for( std::size_t before = 0; before < shift_count; ++before ) {
					for( std::size_t shift = 0; shift < shift_count; ++shift ) {
						vector_t& move          = next_moves[ before ][ shift ];
						next[ before ][ shift ] = impossible;

						if( !view_velocity( packets, at, shifted_step( ticks, at, before, shift ), move ) )
							continue;

						for( std::size_t earlier = 0; earlier < shift_count; ++earlier ) {
							const vector_t& last = moves[ earlier ][ before ];
							const float     change =
							    std::min( std::hypot( move.m_x - last.m_x, move.m_y - last.m_y, move.m_z - last.m_z ),
							              view_jump );
							const float cost = costs[ earlier ][ before ] + change + own_cost( before, shift );

							if( cost < next[ before ][ shift ] ) {
								next[ before ][ shift ]            = cost;
								came_from[ at ][ before ][ shift ] = static_cast< std::uint8_t >( earlier );
							}
						}
					}
				}

				costs = next;
				std::memcpy( moves, next_moves, sizeof( moves ) );

				// only the differences count: the sums stay small.
				float least = impossible;

				for( const auto& row : costs )
					least = std::min( least, *std::min_element( row.begin( ), row.end( ) ) );

				for( auto& row : costs ) {
					for( float& cost : row )
						cost -= least;
				}
			}

			std::size_t before{ }, shift{ };

			for( std::size_t first = 0; first < shift_count; ++first ) {
				for( std::size_t second = 0; second < shift_count; ++second ) {
					if( costs[ first ][ second ] < costs[ before ][ shift ] ) {
						before = first;
						shift  = second;
					}
				}
			}

			for( std::size_t at = packets.size( ); at > 0; --at ) {
				const std::size_t earlier = at > 2 ? came_from[ at - 1 ][ before ][ shift ] : 0;
				ticks[ at - 1 ] += view_shifts[ shift ];
				shift  = before;
				before = earlier;
			}

			return ticks;
		}

		// the view at each packet's own tick, from where it was on its clock.
		// one that comes out far from the recording's (a portal in between)
		// stays the recording's.
		void even_view( std::vector< packet_t >& packets ) {
			ticks_t ticks, late;

			for( const packet_t& packet : packets )
				ticks.push_back( packet.m_tick );

			const ticks_t clock = view_clock( packets, ticks );

			for( std::size_t at = 0; at < packets.size( ); ++at )
				late.push_back( clock[ at ] - ticks[ at ] );

			const auto middle = late.begin( ) + static_cast< std::ptrdiff_t >( late.size( ) / 2 );
			std::nth_element( late.begin( ), middle, late.end( ) );

			const std::vector< packet_t > recorded = packets;
			std::size_t                   from{ };

			for( packet_t& packet : packets ) {
				const std::int32_t tick = packet.m_tick + *middle;

				while( from + 1 < clock.size( ) && clock[ from + 1 ] <= tick )
					++from;

				if( from + 1 == clock.size( ) || clock[ from ] > tick )
					continue;

				const vector_t& a    = recorded[ from ].m_view;
				const vector_t& b    = recorded[ from + 1 ].m_view;
				const float     part = static_cast< float >( tick - clock[ from ] ) /
				                   static_cast< float >( clock[ from + 1 ] - clock[ from ] );
				const vector_t view{ a.m_x + ( b.m_x - a.m_x ) * part, a.m_y + ( b.m_y - a.m_y ) * part,
				                     a.m_z + ( b.m_z - a.m_z ) * part };
				const float    apart = std::hypot( view.m_x - packet.m_view.m_x, view.m_y - packet.m_view.m_y,
				                                   view.m_z - packet.m_view.m_z );

				if( apart < view_jump * 2.0f )
					packet.m_view = view;
			}
		}

		// most packets come more than a tick after the one before: the joining
		// player's recording.
		bool sparse( const std::vector< packet_t >& packets ) {
			std::size_t apart{ };

			for( std::size_t at = 1; at < packets.size( ); ++at )
				apart += packets[ at ].m_tick - packets[ at - 1 ].m_tick > 1 ? 1 : 0;

			return apart * 2 > packets.size( );
		}

		void take_frame( const frame_t& frame, const std::uint8_t* bytes, std::vector< timed_frame_t >& commands,
		                 std::vector< packet_t >& packets ) {
			timed_frame_t command{ frame.m_offset, frame.m_tick, -1 };

			if( frame.m_command == command_packet ) {
				command.m_packet = static_cast< std::int32_t >( packets.size( ) );

				packet_t packet{ frame.m_tick, 0, false, static_cast< std::size_t >( frame.m_info + 4 - bytes ), {} };
				packet.m_timed = packet_server_tick( frame, packet.m_server );
				std::memcpy( &packet.m_view, frame.m_info + 4, sizeof( packet.m_view ) );
				packets.push_back( packet );
			}

			commands.push_back( command );
		}
	}

	bool even_playback( std::uint8_t* bytes, std::size_t size ) {
		if( recorded_robot( bytes, size ) == robot_t::none )
			return false;

		std::vector< timed_frame_t > commands;
		std::vector< packet_t >      packets;
		bool                         synced{ };
		const bool whole = walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			synced = synced || frame.m_command == command_sync_tick;
			if( synced && frame.m_tick > 0 )
				take_frame( frame, bytes, commands, packets );
			return true;
		} );

		if( !whole || packets.empty( ) )
			return false;

		if( sparse( packets ) ) {
			even_view( packets );

			for( const packet_t& packet : packets )
				std::memcpy( bytes + packet.m_view_offset, &packet.m_view, sizeof( packet.m_view ) );

			return true;
		}

		time_the_rest( packets );

		const ticks_t ticks = server_pace( packets );

		// what a packet came with moves along, and stays before the next one.
		std::int32_t limit{ INT32_MAX };
		ticks_t      limits( commands.size( ) );

		for( std::size_t at = commands.size( ); at > 0; --at ) {
			if( commands[ at - 1 ].m_packet >= 0 )
				limit = ticks[ static_cast< std::size_t >( commands[ at - 1 ].m_packet ) ];

			limits[ at - 1 ] = limit;
		}

		std::int32_t moved{ };
		std::int32_t last{ 1 };

		for( std::size_t at = 0; at < commands.size( ); ++at ) {
			const timed_frame_t& command = commands[ at ];
			std::int32_t         tick    = command.m_tick + moved;

			if( command.m_packet >= 0 ) {
				tick  = ticks[ static_cast< std::size_t >( command.m_packet ) ];
				moved = tick - command.m_tick;
			}

			last = std::max( last, std::min( tick, limits[ at ] ) );
			std::memcpy( bytes + command.m_offset + 1, &last, sizeof( last ) );
		}

		return true;
	}

	std::string even_demo( const std::string& path, const std::string& folder ) {
		static bool second{ };
		std::string bytes;

		if( !read_file( path, bytes ) ||
		    !even_playback( reinterpret_cast< std::uint8_t* >( bytes.data( ) ), bytes.size( ) ) )
			return path;

		second = !second;

		const std::string copy = folder + ( second ? "/playing_2.dem" : "/playing_1.dem" );

		return write_file( copy, bytes ) ? copy : path;
	}
}
