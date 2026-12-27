#pragma once

#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "files.h"
#include "test_support.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	using demos::gate_change_t;
	using demos::gate_kind_t;
	using demos::gate_prop_t;
	using demos::gate_t;
	using recorded_partner::body_half;
	using recorded_partner::body_reason_t;
	using recorded_partner::link_kind_t;
	using recorded_partner::link_side_t;
	using recorded_partner::link_t;
	using recorded_partner::partner_signal_t;
	using recorded_partner::read_replay;
	using recorded_partner::Replay;
	using recorded_partner::replay_demo_t;
	using recorded_partner::replay_sources_t;
	using recorded_partner::share_gates;
	using recorded_partner::share_outcomes;
	using recorded_partner::share_timer;
	using recorded_partner::thing_kind_t;
	using recorded_partner::tie_kind_t;
	using recorded_partner::tie_t;
	using recorded_partner::time_presses;

	inline const gate_t* find_gate( const std::vector< gate_t >& gates, const char* name, std::size_t nth = 0 ) {
		for( const gate_t& gate : gates ) {
			if( std::strcmp( gate.m_name, name ) == 0 && nth-- == 0 )
				return &gate;
		}

		return nullptr;
	}

	inline gate_change_t change( std::int32_t tick, std::int32_t entity, const char* name, gate_prop_t prop,
	                             std::int64_t value, std::uint8_t seen, const vector_t& at = { } ) {
		gate_change_t made{ };
		made.m_tick   = tick;
		made.m_entity = entity;
		made.m_kind   = gate_kind_t::door;
		made.m_prop   = prop;
		made.m_value  = value;
		copy_text( made.m_name, name );
		made.m_position = at;
		made.m_seen     = seen;

		return made;
	}

	// the board demos of the Lasers and Laser Crusher world records, from the client's board download (its demo cache,
	// board_<id>.dem) in the folder P2SR_TEST_DEMOS names; skipped without it (CI has no board demos, and none are
	// committed).
	inline bool read_board_demo( const std::string& folder, const char* id, std::string& bytes ) {
		return read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 );
	}

	inline bool replay_of( const std::string& folder, const char* id, const char* other, std::int32_t slot,
	                       replay_demo_t& demo ) {
		std::string bytes, other_bytes;

		if( !read_board_demo( folder, id, bytes ) || !read_board_demo( folder, other, other_bytes ) ||
		    !read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), slot, 0, demo ) )
			return false;

		const auto* other_data = reinterpret_cast< const std::uint8_t* >( other_bytes.data( ) );
		share_timer( other_data, other_bytes.size( ), demo );

		if( !share_gates( other_data, other_bytes.size( ), demo ) ||
		    !share_outcomes( other_data, other_bytes.size( ), demo ) )
			return false;

		demos::robot_track_t partner, hosts;

		if( demo.m_lag > 0 &&
		    demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
		                             demo.m_robot, partner ) &&
		    demos::read_robot_track( other_data, other_bytes.size( ), demo.m_robot, hosts ) )
			demos::take_grounds( partner, hosts );

		time_presses( demo, partner );
		return true;
	}

	// a gate by name and kind.
	inline gate_t named( const char* name, gate_kind_t kind ) {
		gate_t gate{ };
		copy_text( gate.m_name, name );
		gate.m_kind  = kind;
		gate.m_close = -1;

		return gate;
	}

	// a run 100 ticks long from the server's 600: it walks a unit a tick
	// along x, its view's yaw the ticks into the run, crouched from 615.
	inline replay_demo_t walking_run( ) {
		replay_demo_t demo{ };

		for( std::int32_t tick = 600; tick < 700; ++tick ) {
			const float      into = static_cast< float >( tick - 600 );
			demos::usercmd_t command{ };
			command.m_angles  = { 0.0f, into, 0.0f };
			command.m_forward = 1.0f;
			command.m_buttons = tick >= 615 ? sdk::IN_DUCK | sdk::IN_JUMP : 0u;
			demo.m_commands.push_back( { tick, 0, command } );
			demo.m_moments.push_back(
			    { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick } );
		}

		demo.m_run_start = 600;
		demo.m_lag       = 0;

		return demo;
	}

	// a solid box of a game: the world's (0) or an entity's.
	struct solid_t {
		std::int32_t m_entity;
		vector_t     m_mins;
		vector_t     m_maxs;
	};

	// where a box moved from one place to another first meets a solid one; it may slide along its side.
	inline void meet_solid( const solid_t& solid, const vector_t& from, const vector_t& to, const vector_t& mins,
	                        const vector_t& maxs, sweep_t& out ) {
		const float start[ 3 ]{ from.m_x, from.m_y, from.m_z };
		const float end[ 3 ]{ to.m_x, to.m_y, to.m_z };
		const float low[ 3 ]{ solid.m_mins.m_x - maxs.m_x, solid.m_mins.m_y - maxs.m_y, solid.m_mins.m_z - maxs.m_z };
		const float high[ 3 ]{ solid.m_maxs.m_x - mins.m_x, solid.m_maxs.m_y - mins.m_y, solid.m_maxs.m_z - mins.m_z };
		float       in     = -1.0f;
		float       left   = 1.0f;
		bool        inside = true;

		for( int axis = 0; axis < 3; ++axis ) {
			const float move   = end[ axis ] - start[ axis ];
			const bool  within = start[ axis ] > low[ axis ] + 0.01f && start[ axis ] < high[ axis ] - 0.01f;
			inside             = inside && within;

			if( move == 0.0f ) {
				if( !within )
					return;

				continue;
			}

			const float one = ( ( move > 0.0f ? low[ axis ] : high[ axis ] ) - start[ axis ] ) / move;
			const float two = ( ( move > 0.0f ? high[ axis ] : low[ axis ] ) - start[ axis ] ) / move;
			in              = std::max( in, one );
			left            = std::min( left, two );
		}

		const float at = std::max( in, 0.0f );

		if( !inside && ( in < -0.001f || in >= left ) )
			return;

		if( ( out.m_hit || out.m_start_solid ) && out.m_fraction <= at )
			return;

		out = { true, inside, inside ? 0.0f : at, solid.m_entity };
	}

	// a sweep of everything but skip, with a count without the world, in a game of such boxes.
	inline void sweep_solids( const std::vector< solid_t >& solids, const vector_t& from, const vector_t& to,
	                          const vector_t& mins, const vector_t& maxs, std::size_t count, std::int32_t skip,
	                          sweep_t& out ) {
		out = { false, false, 1.0f, -1 };

		for( const solid_t& solid : solids ) {
			if( solid.m_entity != skip && ( solid.m_entity != 0 || count == 0 ) )
				meet_solid( solid, from, to, mins, maxs, out );
		}
	}

	// a sweep of the world and everything but the listed ones, or of the listed ones only.
	inline void sweep_listed( const std::vector< solid_t >& solids, const vector_t& from, const vector_t& to,
	                          const vector_t& mins, const vector_t& maxs, const std::int32_t* listed,
	                          std::size_t count, bool only, sweep_t& out ) {
		out = { false, false, 1.0f, -1 };

		for( const solid_t& solid : solids ) {
			const bool in_list = std::find( listed, listed + count, solid.m_entity ) != listed + count;

			if( in_list == only )
				meet_solid( solid, from, to, mins, maxs, out );
		}
	}

	struct hold_rig_t {
		struct field_t {
			std::int32_t m_entity;
			const char*  m_name;
			std::int64_t m_value;
		};

		Replay                     m_replay;
		command_source_fn_t        m_source{ };
		void*                      m_source_context{ };
		std::vector< std::string > m_signals;
		bool                       m_moved{ };     // the last move was a teleport
		vector_t                   m_moved_to{ };  // where the last move (a teleport or a placement) put it
		vector_t                   m_velocity{ };  // and with what velocity
		std::uint32_t              m_placements{ };

		// the game's entities by index (no class: none), the data map fields
		// some have, one field's value for any of them (m_field null: none),
		// and the runner, watched each tick when known.
		std::vector< server_entity_t > m_entities = std::vector< server_entity_t >( 64 );
		const char*                    m_field{ };
		std::int64_t                   m_value{ };
		std::vector< field_t >         m_fields;
		player_state_t                 m_runner{ };

		// what a sweep of the partner's body hits (-1: nothing), and
		// whether there is a floor under it.
		std::int32_t m_in_way{ -1 };
		bool         m_floor{ true };
		float        m_floor_from{ -1e6f };  // nothing under this height
		bool         m_trace{ true };        // the game has the sweep
		std::int32_t m_under{ -1 };          // what a sweep of the runner's wider body hits

		// with any: what a sweep without a list of entities meets instead.
		std::vector< solid_t > m_solids;

		// off its track, where the game has the player and how fast.
		player_state_t m_loose{ };
		bool           m_grounded{ };  // on its run: our body is on the ground

		// the player is seen (m_fade), how often it was faded out, whether it was teleported while seen, and
		// whether the game refuses to place it.
		bool          m_shown{ true };
		std::uint32_t m_fades{ };
		bool          m_pops{ };
		bool          m_refuses{ };

		// holds: the game moves its entities (m_move). fades: it fades a player (m_fade).
		explicit hold_rig_t( replay_demo_t demo = walking_run( ), bool holds = false, bool fades = false ) {
			replay_sources_t sources{ };

			if( fades )
				sources.m_fade = fade;

			if( holds )
				sources.m_move = move;

			sources.m_set_source = set_source;
			sources.m_teleport   = teleport;
			sources.m_place      = place;
			sources.m_run        = run;
			sources.m_entity     = entity;
			sources.m_field      = read_field;
			sources.m_sweep      = sweep;
			sources.m_sweep_past = sweep_past;
			sources.m_set_damage = set_damage;
			sources.m_context    = this;
			m_replay.set_sources( sources, "test" );

			// the run's one signal, a ping at its 630.
			partner_signal_t ping{ };
			ping.m_tick    = 630;
			ping.m_command = "ping";
			demo.m_signals.push_back( ping );
			m_replay.use( demo, 0 );
		}

		static hold_rig_t& of( void* context ) {
			return *static_cast< hold_rig_t* >( context );
		}

		// is there an entity of the game's at index?
		bool entity_exists( std::int32_t index ) const {
			return index >= 0 && static_cast< std::size_t >( index ) < m_entities.size( ) &&
			       m_entities[ index ].m_class;
		}

		static bool move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                  const vector_t* ) {
			of( context ).m_entities[ static_cast< std::size_t >( index ) ].m_position = *position;
			return true;
		}

		static bool set_source( void* context, std::int32_t, command_source_fn_t source, void* source_context ) {
			of( context ).m_source         = source;
			of( context ).m_source_context = source_context;

			return true;
		}

		static bool fade( void* context, std::int32_t, bool shown ) {
			hold_rig_t& rig = of( context );
			rig.m_shown     = shown;
			rig.m_fades += shown ? 0u : 1u;

			return true;
		}

		static bool teleport( void* context, std::int32_t, const vector_t* position, const vector_t*,
		                      const vector_t* velocity ) {
			hold_rig_t& rig = of( context );

			if( rig.m_refuses )
				return false;

			rig.m_moved = position != nullptr;
			rig.m_pops  = rig.m_pops || rig.m_shown;

			if( position )
				rig.m_moved_to = *position;

			if( velocity )
				rig.m_velocity = *velocity;

			return true;
		}

		static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
			hold_rig_t& rig = of( context );

			if( rig.m_refuses )
				return false;

			rig.m_moved    = false;
			rig.m_moved_to = position;
			rig.m_velocity = velocity;
			++rig.m_placements;

			return true;
		}

		static bool run( void* context, const char* command ) {
			of( context ).m_signals.emplace_back( command );
			return true;
		}

		static bool entity( void* context, std::int32_t index, server_entity_t& out ) {
			const hold_rig_t& rig = of( context );

			if( !rig.entity_exists( index ) )
				return false;

			out = rig.m_entities[ index ];
			return true;
		}

		static bool read_field( void* context, std::int32_t index, const char* field, std::int64_t& value ) {
			const hold_rig_t& rig = of( context );

			for( const field_t& field_of : rig.m_fields ) {
				if( field_of.m_entity == index && std::strcmp( field_of.m_name, field ) == 0 ) {
					value = field_of.m_value;
					return true;
				}
			}

			// the door's part.
			if( index == 6 && std::strcmp( field, "m_hOwnerEntity" ) == 0 ) {
				value = 5;
				return true;
			}

			// the runner is on nothing the game names.
			if( index == 2 && std::strcmp( field, "m_hGroundEntity" ) == 0 ) {
				value = -1;
				return true;
			}

			if( !rig.m_field || std::strcmp( field, rig.m_field ) != 0 || !rig.entity_exists( index ) )
				return false;

			value = rig.m_value;
			return true;
		}

		static bool sweep( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out ) {
			const hold_rig_t& rig = of( context );

			if( !rig.m_trace )
				return false;

			if( !only && !rig.m_solids.empty( ) ) {
				sweep_solids( rig.m_solids, from, to, mins, maxs, count, skip, out );
				return true;
			}

			// one listed thing that is a box of the game's.
			const auto is_listed = [ & ]( const solid_t& solid ) { return only && count == 1 && solid.m_entity == *only; };

			if( std::any_of( rig.m_solids.begin( ), rig.m_solids.end( ), is_listed ) ) {
				sweep_listed( rig.m_solids, from, to, mins, maxs, only, count, true, out );
				return true;
			}

			out               = { };
			const auto sought = maxs.m_x > body_half ? rig.m_under : rig.m_in_way;

			// without a list of entities, nothing but a floor is in the world.
			if( only )
				out.m_hit = std::find( only, only + count, sought ) != only + count;
			else
				out.m_hit = rig.m_floor && from.m_z >= rig.m_floor_from && maxs.m_z <= 1.0f;

			out.m_entity = out.m_hit && only ? rig.m_in_way : 0;
			return true;
		}

		static bool sweep_past( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                        const vector_t& maxs, const std::int32_t* past, std::size_t count, sweep_t& out ) {
			const hold_rig_t& rig = of( context );

			if( !rig.m_trace )
				return false;

			if( rig.m_solids.empty( ) )
				return sweep( context, from, to, mins, maxs, nullptr, 0, -1, out );

			sweep_listed( rig.m_solids, from, to, mins, maxs, past, count, false, out );
			return true;
		}

		static bool set_damage( void* context, std::int32_t player, std::uint8_t mode ) {
			of( context ).m_value = mode;
			return player == 0;
		}

		void set( std::int32_t entity, const char* name, std::int64_t value ) {
			for( field_t& field_of : m_fields ) {
				if( field_of.m_entity == entity && std::strcmp( field_of.m_name, name ) == 0 ) {
					field_of.m_value = value;
					return;
				}
			}

			m_fields.push_back( { entity, name, value } );
		}

		player_command_t command( std::int32_t tick ) {
			player_command_t made{ };
			m_source( m_source_context, tick, made );

			return made;
		}

		// the server's ticks from first to last followed, the player on
		// its run, or where the game has it.
		void follow( std::int32_t first, std::int32_t last ) {
			for( std::int32_t tick = first; tick <= last; ++tick ) {
				player_state_t player{ };
				player.m_position = { static_cast< float >( m_replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
				player.m_grounded = m_grounded;

				if( m_replay.fell( ) != body_reason_t::none )
					player = m_loose;

				player.m_known = true;
				if( m_runner.m_known )
					m_replay.set_watched( m_runner );

				m_replay.follow( tick, player );
			}
		}
	};

	inline bool take_source( void*, std::int32_t, command_source_fn_t, void* ) {
		return true;
	}

	inline bool take_teleport( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
		return true;
	}

	inline bool take_place( void*, std::int32_t, const vector_t&, const vector_t& ) {
		return true;
	}

	// a game that takes the partner's commands and moves and tells nothing back.
	inline replay_sources_t idle_sources( void* context ) {
		replay_sources_t sources{ };
		sources.m_set_source = take_source;
		sources.m_teleport   = take_teleport;
		sources.m_place      = take_place;
		sources.m_context    = context;

		return sources;
	}

	// ---- the adaptive clock ------------------------------------------------

	// a link of the walking run blocking at block, made and used there, its
	// gate a door at entity 5.
	// a gate link's is a fizzler: a door the body asks for itself.
	inline link_t link_at( link_kind_t kind, link_side_t side, std::int32_t block = 650 ) {
		link_t link{ };
		link.m_kind        = kind;
		link.m_side        = side;
		link.m_made        = block;
		link.m_used        = block;
		link.m_block       = block;
		link.m_loiter      = block;
		link.m_reach       = -1.0f;
		gate_t& door       = link.m_gates[ 0 ];
		door               = named( "door", gate_kind_t::fizzler );
		door.m_entity      = 5;
		door.m_prop        = gate_prop_t::sequence;
		door.m_values[ 0 ] = 1;
		door.m_value_count = 1;
		link.m_gates[ 1 ]  = named( "", gate_kind_t::door );

		return link;
	}

	inline replay_demo_t linked_run( std::vector< link_t > links ) {
		replay_demo_t demo = walking_run( );
		demo.m_links       = std::move( links );

		return demo;
	}

	// the rig's game: the door at 5 (m_nSequence: value), the runner far
	// from everything.
	inline void door_world( hold_rig_t& rig, std::int64_t value ) {
		rig.m_entities[ 5 ]         = { };
		rig.m_entities[ 5 ].m_class = "prop_testchamber_door";
		rig.m_entities[ 5 ].m_name  = "door";
		rig.m_field                 = "m_nSequence";
		rig.m_value                 = value;
		rig.m_runner.m_known        = true;
		rig.m_runner.m_position     = { 1000.0f, 1000.0f, 1000.0f };
	}

	// the track on the recording's time from our 1000 up to last.
	inline bool on_time( hold_rig_t& rig, std::int32_t first, std::int32_t last ) {
		bool on = true;

		for( std::int32_t tick = first; tick <= last; ++tick ) {
			rig.follow( tick, tick );
			on = on && rig.m_replay.track( ) == 600.0 + ( tick - 1000 );
		}

		return on;
	}

	inline void portal_world( hold_rig_t& rig, const vector_t& one, const vector_t& two, bool placed );

	// where the runner is in the gate the partner keeps open (tie_at).
	inline constexpr vector_t tie_gate{ 300.0f, 0.0f, 0.0f };

	// a keep: the partner stands at b for the runner's touch of what it made.
	inline tie_t tie_at( thing_kind_t kind, std::int32_t b, std::int32_t made ) {
		tie_t tie{ };
		tie.m_kind               = tie_kind_t::keep;
		tie.m_block              = b;
		tie.m_end                = b + 1;
		tie.m_takeoff            = -1;
		tie.m_landing            = -1;
		tie.m_uses               = kind == thing_kind_t::portals ? 1 : 0;
		tie.m_touch.m_kind       = kind;
		tie.m_touch.m_made       = made;
		tie.m_touch.m_first      = made + 1;
		tie.m_touch.m_last       = made + 2;
		tie.m_touch.m_end        = b + 1;
		tie.m_touch.m_entity     = 7;
		tie.m_touch.m_volume     = { true, { 290.0f, -10.0f, 0.0f }, { 310.0f, 10.0f, 100.0f }, tie_gate };
		tie.m_touch.m_gates[ 0 ] = named( "orange portal 1", gate_kind_t::portal );
		tie.m_touch.m_gates[ 1 ] = named( "orange portal 2", gate_kind_t::portal );

		// the partner's pair where portal_world has it.
		tie.m_touch.m_gates[ 0 ].m_position = { 0.0f, 500.0f, 0.0f };
		tie.m_touch.m_gates[ 1 ].m_position = { 1000.0f, 500.0f, 0.0f };

		return tie;
	}

	// a walk on the ground with ties.
	inline replay_demo_t tied_run( std::vector< tie_t > ties ) {
		replay_demo_t demo = walking_run( );
		demo.m_on_ground.assign( 700, true );
		demo.m_ties = std::move( ties );

		return demo;
	}

	// a portal gun or portal of the game's.
	inline void put_entity( hold_rig_t& rig, std::int32_t index, const server_entity_t& made ) {
		rig.m_entities[ static_cast< std::size_t >( index ) ] = made;
	}

	inline server_entity_t portal_thing( const char* class_name, std::int32_t linkage, bool second, bool placed,
	                                     const vector_t& at ) {
		server_entity_t entity{ };
		entity.m_class    = class_name;
		entity.m_linkage  = linkage;
		entity.m_second   = second;
		entity.m_placed   = placed;
		entity.m_position = at;
		entity.m_weapon   = -1;

		return entity;
	}

	// the runner's portal gun at entity 10 (pair 7), its portals 20 (1)
	// and 21 (2) at one and two; the partner's (pair 8) at 22 and 23.
	inline void portal_world( hold_rig_t& rig, const vector_t& one, const vector_t& two, bool placed ) {
		door_world( rig, 0 );
		// the two players, holding their guns.
		put_entity( rig, 1, portal_thing( "player", -1, false, placed, { } ) );
		put_entity( rig, 2, portal_thing( "player", -1, false, placed, { } ) );
		rig.m_entities[ 1 ].m_weapon = 11;
		rig.m_entities[ 2 ].m_weapon = 10;

		// the guns, then each one's pair.
		put_entity( rig, 10, portal_thing( "weapon_portalgun", 7, false, placed, { } ) );
		put_entity( rig, 11, portal_thing( "weapon_portalgun", 8, false, placed, { } ) );
		put_entity( rig, 20, portal_thing( "prop_portal", 7, false, placed, one ) );
		put_entity( rig, 21, portal_thing( "prop_portal", 7, true, placed, two ) );
		put_entity( rig, 22, portal_thing( "prop_portal", 8, false, placed, { 0.0f, 500.0f, 0.0f } ) );
		put_entity( rig, 23, portal_thing( "prop_portal", 8, true, placed, { 1000.0f, 500.0f, 0.0f } ) );
	}

	// the partner stands at the link's 650 until free( ) at our 1151,
	// then goes on.
	template < typename free_t >
	bool stands_then_goes( hold_rig_t& rig, free_t free, const char* what ) {
		rig.m_replay.start( 1000 );
		rig.follow( 1000, 1150 );
		const bool stands = rig.m_replay.track( ) == 650.0 && rig.m_replay.blocked_link( ) == 0;
		free( );
		rig.follow( 1151, 1152 );

		const bool goes = rig.m_replay.track( ) > 650.0 && rig.m_replay.link_states( )[ 0 ].m_free;
		if( !( stands && goes ) )
			std::printf( "    %s: stands %d goes %d (%.2f)\n", what, stands, goes, rig.m_replay.track( ) );

		return stands && goes;
	}
}
