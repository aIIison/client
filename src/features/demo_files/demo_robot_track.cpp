#include "demo_robot_track.h"

#include "demo_entities.h"
#include "demo_gates.h"
#include "demo_messages.h"
#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <unordered_map>

// one robot's track, read from a coop demo: its own view when it recorded the demo, else what the server sent of it.
namespace p2sr::demos {
	namespace {
		// m_fFlags' crouched bit (const.h).
		constexpr std::int64_t flag_ducking{ 1 << 1 };
		// a view's origin and angles in a command info.
		constexpr std::size_t info_origin{ 4 };
		constexpr std::size_t info_angles{ 16 };

		// what the server sent about one player, as the packets left it.
		struct player_t {
			// where it is: a player's origin is sent as xy, and its height apart (m_vecOrigin[2]).
			entity_origin_t m_origin{ };
			float           m_height{ };
			bool            m_split_xy{ };
			bool            m_in_view{ };

			// how it stands and looks.
			float        m_pitch{ };
			float        m_yaw{ };
			std::int64_t m_flags{ };
			bool         m_ducked{ };

			// the index of its m_hGroundEntity, and of its m_hTractorBeam; -1 for none.
			std::int32_t m_ground{ -1 };
			std::int32_t m_funnel{ -1 };

			// its m_iEntityPortalledNetworkMessageCount, and whether that went up since the last packet.
			std::int64_t m_portalled{ };
			bool         m_trip{ };

			// its m_lifeState isn't alive (true until it first is), and whether it died since the last packet.
			bool m_dead{ true };
			bool m_died{ };
		};

		// a view's moment before the packet's tick is known.
		struct view_t {
			vector_t     m_position;
			vector_t     m_angles;
			std::int32_t m_command_tick;  // its player's last command's tick_count; 0 for none
		};

		struct reading_t {
			DemoEntities m_entities;
			std::int32_t m_server_tick{ -1 };  // this packet's
			bool         m_failed{ };

			// every entity's moveparent, as an index.
			std::unordered_map< std::int32_t, std::int32_t > m_parents;

			// both players (blue, orange), whether each was seen, and the last tick it was in view on.
			player_t     m_players[ 2 ]{ };
			bool         m_seen[ 2 ]{ };
			std::int32_t m_seen_until[ 2 ]{ -1, -1 };

			// the commands, and the tick of each slot's newest.
			std::vector< demo_usercmd_t > m_commands;
			std::int32_t                  m_command_ticks[ 2 ]{ };

			// each slot's view in each packet, and those packets' server ticks (-1 without one).
			std::vector< view_t >       m_views[ 2 ];
			std::vector< std::int32_t > m_view_ticks;
		};

		// both robots' moments, gaps and commands from one walk of the demo.
		struct both_t {
			robot_track_t m_tracks[ 2 ];  // blue, orange
			recording_t   m_recording;
		};

		// a coop player's entity: the host's (blue) is 1, the guest's (orange) 2.
		std::int32_t robot_entity( robot_t robot ) noexcept {
			if( robot == robot_t::blue )
				return 1;

			return robot == robot_t::orange ? 2 : 0;
		}

		player_t* player_of( reading_t& reading, std::int32_t entity ) noexcept {
			return entity == 1 || entity == 2 ? &reading.m_players[ entity - 1 ] : nullptr;
		}

		// -- what the packets send --

		// a part of a player's origin; false for any other prop.
		bool take_origin( player_t& player, const send_prop_t& prop, const prop_value_t& value ) noexcept {
			if( prop.m_name == "m_vecOrigin[2]" ) {
				player.m_height = value.m_float;
				return true;
			}

			if( !player.m_origin.take( prop, value ) )
				return false;

			if( prop.m_name == "m_vecOrigin" )
				player.m_split_xy = prop.m_type == prop_vector_xy;

			return true;
		}

		void take_state( player_t& player, const char* name, const prop_value_t& value ) noexcept {
			if( std::strcmp( name, "m_angEyeAngles[0]" ) == 0 )
				player.m_pitch = value.m_float;
			else if( std::strcmp( name, "m_angEyeAngles[1]" ) == 0 )
				player.m_yaw = value.m_float;
			else if( std::strcmp( name, "m_fFlags" ) == 0 )
				player.m_flags = value.m_integer;
			else if( std::strcmp( name, "m_bDucked" ) == 0 )
				player.m_ducked = value.m_integer != 0;
			else if( std::strcmp( name, "m_hGroundEntity" ) == 0 )
				player.m_ground = handle_index( value );
			else if( std::strcmp( name, "m_hTractorBeam" ) == 0 )
				player.m_funnel = handle_index( value );
			else if( std::strcmp( name, "m_iEntityPortalledNetworkMessageCount" ) == 0 ) {
				player.m_trip      = player.m_trip || value.m_integer > player.m_portalled;
				player.m_portalled = value.m_integer;
			} else if( std::strcmp( name, "m_lifeState" ) == 0 ) {
				player.m_died = player.m_died || ( value.m_integer != 0 && !player.m_dead );
				player.m_dead = value.m_integer != 0;
			}
		}

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&     reading = *static_cast< reading_t* >( context );
			player_t* player  = player_of( reading, entity );

			if( prop.m_name == "moveparent" )
				reading.m_parents[ entity ] = handle_index( value );

			// is it one of the players?
			if( !player )
				return;

			const char* class_name = reading.m_entities.entity_class( entity );

			if( !class_name || std::strcmp( class_name, "CPortal_Player" ) != 0 )
				return;

			player->m_in_view = true;

			// back in view: the server sends what changed since the client
			// last had it, so its class's baseline would be stale.
			vector_t known{ };

			if( reading.m_entities.from_baseline( ) && player->m_origin.position( known ) )
				return;

			if( !take_origin( *player, prop, value ) )
				take_state( *player, prop.m_name.c_str( ), value );
		}

		void on_leave( void* context, std::int32_t entity, bool deleted ) {
			auto&     reading = *static_cast< reading_t* >( context );
			player_t* player  = player_of( reading, entity );

			if( !player )
				return;

			player->m_in_view = false;

			if( deleted )
				*player = { };
		}

		bool on_message( void* context, const net_message_t& message ) {
			auto& reading = *static_cast< reading_t* >( context );

			switch( message.m_type ) {
			case net_tick:
				reading.m_server_tick = static_cast< std::int32_t >( message.m_tick );
				break;

			case net_create_string_table:
			case net_update_string_table:
				reading.m_entities.take_string_table( message );
				break;

			case net_packet_entities:
				if( reading.m_entities.has_tables( ) && !reading.m_entities.read_entities( message ) ) {
					reading.m_failed = true;
					return false;
				}

				break;

			default:
				break;
			}

			return true;
		}

		// -- the robots after a packet --

		// a moment after the last of moments, or in its place when on the same tick.
		void add_moment( std::vector< track_moment_t >& moments, const track_moment_t& moment ) {
			if( moments.empty( ) || moment.m_tick > moments.back( ).m_tick )
				moments.push_back( moment );
			else if( moment.m_tick == moments.back( ).m_tick )
				moments.back( ) = moment;
		}

		// what an entity hangs on, up to the last, each once.
		void add_parents( const std::unordered_map< std::int32_t, std::int32_t >& parents, std::int32_t entity,
		                  std::vector< track_parent_t >& out ) {
			while( entity > 0 ) {
				const auto found = parents.find( entity );

				if( found == parents.end( ) || found->second <= 0 )
					return;

				// is it in the list, and what it hangs on with it?
				if( std::any_of( out.begin( ), out.end( ),
				                 [ entity ]( const track_parent_t& one ) { return one.m_entity == entity; } ) )
					return;

				out.push_back( { entity, found->second } );
				entity = found->second;
			}
		}

		// a player as the packet's server tick left it, at a position.
		track_moment_t moment_of( const player_t& player, std::int32_t tick, const vector_t& position ) noexcept {
			track_moment_t moment{ };
			moment.m_tick     = tick;
			moment.m_position = position;
			moment.m_angles   = { player.m_pitch, player.m_yaw, 0.0f };
			moment.m_ducked   = player.m_ducked || ( player.m_flags & flag_ducking ) != 0;

			// a player's height is sent apart.
			if( player.m_split_xy )
				moment.m_position.m_z = player.m_height;

			return moment;
		}

		// what a player stands on: a portal's own copy of the world round it is the world.
		std::int32_t ground_of( const reading_t& reading, const player_t& player ) noexcept {
			const char* under = reading.m_entities.entity_class( player.m_ground );
			const bool  copy  = under && std::strcmp( under, "CPSCollisionEntity" ) == 0;

			return copy ? 0 : player.m_ground;
		}

		// a player's track goes on with what the packet left, when it is in view.
		void add_player( reading_t& reading, std::size_t index, robot_track_t& track ) {
			const std::int32_t tick   = reading.m_server_tick;
			player_t&          player = reading.m_players[ index ];
			vector_t           position{ };

			if( !player.m_in_view || !player.m_origin.position( position ) )
				return;

			// a gap ends where it is seen again.
			if( !track.m_gaps.empty( ) && track.m_gaps.back( ).m_to < 0 )
				track.m_gaps.back( ).m_to = tick;

			add_moment( track.m_moments, moment_of( player, tick, position ) );

			// what it stands on, when that changed, and what that hangs on.
			const std::int32_t ground = ground_of( reading, player );

			if( track.m_grounds.empty( ) || track.m_grounds.back( ).m_entity != ground )
				track.m_grounds.push_back( { tick, ground } );

			add_parents( reading.m_parents, ground, track.m_parents );

			// the funnel it rides, when that changed.
			const std::int32_t rode = track.m_funnels.empty( ) ? -1 : track.m_funnels.back( ).m_entity;

			if( player.m_funnel != rode )
				track.m_funnels.push_back( { tick, player.m_funnel } );

			// did it go through a portal, or die?
			if( player.m_trip )
				track.m_trips.push_back( tick );

			if( player.m_died )
				track.m_deaths.push_back( tick );

			player.m_trip = false;
			player.m_died = false;

			reading.m_seen[ index ]       = true;
			reading.m_seen_until[ index ] = tick;
		}

		// one that left the view since: a gap from its last tick.
		void add_gap( const reading_t& reading, std::size_t index, robot_track_t& track ) {
			if( !reading.m_seen[ index ] || reading.m_players[ index ].m_in_view )
				return;

			const bool in_gap = !track.m_gaps.empty( ) && track.m_gaps.back( ).m_to < 0;

			if( !in_gap )
				track.m_gaps.push_back( { reading.m_seen_until[ index ], -1 } );
		}

		// -- the demo's frames --

		void read_command( reading_t& reading, const frame_t& frame ) {
			demo_usercmd_t command{ };
			command.m_tick = frame.m_tick;
			command.m_slot = frame.m_slot;
			decode_usercmd( frame.m_body, frame.m_body_size, command.m_command );

			// the slot's views from now on are on its tick.
			if( frame.m_slot < 2 && command.m_command.m_tick > 0 )
				reading.m_command_ticks[ frame.m_slot ] = command.m_command.m_tick;

			if( frame.m_tick >= 0 )
				reading.m_commands.push_back( command );
		}

		// both slots' views in a packet.
		void read_views( reading_t& reading, const frame_t& frame ) {
			for( std::size_t slot = 0; slot < command_infos; ++slot ) {
				const std::uint8_t* info = frame.m_info + slot * command_info_bytes;

				view_t view{ };
				std::memcpy( &view.m_position, info + info_origin, sizeof( view.m_position ) );
				std::memcpy( &view.m_angles, info + info_angles, sizeof( view.m_angles ) );
				view.m_command_tick = reading.m_command_ticks[ slot ];

				reading.m_views[ slot ].push_back( view );
			}

			reading.m_view_ticks.push_back( reading.m_server_tick );
		}

		void read_packet( reading_t& reading, const frame_t& frame, both_t& both ) {
			// what the packet says about the entities.
			reading.m_server_tick = -1;

			if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) ) {
				reading.m_failed = true;
				return;
			}

			// a sign-on has no moment of the run.
			if( frame.m_command != command_packet || frame.m_tick < 0 )
				return;

			read_views( reading, frame );

			if( reading.m_server_tick < 0 )
				return;

			// where that leaves both robots.
			for( std::size_t index = 0; index < 2; ++index ) {
				add_player( reading, index, both.m_tracks[ index ] );
				add_gap( reading, index, both.m_tracks[ index ] );
			}
		}

		bool read_frame( reading_t& reading, const frame_t& frame, both_t& both ) {
			switch( frame.m_command ) {
			case command_user_command:
				read_command( reading, frame );
				break;

			case command_signon:
			case command_packet:
				read_packet( reading, frame, both );
				break;

			default:
				reading.m_failed = !reading.m_entities.read_table_frame( frame );
				break;
			}

			return !reading.m_failed;
		}

		// -- both tracks --

		// a robot's track from the views of a player slot instead of its entity.
		void take_view( const reading_t& reading, std::size_t slot, track_source_t source, robot_track_t& track ) {
			track.m_source = source;
			track.m_moments.clear( );
			track.m_gaps.clear( );

			// each view on the tick after its player's last command.
			const std::vector< view_t >& views = reading.m_views[ slot ];

			for( std::size_t at = 0; at < views.size( ); ++at ) {
				const view_t& view = views[ at ];

				// before its first command, the packet's server tick.
				const bool         commanded = view.m_command_tick > 0;
				const std::int32_t tick      = commanded ? view.m_command_tick + 1 : reading.m_view_ticks[ at ];

				if( tick < 0 )
					continue;

				track_moment_t moment{ };
				moment.m_tick     = tick;
				moment.m_position = view.m_position;
				moment.m_angles   = view.m_angles;
				add_moment( track.m_moments, moment );
			}

			// and the slot's commands.
			for( const demo_usercmd_t& command : reading.m_commands ) {
				if( command.m_slot == slot )
					track.m_commands.push_back( command );
			}
		}

		// the first moment after a tick.
		auto moment_after( const std::vector< track_moment_t >& moments, std::int32_t tick ) noexcept {
			return std::upper_bound(
			    moments.begin( ), moments.end( ), tick,
			    []( std::int32_t wanted, const track_moment_t& one ) { return wanted < one.m_tick; } );
		}

		// a view's crouch: its entity's last before each moment.
		void take_crouch( const std::vector< track_moment_t >& entity_moments, robot_track_t& track ) {
			for( track_moment_t& moment : track.m_moments ) {
				const auto after = moment_after( entity_moments, moment.m_tick );

				if( after != entity_moments.begin( ) )
					moment.m_ducked = std::prev( after )->m_ducked;
			}
		}

		// the views' tracks: the recording player's own, and the second player's in a split-screen demo.
		void take_views( const reading_t& reading, both_t& both ) {
			const recording_t recording = both.m_recording;

			if( recording.m_robot == robot_t::none )
				return;

			const std::size_t own = recording.m_robot == robot_t::blue ? 0 : 1;
			take_view( reading, 0, track_source_t::own, both.m_tracks[ own ] );

			if( recording.m_split_screen )
				take_view( reading, 1, track_source_t::split_screen, both.m_tracks[ 1 - own ] );
		}

		bool read_both( const std::uint8_t* bytes, std::size_t size, both_t& both ) {
			demo_header_t header{ };

			if( !parse_header( bytes, size, header ) )
				return false;

			// what the server sent about both robots.
			auto reading = std::make_unique< reading_t >( );
			reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
			reading->m_entities.on_leave( &on_leave );

			const bool walked = walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
				return read_frame( *reading, frame, both );
			} );

			robot_track_t& blue   = both.m_tracks[ 0 ];
			robot_track_t& orange = both.m_tracks[ 1 ];
			blue.m_robot          = robot_t::blue;
			orange.m_robot        = robot_t::orange;

			// the entity moments of each robot, kept for the crouch of its view.
			const std::vector< track_moment_t > entity_moments[ 2 ]{ blue.m_moments, orange.m_moments };

			// who recorded it, and whether the second slot played too: they have views of their own.
			both.m_recording = recording_robot( bytes, size );
			take_views( *reading, both );

			for( std::size_t index = 0; index < 2; ++index ) {
				robot_track_t& track = both.m_tracks[ index ];

				if( track.m_source == track_source_t::none && !track.m_moments.empty( ) )
					track.m_source = track_source_t::entities;

				if( track.m_source != track_source_t::entities && !entity_moments[ index ].empty( ) )
					take_crouch( entity_moments[ index ], track );
			}

			return walked && !reading->m_failed;
		}

		// -- its portals and buttons --

		float apart( const vector_t& one, const vector_t& other ) noexcept {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}

		// where a track had the robot at a tick: its last moment by then,
		// unless it was out of view; false then or before its first.
		bool position_at( const robot_track_t& track, std::int32_t tick, vector_t& position ) noexcept {
			const auto after = moment_after( track.m_moments, tick );

			if( after == track.m_moments.begin( ) )
				return false;

			for( const track_gap_t& gap : track.m_gaps ) {
				if( gap.m_from < tick && ( gap.m_to < 0 || gap.m_to > tick ) )
					return false;
			}

			position = std::prev( after )->m_position;

			return true;
		}

		// was the track's robot the one nearer to a button as it went down?
		bool pressed_by( const robot_track_t& track, const robot_track_t& other,
		                 const press_change_t& press ) noexcept {
			vector_t mine{ };
			vector_t theirs{ };

			if( !position_at( track, press.m_tick, mine ) )
				return false;

			if( !position_at( other, press.m_tick, theirs ) )
				return true;

			return apart( mine, press.m_position ) <= apart( theirs, press.m_position );
		}

		// the portals the robot fired going up and down.
		void take_portals( const std::uint8_t* bytes, std::size_t size, robot_track_t& track ) {
			std::vector< gate_change_t > changes;
			read_gate_changes( bytes, size, 0, changes );

			const std::int32_t entity = robot_entity( track.m_robot );

			for( const gate_change_t& change : changes ) {
				if( change.m_kind != gate_kind_t::portal || change.m_prop != gate_prop_t::activated )
					continue;

				if( change.m_owner != entity )
					continue;

				track_portal_t portal{ };
				portal.m_tick     = change.m_tick;
				portal.m_portal   = change.m_portal;
				portal.m_placed   = change.m_value != 0;
				portal.m_position = change.m_position;
				portal.m_angles   = change.m_angles;
				track.m_portals.push_back( portal );
			}
		}

		// the buttons that went down while it was the nearer robot, and the same ones coming back up.
		void take_presses( const std::uint8_t* bytes, std::size_t size, const robot_track_t& other,
		                   robot_track_t& track ) {
			std::vector< press_change_t > presses;
			read_presses( bytes, size, presses );

			// the entities of those it pressed and that are still down.
			std::vector< std::int32_t > held;

			for( const press_change_t& press : presses ) {
				const auto down_by_it = std::find( held.begin( ), held.end( ), press.m_entity );
				const bool known      = down_by_it != held.end( );

				// whose press it is: by who is near as it goes down, and by who pressed it as it comes up.
				const bool by_it = press.m_down ? pressed_by( track, other, press ) : known;

				if( !by_it )
					continue;

				if( !press.m_down )
					held.erase( down_by_it );
				else if( !known )
					held.push_back( press.m_entity );

				track.m_presses.push_back( press );
			}
		}

		// -- who recorded it --

		struct server_info_t {
			std::uint32_t m_slot{ };
			std::uint32_t m_players{ };
		};

		bool on_server_info( void* context, const net_message_t& message ) {
			if( message.m_type != net_server_info )
				return true;

			auto& found     = *static_cast< server_info_t* >( context );
			found.m_slot    = message.m_slot;
			found.m_players = message.m_players;

			return true;
		}

		// false once it is known to be a split-screen recording.
		bool read_recording( const frame_t& frame, server_info_t& info, recording_t& recording ) {
			if( frame.m_command == command_signon )
				walk_messages( frame.m_body, frame.m_body_size, &on_server_info, &info );
			else if( frame.m_command == command_user_command && frame.m_slot == 1 )
				recording.m_split_screen = true;

			return !recording.m_split_screen;
		}
	}

	recording_t recording_robot( const std::uint8_t* bytes, std::size_t size ) {
		recording_t   recording{ };
		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return recording;

		server_info_t info;
		walk_frames( bytes, size, header_size, false,
		             [ & ]( const frame_t& frame ) { return read_recording( frame, info, recording ); } );

		// only a game for two has robots.
		if( info.m_players == 2 && info.m_slot < 2 )
			recording.m_robot = info.m_slot == 0 ? robot_t::blue : robot_t::orange;
		else
			recording.m_split_screen = false;

		return recording;
	}

	bool read_robot_track( const std::uint8_t* bytes, std::size_t size, robot_t robot, robot_track_t& track ) {
		track         = { };
		track.m_robot = robot;

		if( robot == robot_t::none )
			return false;

		// both robots' tracks, of which this is one.
		auto       both = std::make_unique< both_t >( );
		const bool read = read_both( bytes, size, *both );

		if( both->m_recording.m_robot == robot_t::none )
			return false;

		const std::size_t index = robot == robot_t::blue ? 0 : 1;
		track                   = std::move( both->m_tracks[ index ] );

		// then what it did.
		take_portals( bytes, size, track );
		take_presses( bytes, size, both->m_tracks[ 1 - index ], track );

		return read && track.m_source != track_source_t::none;
	}

	bool read_robot_track_file( const std::string& path, robot_t robot, robot_track_t& track ) {
		std::string bytes;

		if( !read_file( path, bytes ) ) {
			track = { };
			return false;
		}

		return read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), robot,
		                         track );
	}
}
