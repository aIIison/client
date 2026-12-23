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
#include <limits>
#include <memory>
#include <unordered_map>

namespace p2sr::demos {
	namespace {
		// m_fFlags' crouched bit (const.h).
		constexpr std::int64_t flag_ducking{ 1 << 1 };
		// a view's origin and angles in a command info.
		constexpr std::size_t info_origin{ 4 };
		constexpr std::size_t info_angles{ 16 };

		// a coop player's entity: the host's (blue) is 1, the guest's (orange) 2.
		std::int32_t robot_entity( robot_t robot ) noexcept {
			return robot == robot_t::blue ? 1 : ( robot == robot_t::orange ? 2 : 0 );
		}

		// what the server sent about one player, as the packets left it.
		struct player_t {
			entity_origin_t m_origin{ };
			float           m_height{ };    // m_vecOrigin[2]: a player's origin is sent as xy and its height apart
			bool            m_split_xy{ };  // its origin came as xy only
			float           m_pitch{ };
			float           m_yaw{ };
			std::int64_t    m_flags{ };
			bool            m_ducked{ };
			bool            m_in_view{ };
			std::int32_t    m_ground{ -1 };  // m_hGroundEntity's index; -1 for none
			std::int32_t    m_funnel{ -1 };  // m_hTractorBeam's index; -1 for none
			std::int64_t    m_portalled{ };  // m_iEntityPortalledNetworkMessageCount
			bool            m_trip{ };       // it went up in this packet
			bool            m_dead{ true };  // m_lifeState isn't alive; true until it first is
			bool            m_died{ };       // since this packet
		};

		// a view's moment before the packet's tick is known.
		struct view_t {
			vector_t     m_position;
			vector_t     m_angles;
			std::int32_t m_command_tick;  // its player's last command's tick_count; 0 for none
		};

		struct reading_t {
			DemoEntities m_entities;
			player_t     m_players[ 2 ]{ };
			std::int32_t m_server_tick{ -1 };  // this packet's
			bool         m_failed{ };

			std::unordered_map< std::int32_t, std::int32_t > m_parents;  // every entity's moveparent, as an index

			std::vector< demo_usercmd_t > m_commands;
			std::int32_t                  m_command_ticks[ 2 ]{ };  // each slot's newest command's
			std::vector< view_t >         m_views[ 2 ];
			std::vector< std::int32_t >   m_view_ticks;                 // each packet's server tick, -1 without one
			std::int32_t                  m_seen_until[ 2 ]{ -1, -1 };  // the last tick each player was in view on
			bool                          m_seen[ 2 ]{ };
		};

		player_t* player_of( reading_t& reading, std::int32_t entity ) noexcept {
			return entity == 1 || entity == 2 ? &reading.m_players[ entity - 1 ] : nullptr;
		}

		void on_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
			auto&     reading = *static_cast< reading_t* >( context );
			player_t* player  = player_of( reading, entity );

			if( prop.m_name == "moveparent" )
				reading.m_parents[ entity ] = handle_index( value );

			if( !player )
				return;

			const char* class_name = reading.m_entities.entity_class( entity );

			if( !class_name || std::strcmp( class_name, "CPortal_Player" ) != 0 )
				return;

			// back in view: the server sends what changed since the client
			// last had it, so its class's baseline would be stale.
			player->m_in_view = true;

			vector_t known{ };

			if( reading.m_entities.from_baseline( ) && player->m_origin.position( known ) )
				return;

			const char* name = prop.m_name.c_str( );

			if( std::strcmp( name, "m_vecOrigin[2]" ) == 0 ) {
				player->m_height = value.m_float;
				return;
			}

			if( player->m_origin.take( prop, value ) ) {
				if( std::strcmp( name, "m_vecOrigin" ) == 0 )
					player->m_split_xy = prop.m_type == prop_vector_xy;

				return;
			}

			if( std::strcmp( name, "m_angEyeAngles[0]" ) == 0 )
				player->m_pitch = value.m_float;
			else if( std::strcmp( name, "m_angEyeAngles[1]" ) == 0 )
				player->m_yaw = value.m_float;
			else if( std::strcmp( name, "m_fFlags" ) == 0 )
				player->m_flags = value.m_integer;
			else if( std::strcmp( name, "m_bDucked" ) == 0 )
				player->m_ducked = value.m_integer != 0;
			else if( std::strcmp( name, "m_hGroundEntity" ) == 0 )
				player->m_ground = handle_index( value );
			else if( std::strcmp( name, "m_hTractorBeam" ) == 0 )
				player->m_funnel = handle_index( value );
			else if( std::strcmp( name, "m_iEntityPortalledNetworkMessageCount" ) == 0 ) {
				player->m_trip      = player->m_trip || value.m_integer > player->m_portalled;
				player->m_portalled = value.m_integer;
			} else if( std::strcmp( name, "m_lifeState" ) == 0 ) {
				player->m_died = player->m_died || ( value.m_integer != 0 && !player->m_dead );
				player->m_dead = value.m_integer != 0;
			}
		}

		void on_leave( void* context, std::int32_t entity, bool deleted ) {
			auto& reading = *static_cast< reading_t* >( context );

			if( player_t* player = player_of( reading, entity ) ) {
				player->m_in_view = false;

				if( deleted )
					*player = { };
			}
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

		// a moment after the last of moments, or in its place when on the same tick.
		void add_moment( std::vector< track_moment_t >& moments, const track_moment_t& moment ) {
			if( !moments.empty( ) && moment.m_tick <= moments.back( ).m_tick ) {
				if( moment.m_tick == moments.back( ).m_tick )
					moments.back( ) = moment;

				return;
			}

			moments.push_back( moment );
		}

		// what an entity hangs on, up to the last, each once.
		void add_parents( const std::unordered_map< std::int32_t, std::int32_t >& parents, std::int32_t entity,
		                  std::vector< track_parent_t >& out ) {
			for( auto found = parents.find( entity ); entity > 0 && found != parents.end( ) && found->second > 0;
			     found      = parents.find( entity ) ) {
				if( std::any_of( out.begin( ), out.end( ),
				                 [ entity ]( const track_parent_t& one ) { return one.m_entity == entity; } ) )
					return;

				out.push_back( { entity, found->second } );
				entity = found->second;
			}
		}

		// both robots' moments, gaps and commands from one walk of the demo.
		struct both_t {
			robot_track_t m_tracks[ 2 ];  // blue, orange
			recording_t   m_recording;
		};

		void read_command( reading_t& reading, const frame_t& frame ) {
			demo_usercmd_t command{ frame.m_tick, frame.m_slot, {} };
			decode_usercmd( frame.m_body, frame.m_body_size, command.m_command );

			if( frame.m_slot < 2 && command.m_command.m_tick > 0 )
				reading.m_command_ticks[ frame.m_slot ] = command.m_command.m_tick;

			if( frame.m_tick >= 0 )
				reading.m_commands.push_back( command );
		}

		void read_views( reading_t& reading, const frame_t& frame ) {
			for( std::size_t slot = 0; slot < command_infos; ++slot ) {
				const std::uint8_t* info = frame.m_info + slot * command_info_bytes;
				view_t              view{ };

				std::memcpy( &view.m_position, info + info_origin, sizeof( view.m_position ) );
				std::memcpy( &view.m_angles, info + info_angles, sizeof( view.m_angles ) );
				view.m_command_tick = reading.m_command_ticks[ slot ];
				reading.m_views[ slot ].push_back( view );
			}

			reading.m_view_ticks.push_back( reading.m_server_tick );
		}

		// a player as the packet's server tick left it, when it is in view.
		void add_player( reading_t& reading, std::size_t index, robot_track_t& track ) {
			const std::int32_t tick   = reading.m_server_tick;
			player_t&          player = reading.m_players[ index ];
			vector_t           position{ };

			if( !player.m_in_view || !player.m_origin.position( position ) )
				return;

			if( player.m_split_xy )
				position.m_z = player.m_height;

			if( !track.m_gaps.empty( ) && track.m_gaps.back( ).m_to < 0 )
				track.m_gaps.back( ).m_to = tick;

			add_moment( track.m_moments, { tick,
			                               position,
			                               { player.m_pitch, player.m_yaw, 0.0f },
			                               player.m_ducked || ( player.m_flags & flag_ducking ) != 0 } );

			const char*        under  = reading.m_entities.entity_class( player.m_ground );
			const std::int32_t ground = under && std::strcmp( under, "CPSCollisionEntity" ) == 0 ? 0 : player.m_ground;

			if( track.m_grounds.empty( ) || track.m_grounds.back( ).m_entity != ground )
				track.m_grounds.push_back( { tick, ground } );

			add_parents( reading.m_parents, ground, track.m_parents );

			if( track.m_funnels.empty( ) ? player.m_funnel >= 0 : track.m_funnels.back( ).m_entity != player.m_funnel )
				track.m_funnels.push_back( { tick, player.m_funnel } );

			if( player.m_trip )
				track.m_trips.push_back( tick );

			player.m_trip = false;

			if( player.m_died )
				track.m_deaths.push_back( tick );

			player.m_died                 = false;
			reading.m_seen[ index ]       = true;
			reading.m_seen_until[ index ] = tick;
		}

		void read_packet( reading_t& reading, const frame_t& frame, both_t& both ) {
			reading.m_server_tick = -1;

			if( !walk_messages( frame.m_body, frame.m_body_size, &on_message, &reading ) ) {
				reading.m_failed = true;
				return;
			}

			if( frame.m_command != command_packet || frame.m_tick < 0 )
				return;

			read_views( reading, frame );

			if( reading.m_server_tick < 0 )
				return;

			for( std::size_t index = 0; index < 2; ++index )
				add_player( reading, index, both.m_tracks[ index ] );

			// one that left the view since: a gap from its last tick.
			for( std::size_t index = 0; index < 2; ++index ) {
				robot_track_t& track = both.m_tracks[ index ];

				if( reading.m_seen[ index ] && !reading.m_players[ index ].m_in_view &&
				    ( track.m_gaps.empty( ) || track.m_gaps.back( ).m_to >= 0 ) )
					track.m_gaps.push_back( { reading.m_seen_until[ index ], -1 } );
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

		// a robot's track from the views of a player slot instead of its entity.
		void take_view( const reading_t& reading, std::size_t slot, track_source_t source, robot_track_t& track ) {
			track.m_source = source;
			track.m_moments.clear( );
			track.m_gaps.clear( );

			for( std::size_t at = 0; at < reading.m_views[ slot ].size( ); ++at ) {
				const view_t& view = reading.m_views[ slot ][ at ];
				// before its first command, the packet's server tick.
				const std::int32_t tick = view.m_command_tick > 0 ? view.m_command_tick + 1
				                                                  : reading.m_view_ticks[ at ];

				if( tick < 0 )
					continue;

				add_moment( track.m_moments, { tick, view.m_position, view.m_angles, false } );
			}

			for( const demo_usercmd_t& command : reading.m_commands ) {
				if( command.m_slot == slot )
					track.m_commands.push_back( command );
			}
		}

		// a view's crouch: its entity's last before each moment.
		void take_crouch( const std::vector< track_moment_t >& entity_moments, robot_track_t& track ) {
			for( track_moment_t& moment : track.m_moments ) {
				const auto after = std::upper_bound(
				    entity_moments.begin( ), entity_moments.end( ), moment.m_tick,
				    []( std::int32_t wanted, const track_moment_t& one ) { return wanted < one.m_tick; } );

				if( after != entity_moments.begin( ) )
					moment.m_ducked = std::prev( after )->m_ducked;
			}
		}

		bool read_both( const std::uint8_t* bytes, std::size_t size, both_t& both ) {
			demo_header_t header{ };

			if( !parse_header( bytes, size, header ) )
				return false;

			auto reading = std::make_unique< reading_t >( );
			reading->m_entities.follow( every_entity, &on_prop, reading.get( ) );
			reading->m_entities.on_leave( &on_leave );

			const bool walked = walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
				return read_frame( *reading, frame, both );
			} );

			// who recorded it, and whether the second slot played too.
			both.m_recording = recording_robot( bytes, size );

			const recording_t recording = both.m_recording;

			// the entity moments of each robot, kept for the crouch of its view.
			const std::vector< track_moment_t > entity_moments[ 2 ]{ both.m_tracks[ 0 ].m_moments,
			                                                         both.m_tracks[ 1 ].m_moments };

			both.m_tracks[ 0 ].m_robot = robot_t::blue;
			both.m_tracks[ 1 ].m_robot = robot_t::orange;

			// the views' tracks: the recording player's own, and the second
			// player's in a split-screen demo.
			if( recording.m_robot != robot_t::none ) {
				const std::size_t own = recording.m_robot == robot_t::blue ? 0 : 1;
				take_view( *reading, 0, track_source_t::own, both.m_tracks[ own ] );

				if( recording.m_split_screen )
					take_view( *reading, 1, track_source_t::split_screen, both.m_tracks[ 1 - own ] );
			}

			for( std::size_t index = 0; index < 2; ++index ) {
				robot_track_t& track = both.m_tracks[ index ];

				if( track.m_source == track_source_t::none && !track.m_moments.empty( ) )
					track.m_source = track_source_t::entities;

				if( track.m_source != track_source_t::entities && !entity_moments[ index ].empty( ) )
					take_crouch( entity_moments[ index ], track );
			}

			return walked && !reading->m_failed;
		}

		float apart( const vector_t& one, const vector_t& other ) noexcept {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}

		// where a track had the robot at a tick: its last moment by then,
		// unless it was out of view; false then or before its first.
		bool position_at( const robot_track_t& track, std::int32_t tick, vector_t& position ) noexcept {
			const auto after = std::upper_bound(
			    track.m_moments.begin( ), track.m_moments.end( ), tick,
			    []( std::int32_t wanted, const track_moment_t& one ) { return wanted < one.m_tick; } );

			if( after == track.m_moments.begin( ) )
				return false;

			for( const track_gap_t& gap : track.m_gaps ) {
				if( gap.m_from < tick && ( gap.m_to < 0 || gap.m_to > tick ) )
					return false;
			}

			position = std::prev( after )->m_position;

			return true;
		}
	}

	namespace {
		std::int32_t entity_at( const std::vector< track_ground_t >& changes, std::int32_t tick ) noexcept {
			const auto after = std::upper_bound(
			    changes.begin( ), changes.end( ), tick,
			    []( std::int32_t wanted, const track_ground_t& one ) { return wanted < one.m_tick; } );
			return after == changes.begin( ) ? -1 : std::prev( after )->m_entity;
		}

		// what a track stood on from a tick until another, after what out has.
		void add_grounds( const robot_track_t& of, std::int32_t from, std::int32_t until,
		                  std::vector< track_ground_t >& out ) {
			if( const std::int32_t ground = entity_at( of.m_grounds, from ); from > of.m_grounds.front( ).m_tick )
				out.push_back( { from, ground } );

			for( const track_ground_t& one : of.m_grounds ) {
				if( one.m_tick >= from && one.m_tick < until && ( out.empty( ) || one.m_tick > out.back( ).m_tick ) )
					out.push_back( one );
			}
		}

		struct server_info_t {
			std::uint32_t m_slot{ };
			std::uint32_t m_players{ };
		};

		bool on_server_info( void* context, const net_message_t& message ) {
			if( message.m_type == net_server_info ) {
				auto& found     = *static_cast< server_info_t* >( context );
				found.m_slot    = message.m_slot;
				found.m_players = message.m_players;
			}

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

	std::int32_t ground_at( const robot_track_t& track, std::int32_t tick ) noexcept {
		return entity_at( track.m_grounds, tick );
	}

	bool hangs_on( const robot_track_t& track, std::int32_t entity, std::int32_t other ) noexcept {
		// each entity has one parent in the list at most, and no parent is its own child.
		for( std::size_t depth = 0; entity != other && depth <= track.m_parents.size( ); ++depth ) {
			const auto found =
			    std::find_if( track.m_parents.begin( ), track.m_parents.end( ),
			                  [ entity ]( const track_parent_t& one ) { return one.m_entity == entity; } );

			if( found == track.m_parents.end( ) )
				return false;

			entity = found->m_parent;
		}

		return entity == other;
	}

	std::int32_t funnel_at( const robot_track_t& track, std::int32_t tick ) noexcept {
		return entity_at( track.m_funnels, tick );
	}

	void take_grounds( robot_track_t& track, const robot_track_t& host ) {
		if( host.m_grounds.empty( ) || host.m_moments.empty( ) )
			return;

		std::vector< track_ground_t > out;
		std::vector< track_gap_t >    unseen = host.m_gaps;

		if( unseen.empty( ) || unseen.back( ).m_to >= 0 )
			unseen.push_back( { host.m_moments.back( ).m_tick, -1 } );

		std::int32_t from = std::numeric_limits< std::int32_t >::min( );

		for( const track_gap_t& gap : unseen ) {
			const std::int32_t unseen_from = gap.m_from + 1;
			add_grounds( host, from, unseen_from, out );

			if( !track.m_grounds.empty( ) )
				add_grounds( track, unseen_from, gap.m_to < 0 ? std::numeric_limits< std::int32_t >::max( ) : gap.m_to,
				             out );

			from = gap.m_to;
		}

		track.m_grounds = std::move( out );
		track.m_parents.insert( track.m_parents.end( ), host.m_parents.begin( ), host.m_parents.end( ) );
	}

	void continue_track( robot_track_t& track, const robot_track_t& seen ) {
		const std::int32_t end   = track.m_moments.empty( ) ? std::numeric_limits< std::int32_t >::min( )
		                                                    : track.m_moments.back( ).m_tick;
		const auto         after = [ end ]( const auto& one ) { return one.m_tick > end; };
		const auto         add   = [ & ]( auto& to, const auto& from ) {
            std::copy_if( from.begin( ), from.end( ), std::back_inserter( to ), after );
		};

		add( track.m_moments, seen.m_moments );
		add( track.m_portals, seen.m_portals );
		add( track.m_presses, seen.m_presses );
		add( track.m_grounds, seen.m_grounds );
		track.m_parents.insert( track.m_parents.end( ), seen.m_parents.begin( ), seen.m_parents.end( ) );
		add( track.m_funnels, seen.m_funnels );

		const auto later = [ end ]( std::int32_t tick ) { return tick > end; };
		std::copy_if( seen.m_trips.begin( ), seen.m_trips.end( ), std::back_inserter( track.m_trips ), later );
		std::copy_if( seen.m_deaths.begin( ), seen.m_deaths.end( ), std::back_inserter( track.m_deaths ), later );

		for( const track_gap_t& gap : seen.m_gaps ) {
			if( gap.m_to < 0 || gap.m_to > end )
				track.m_gaps.push_back( { std::max( gap.m_from, end ), gap.m_to } );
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

		auto       both = std::make_unique< both_t >( );
		const bool read = read_both( bytes, size, *both );

		if( both->m_recording.m_robot == robot_t::none )
			return false;

		const std::size_t index = robot == robot_t::blue ? 0 : 1;
		track                   = std::move( both->m_tracks[ index ] );

		const robot_track_t& other = both->m_tracks[ 1 - index ];

		// its portals: those it fired going up and down.
		const std::int32_t           entity = robot_entity( robot );
		std::vector< gate_change_t > changes;

		read_gate_changes( bytes, size, 0, changes );

		for( const gate_change_t& change : changes ) {
			if( change.m_kind == gate_kind_t::portal && change.m_prop == gate_prop_t::activated &&
			    change.m_owner == entity )
				track.m_portals.push_back(
				    { change.m_tick, change.m_portal, change.m_value != 0, change.m_position, change.m_angles } );
		}

		// its buttons: each that went down while it was the nearer robot,
		// and the same one coming back up.
		std::vector< press_change_t > presses;
		read_presses( bytes, size, presses );

		std::vector< std::int32_t > held;  // the entities of those it pressed and that are still down

		for( const press_change_t& press : presses ) {
			const auto down_by_it = std::find( held.begin( ), held.end( ), press.m_entity );

			if( !press.m_down ) {
				if( down_by_it != held.end( ) ) {
					held.erase( down_by_it );
					track.m_presses.push_back( press );
				}

				continue;
			}

			vector_t   mine{ }, theirs{ };
			const bool known_mine   = position_at( track, press.m_tick, mine );
			const bool known_theirs = position_at( other, press.m_tick, theirs );
			const bool by_it        = known_mine && ( !known_theirs ||
                                               apart( mine, press.m_position ) <= apart( theirs, press.m_position ) );

			if( by_it ) {
				if( down_by_it == held.end( ) )
					held.push_back( press.m_entity );

				track.m_presses.push_back( press );
			}
		}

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
