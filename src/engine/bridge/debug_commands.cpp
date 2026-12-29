#include "debug_commands.h"

#include "callback.h"
#include "console.h"
#include "coop_logic.h"
#include "engine_bridge.h"
#include "inputsystem/button_code.h"
#include "maths.h"
#include "player_size.h"
#include "report.h"
#include "text.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string_view>

// the p2sr_debug_* console commands: checks for the world drawing, the events, the game options and the coop code,
// run by hand or by the test scripts. the ones that change something or print live gameplay ask the development gate
// first, which refuses them in Run mode; the binds, the aliases and the video mode print in every mode.

namespace p2sr {
	namespace {

		// an argument that is a number and nothing else.
		bool whole_number( const char* text, std::int32_t& out ) noexcept {
			char* end = nullptr;
			out       = static_cast< std::int32_t >( std::strtol( text, &end, 10 ) );
			return end != text && *end == '\0';
		}

		// three arguments, from first on, as a place.
		vector_t place_argument( const sdk::CCommand& command, std::int32_t first ) noexcept {
			return { static_cast< float >( std::atof( command.Arg( first ) ) ),
			         static_cast< float >( std::atof( command.Arg( first + 1 ) ) ),
			         static_cast< float >( std::atof( command.Arg( first + 2 ) ) ) };
		}

		const char* vector_text( const vector_t& vector, char ( &out )[ 64 ] ) {
			std::snprintf( out, sizeof( out ), "%.1f %.1f %.1f", static_cast< double >( vector.m_x ),
			               static_cast< double >( vector.m_y ), static_cast< double >( vector.m_z ) );
			return out;
		}

		// how an entity is drawn, for p2sr_debug_fade; -1 is not known.
		struct render_t {
			int m_alpha{ -1 };
			int m_mode{ -1 };
			int m_fx{ -1 };
		};

		// as the client received it.
		render_t received_render( sdk::C_BaseEntity* entity ) noexcept {
			if( !entity || !sdk::C_BaseEntity::fields( ).render_known( ) )
				return { };

			return { entity->m_clrRender( )[ 3 ], entity->m_nRenderMode( ), entity->m_nRenderFX( ) };
		}

		// as the server has it.
		render_t server_render( const sdk::CBaseEntity* entity ) noexcept {
			if( !entity )
				return { };

			const sdk::datamap_t* const                                map    = entity->GetDataDescMap( );
			const sdk::entity_field_t< std::array< std::uint8_t, 4 > > colour = field_offset( map, "m_clrRender", sdk::FIELD_COLOR32 );
			const sdk::entity_field_t< std::uint8_t >                  mode   = field_offset( map, "m_nRenderMode", sdk::FIELD_CHARACTER );
			const sdk::entity_field_t< std::uint8_t >                  effect = field_offset( map, "m_nRenderFX", sdk::FIELD_CHARACTER );
			if( !colour.known( ) || !mode.known( ) || !effect.known( ) )
				return { };

			return { colour.of( entity )[ 3 ], mode.of( entity ), effect.of( entity ) };
		}

		// p2sr_debug_events: one console line per event.
		void describe( const map_loaded_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s", event.m_map );
		}

		void describe( const level_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const level_end_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const cm_timer_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "tick=%d", event.m_tick );
		}

		void describe( const cm_timer_stop_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "tick=%d ticks=%d finished=%d", event.m_tick, event.m_ticks,
			               event.m_finished ? 1 : 0 );
		}

		void describe( const player_spawn_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d tick=%d", event.m_player, event.m_tick );
		}

		void describe( const crouch_fly_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d tick=%d", event.m_player, event.m_tick );
		}

		void describe( const restart_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const demo_start_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "name=%s tick=%d", event.m_name, event.m_tick );
		}

		void describe( const demo_stop_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "name=%s ticks=%d", event.m_name, event.m_ticks );
		}

		void describe( const mode_changed_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "mode=%s previous=%s", run_mode_name( event.m_mode ),
			               run_mode_name( event.m_previous ) );
		}

		void describe( const frame_event_t& event, char* out, std::size_t size ) {
			const game_state_t& state = *event.m_state;
			std::snprintf( out, size,
			               "frame=%llu dt=%.4f map=%s tick=%d pos=%.1f %.1f %.1f vel=%.1f %.1f %.1f buttons=0x%x "
			               "seen=0x%x ground=%d",
			               static_cast< unsigned long long >( event.m_frame ),
			               static_cast< double >( event.m_frame_time ), state.m_map, state.m_tick,
			               static_cast< double >( state.m_player.m_position.m_x ),
			               static_cast< double >( state.m_player.m_position.m_y ),
			               static_cast< double >( state.m_player.m_position.m_z ),
			               static_cast< double >( state.m_player.m_velocity.m_x ),
			               static_cast< double >( state.m_player.m_velocity.m_y ),
			               static_cast< double >( state.m_player.m_velocity.m_z ), state.m_player.m_buttons,
			               state.m_player.m_buttons_seen, state.m_player.m_grounded ? 1 : 0 );
		}

		void describe( const entity_input_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "target=%s class=%s input=%s parameter=%s tick=%d", event.m_target_name,
			               event.m_class_name, event.m_input_name, event.m_parameter, event.m_tick );
		}

		void describe( const portal_placed_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d portal=%d pos=%.1f %.1f %.1f tick=%d", event.m_player, event.m_portal,
			               static_cast< double >( event.m_position.m_x ), static_cast< double >( event.m_position.m_y ),
			               static_cast< double >( event.m_position.m_z ), event.m_tick );
		}

		void describe( const cm_flags_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "player=%d tick=%d", event.m_player, event.m_tick );
		}

		void describe( const coop_level_resume_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		void describe( const coop_level_transition_event_t& event, char* out, std::size_t size ) {
			std::snprintf( out, size, "map=%s tick=%d", event.m_map, event.m_tick );
		}

		template < typename event_payload_t >
		void debug_listener( void*, const event_payload_t& event ) {
			char line[ 512 ];
			describe( event, line, sizeof( line ) );
			console_print( "[p2sr] event %s %s\n", event_name( event_payload_t::type ), line );
		}
	}

	void DebugCommands::print_entity_field( std::int32_t index, const char* wanted, const char* class_name,
	                                        const char* field ) {
		std::int64_t value = 0;
		if( m_bridge.server_entity_field( index, field, value ) )
			console_print( "[p2sr] p2sr_debug_entity_field: %s (%d, %s) %s = %lld\n", wanted, index, class_name, field,
			               static_cast< long long >( value ) );
		else
			console_print( "[p2sr] p2sr_debug_entity_field: %s (%d, %s) %s unreadable\n", wanted, index, class_name,
			               field );
	}

	// prints one field of a server entity through server_entity_field: the
	// entity at an index, or every one whose name or class matches.
	void DebugCommands::entity_field_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || !bridge->m_debug.allowed( "p2sr_debug_entity_field" ) )
			return;

		if( command.ArgC( ) != 3 ) {
			console_print( "[p2sr] usage: p2sr_debug_entity_field <index, name or class> <field>\n" );
			return;
		}

		const char*     wanted = command.Arg( 1 );
		const char*     field  = command.Arg( 2 );
		server_entity_t entity{ };
		std::int32_t    index{ };
		if( whole_number( wanted, index ) ) {
			const bool there = bridge->server_entity( index, entity );
			bridge->m_debug.print_entity_field( index, wanted, there ? entity.m_class : "no entity", field );

			return;
		}

		// not an index: every entity of that name or class.
		const sdk::CGlobalVars* globals = bridge->m_server_globals;
		const std::int32_t      count   = globals ? globals->maxEntities : 0;
		bool                    found   = false;
		for( std::int32_t at = 0; at < count; ++at ) {
			if( !bridge->server_entity( at, entity ) )
				continue;

			const bool named = entity.m_name && std::strcmp( entity.m_name, wanted ) == 0;
			if( !named && std::strcmp( entity.m_class, wanted ) != 0 )
				continue;

			bridge->m_debug.print_entity_field( at, wanted, entity.m_class, field );
			found = true;
		}

		if( !found )
			console_print( "[p2sr] p2sr_debug_entity_field: no entity %s\n", wanted );
	}

	void DebugCommands::print_paint( const char* what, const vector_t& place ) {
		std::int32_t power{ };
		if( m_bridge.paint_at( place, power ) )
			console_print( "[p2sr] p2sr_debug_paint: %s at %.1f %.1f %.1f: power %d\n", what, place.m_x, place.m_y,
			               place.m_z, power );
		else
			console_print( "[p2sr] p2sr_debug_paint: %s at %.1f %.1f %.1f: unreadable\n", what, place.m_x, place.m_y,
			               place.m_z );
	}

	// the gel paint_at reads at a place, or under each player.
	void DebugCommands::paint_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || !bridge->m_debug.allowed( "p2sr_debug_paint" ) )
			return;

		if( command.ArgC( ) == 4 ) {
			bridge->m_debug.print_paint( "place", place_argument( command, 1 ) );
			return;
		}

		if( command.ArgC( ) != 1 ) {
			console_print( "[p2sr] usage: p2sr_debug_paint [<x> <y> <z>]\n" );
			return;
		}

		for( std::int32_t index = 1; index <= 2; ++index ) {
			server_entity_t player{ };
			if( bridge->server_entity( index, player ) )
				bridge->m_debug.print_paint( index == 1 ? "player 1" : "player 2", player.m_position );
		}
	}

	std::size_t DebugCommands::entities_of( const char* wanted, std::int32_t* out, std::size_t limit ) const {
		std::int32_t index{ };
		if( whole_number( wanted, index ) ) {
			out[ 0 ] = index;
			return 1;
		}

		const sdk::CGlobalVars* globals = m_bridge.m_server_globals;
		std::size_t             count   = 0;
		for( std::int32_t at = 0; globals && at < globals->maxEntities && count < limit; ++at ) {
			server_entity_t entity{ };
			if( m_bridge.server_entity( at, entity ) && std::strcmp( entity.m_class, wanted ) == 0 )
				out[ count++ ] = at;
		}

		return count;
	}

	// what a standing player's box meets between two places, and whether the
	// robots collide.
	void DebugCommands::sweep_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || !bridge->m_debug.allowed( "p2sr_debug_sweep" ) )
			return;

		console_print( "[p2sr] p2sr_debug_sweep: players_collide %d\n", bridge->players_collide( ) ? 1 : 0 );

		if( command.ArgC( ) == 1 )
			return;

		const bool only = command.ArgC( ) == 9 && std::strcmp( command.Arg( 7 ), "only" ) == 0;
		const bool skip = command.ArgC( ) == 9 && std::strcmp( command.Arg( 7 ), "skip" ) == 0;
		if( command.ArgC( ) != 7 && !only && !skip ) {
			console_print( "[p2sr] usage: p2sr_debug_sweep [<from x y z> <to x y z> [only <index, class or none> | "
			               "skip <index>]]\n" );

			return;
		}

		// only: the index, or every entity of the class (none has no entity).
		std::int32_t      listed[ 64 ]{ };
		const char*       wanted  = command.Arg( 8 );
		const std::size_t count   = only ? bridge->m_debug.entities_of( wanted, listed, std::size( listed ) ) : 0;
		std::int32_t      skipped = -1;
		if( skip )
			whole_number( wanted, skipped );

		// the box of a standing player.
		const vector_t mins{ -hull_half, -hull_half, 0.0f };
		const vector_t maxs{ hull_half, hull_half, player_height };
		sweep_t        met{ };
		if( !bridge->sweep( place_argument( command, 1 ), place_argument( command, 4 ), mins, maxs,
		                    only ? listed : nullptr, count, skipped, met ) ) {
			console_print( "[p2sr] p2sr_debug_sweep: no answer (p2sr_status)\n" );
			return;
		}

		server_entity_t entity{ };
		const bool      hit = met.m_entity >= 0 && bridge->server_entity( met.m_entity, entity );
		console_print(
		    "[p2sr] p2sr_debug_sweep: %s %s of %u listed: hit %d start_solid %d fraction %.3f entity %d (%s)\n",
		    command.Arg( 7 ), wanted, static_cast< unsigned >( count ), met.m_hit ? 1 : 0, met.m_start_solid ? 1 : 0,
		    static_cast< double >( met.m_fraction ), met.m_entity, hit ? entity.m_class : "none" );
	}

	bool DebugCommands::allowed( const char* command ) const {
		return !m_gate || m_gate( m_gate_context, command );
	}

	bool DebugCommands::readable( const char* command ) const {
		return m_test_launch || allowed( command );
	}

	void DebugCommands::teleport_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || !bridge->m_debug.allowed( "p2sr_debug_teleport" ) )
			return;

		if( !bridge->m_cheats || bridge->m_cheats->GetFloat( ) == 0.0f ) {
			console_print( "[p2sr] p2sr_debug_teleport needs sv_cheats 1\n" );
			return;
		}

		if( command.ArgC( ) != 4 ) {
			console_print( "[p2sr] usage: p2sr_debug_teleport <x> <y> <z>\n" );
			return;
		}

		const vector_t position = place_argument( command, 1 );
		const vector_t still{ 0.0f, 0.0f, 0.0f };
		const bool     moved = bridge->teleport( 0, &position, nullptr, &still );
		console_print( "[p2sr] p2sr_debug_teleport: %s %.1f %.1f %.1f\n", moved ? "moved to" : "couldn't move to",
		               position.m_x, position.m_y, position.m_z );
	}

	// p2sr_debug_drive's source, from the first command it sees for ticks ticks: forward at walking speed along the
	// player's current view, or placed on its spot again each tick, as the recorded partner is. then the player gets
	// its own inputs back.
	bool DebugCommands::drive_source( void* context, std::int32_t tick, player_command_t& command ) {
		auto* bridge = static_cast< EngineBridge* >( context );
		auto& drive  = bridge->m_debug.m_drive;
		if( drive.m_player < 0 )
			return false;

		if( drive.m_first_tick < 0 )
			drive.m_first_tick = tick;

		if( tick - drive.m_first_tick >= drive.m_ticks ) {
			console_print( "[p2sr] p2sr_debug_drive: player %d done after %d ticks\n", drive.m_player, drive.m_ticks );
			bridge->m_command_sources[ drive.m_player ] = { };
			drive                                       = { };

			return false;
		}

		command.m_angles = bridge->m_server_players[ drive.m_player ].m_angles;

		if( drive.m_placed ) {
			bridge->place_player( drive.m_player, drive.m_place, { } );
			return true;
		}

		command.m_forward = walk_speed;
		command.m_buttons = sdk::IN_FORWARD;

		return true;
	}

	// where both players are on the server, and whether the game holds them.
	void DebugCommands::print_places( ) const {
		for( std::int32_t number = 0; number < 2; ++number ) {
			const player_state_t& player = m_bridge.m_server_players[ number ];
			console_print( "[p2sr] p2sr_debug_drive: player %d known %d at %.1f %.1f %.1f held %d\n", number,
			               player.m_known ? 1 : 0, static_cast< double >( player.m_position.m_x ),
			               static_cast< double >( player.m_position.m_y ),
			               static_cast< double >( player.m_position.m_z ), m_bridge.player_held( number ) ? 1 : 0 );
		}
	}

	// prints where both players are; with a player and a tick count, makes
	// that player walk forward for that many ticks.
	void DebugCommands::drive_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		// asked before anything is printed.
		const DebugCommands& debug = bridge->m_debug;
		const bool           asks  = command.ArgC( ) == 1;
		if( asks ? !debug.readable( "p2sr_debug_drive" ) : !debug.allowed( "p2sr_debug_drive" ) )
			return;

		debug.print_places( );

		if( asks )
			return;

		// driving one is a cheat.
		if( !bridge->m_cheats || bridge->m_cheats->GetFloat( ) == 0.0f ) {
			console_print( "[p2sr] p2sr_debug_drive needs sv_cheats 1\n" );
			return;
		}

		const bool placed = command.ArgC( ) == 6;
		if( command.ArgC( ) != 3 && !placed ) {
			console_print( "[p2sr] usage: p2sr_debug_drive [<player> <ticks> [<x> <y> <z>]]\n" );
			return;
		}

		const std::int32_t player = std::atoi( command.Arg( 1 ) );
		const std::int32_t ticks  = std::atoi( command.Arg( 2 ) );
		if( ticks <= 0 || !bridge->set_command_source( player, &drive_source, bridge ) ) {
			console_print( "[p2sr] p2sr_debug_drive: player %d can't be driven\n", player );
			return;
		}

		bridge->m_debug.m_drive = { player, -1, ticks, placed, placed ? place_argument( command, 3 ) : vector_t{} };
		console_print( "[p2sr] p2sr_debug_drive: driving player %d for %d ticks\n", player, ticks );
	}

	// a point 200 units along the view from the eye should land in the screen's
	// centre, and the centre's ray should start near the eye.
	void DebugCommands::project_command( const sdk::CCommand& ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( bridge && !bridge->m_debug.readable( "p2sr_debug_project" ) )
			return;

		view_matrix_t matrix{ };
		float         width  = 0;
		float         height = 0;
		if( !bridge || !bridge->m_game_state || !bridge->view( matrix, width, height ) ) {
			console_print( "[p2sr] p2sr_debug_project: no view\n" );
			return;
		}

		const player_state_t& player = bridge->m_game_state->m_player;
		const vector_t        eye{ player.m_position.m_x, player.m_position.m_y,
                            player.m_position.m_z + ( player.m_ducked ? ducked_eye_height : eye_height ) };

		// 200 units ahead of the eye.
		const float    pitch = player.m_angles.m_x * radians_per_degree;
		const float    yaw   = player.m_angles.m_y * radians_per_degree;
		const vector_t ahead{ eye.m_x + 200.0f * std::cos( pitch ) * std::cos( yaw ),
		                      eye.m_y + 200.0f * std::cos( pitch ) * std::sin( yaw ),
		                      eye.m_z - 200.0f * std::sin( pitch ) };

		// there on the screen, and the screen's centre back into the world.
		float      x    = 0;
		float      y    = 0;
		const bool seen = world_to_screen( matrix, ahead, width, height, x, y );
		vector_t   origin{ };
		vector_t   direction{ };
		const bool ray = screen_ray( matrix, width / 2, height / 2, width, height, origin, direction );
		console_print( "[p2sr] p2sr_debug_project: screen %.0fx%.0f, point ahead %s %.1f %.1f, centre ray %s from %.1f "
		               "%.1f %.1f dir %.3f %.3f %.3f, eye %.1f %.1f %.1f\n",
		               width, height, seen ? "at" : "behind", x, y, ray ? "ok" : "failed", origin.m_x, origin.m_y,
		               origin.m_z, direction.m_x, direction.m_y, direction.m_z, eye.m_x, eye.m_y, eye.m_z );
	}

	// p2sr_debug_draw: a zone-style box around the player, a line along their view and
	// a label at its end in the world overlay's look, following the player every frame;
	// again turns it off, which works in every mode.
	void DebugCommands::draw_command( const sdk::CCommand& ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || ( !bridge->m_debug.m_draw && !bridge->m_debug.allowed( "p2sr_debug_draw" ) ) )
			return;

		bridge->m_debug.m_draw = !bridge->m_debug.m_draw;
		if( !bridge->m_debug.m_draw )
			bridge->m_world_draw.clear( draw_layer_t::debug );

		console_print( "[p2sr] p2sr_debug_draw: %s%s\n", bridge->m_debug.m_draw ? "on" : "off",
		               bridge->m_screen_lines ? "" : " (nothing draws: no UI)" );
	}

	void DebugCommands::draw_frame( ) noexcept {
		const player_state_t& player = m_bridge.m_game_state->m_player;
		const vector_t        centre{ player.m_position.m_x, player.m_position.m_y, player.m_position.m_z + middle_height };
		const float           yaw = player.m_angles.m_y * radians_per_degree;
		const vector_t        ahead{ centre.m_x + 150.0f * std::cos( yaw ), centre.m_y + 150.0f * std::sin( yaw ),
                              centre.m_z };

		m_bridge.m_world_draw.clear( draw_layer_t::debug );
		m_bridge.m_world_draw.add_box( draw_layer_t::debug, { centre, { 48.0f, 48.0f, player_height }, player.m_angles.m_y },
		                               overlay::accent );
		m_bridge.m_world_draw.add_line( draw_layer_t::debug, centre, ahead, overlay::text );
		m_bridge.m_world_draw.add_label( draw_layer_t::debug, ahead, "P2SR 0123", overlay::mint );
	}

	// one line per bound code, for comparing with the engine's own
	// key_listboundkeys (tests/game/engine_options.cfg).
	void DebugCommands::binds_command( const sdk::CCommand& ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge || !bridge->m_engine_client ) {
			console_print( "[p2sr] p2sr_debug_binds: the engine client isn't there\n" );
			return;
		}

		int bound = 0;

		for( std::int32_t code = 0; code < sdk::BUTTON_CODE_COUNT; ++code ) {
			const char* binding = bridge->key_binding( code );
			if( !binding || !binding[ 0 ] )
				continue;

			console_print( "[p2sr] bind %d \"%s\"\n", code, binding );
			++bound;
		}

		console_print( "[p2sr] p2sr_debug_binds: %d keys bound\n", bound );
	}

	// an alias's text as the client reads it from the game's list
	// (tests/game/aliases.cfg).
	void DebugCommands::alias_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		const char*   value  = bridge && command.ArgC( ) == 2 ? bridge->alias_value( command.Arg( 1 ) ) : nullptr;
		if( value )
			console_print( "[p2sr] alias %s \"%s\"\n", command.Arg( 1 ), value );
		else
			console_print( "[p2sr] p2sr_debug_alias: no such alias, or the alias list wasn't found (p2sr_status)\n" );
	}

	void DebugCommands::video_mode_command( const sdk::CCommand& ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		std::int32_t  width{ };
		std::int32_t  height{ };
		bool          windowed{ };
		bool          borderless{ };
		if( !bridge || !bridge->video_mode( width, height, windowed, borderless ) ) {
			console_print( "[p2sr] p2sr_debug_video_mode: unknown (p2sr_status)\n" );
			return;
		}

		const char* display = "fullscreen";
		if( windowed )
			display = borderless ? "windowed without border" : "windowed";

		console_print( "[p2sr] video mode %d x %d, %s\n", width, height, display );
	}

	void DebugCommands::events_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		if( command.ArgC( ) < 2 ) {
			console_print( "[p2sr] p2sr_debug_events is %d (0 off, 1 every event but frame, 2 also frame)\n",
			               bridge->m_debug.m_event_level );

			return;
		}

		// off works in every mode.
		const int level = std::atoi( command.Arg( 1 ) );
		if( level > 0 && !bridge->m_debug.readable( "p2sr_debug_events" ) )
			return;

		bridge->m_debug.set_events( level );
	}

	// p2sr_debug_pause_trace: what runs while the game is paused, one
	// line per frame, so a stock and a client console pause can be compared
	// tick for tick.
	void DebugCommands::pause_trace_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		// off works in every mode.
		const bool on = command.ArgC( ) < 2 || std::atoi( command.Arg( 1 ) ) != 0;
		if( on && !bridge->m_debug.readable( "p2sr_debug_pause_trace" ) )
			return;

		bridge->m_debug.set_pause_trace( on );
	}

	void DebugCommands::set_pause_trace( bool on ) {
		Events* const events = m_bridge.m_events;
		if( !events || on == m_pause_trace )
			return;

		m_pause_trace = on;

		if( on )
			events->add_listener< frame_event_t >( &pause_trace_frame, &m_pause_trace );
		else
			events->remove_listeners( &m_pause_trace );
	}

	void DebugCommands::pause_trace_frame( void*, const frame_event_t& event ) {
		const EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		const game_state_t&         state  = *event.m_state;
		const sdk::CGlobalVars*     server = bridge->m_server_active ? bridge->m_server_globals : nullptr;
		const sdk::CGlobalVarsBase* client = bridge->m_client_globals ? *bridge->m_client_globals : nullptr;

		// a side that isn't there has tick -1.
		const std::int32_t server_tick  = server ? server->tickcount : -1;
		const float        server_time  = server ? server->curtime : 0.0f;
		const std::int32_t client_tick  = client ? client->tickcount : -1;
		const float        client_time  = client ? client->curtime : 0.0f;
		const float        client_frame = client ? client->frametime : 0.0f;
		console_print( "[p2sr] pause_trace frame=%llu paused=%d sv_tick=%d sv_time=%.4f cl_tick=%d cl_time=%.4f "
		               "cl_ft=%.4f pos=%.2f %.2f %.2f vel=%.2f %.2f %.2f\n",
		               static_cast< unsigned long long >( event.m_frame ), state.m_paused ? 1 : 0, server_tick,
		               static_cast< double >( server_time ), client_tick, static_cast< double >( client_time ),
		               static_cast< double >( client_frame ), static_cast< double >( state.m_player.m_position.m_x ),
		               static_cast< double >( state.m_player.m_position.m_y ),
		               static_cast< double >( state.m_player.m_position.m_z ),
		               static_cast< double >( state.m_player.m_velocity.m_x ),
		               static_cast< double >( state.m_player.m_velocity.m_y ),
		               static_cast< double >( state.m_player.m_velocity.m_z ) );
	}

	void DebugCommands::set_events( int level ) {
		Events* const events = m_bridge.m_events;
		level                = std::clamp( level, 0, 2 );
		if( !events || level == m_event_level )
			return;

		// the listeners are added once and taken out together, by context.
		events->remove_listeners( &m_event_level );
		m_event_level = level;

		if( !level )
			return;

		// every event but frame.
		void* context = &m_event_level;
		events->add_listener< map_loaded_event_t >( &debug_listener< map_loaded_event_t >, context );
		events->add_listener< level_start_event_t >( &debug_listener< level_start_event_t >, context );
		events->add_listener< level_end_event_t >( &debug_listener< level_end_event_t >, context );
		events->add_listener< cm_timer_start_event_t >( &debug_listener< cm_timer_start_event_t >, context );
		events->add_listener< cm_timer_stop_event_t >( &debug_listener< cm_timer_stop_event_t >, context );
		events->add_listener< player_spawn_event_t >( &debug_listener< player_spawn_event_t >, context );
		events->add_listener< crouch_fly_event_t >( &debug_listener< crouch_fly_event_t >, context );
		events->add_listener< restart_event_t >( &debug_listener< restart_event_t >, context );
		events->add_listener< demo_start_event_t >( &debug_listener< demo_start_event_t >, context );
		events->add_listener< demo_stop_event_t >( &debug_listener< demo_stop_event_t >, context );
		events->add_listener< mode_changed_event_t >( &debug_listener< mode_changed_event_t >, context );
		events->add_listener< entity_input_event_t >( &debug_listener< entity_input_event_t >, context );
		events->add_listener< portal_placed_event_t >( &debug_listener< portal_placed_event_t >, context );
		events->add_listener< cm_flags_event_t >( &debug_listener< cm_flags_event_t >, context );
		events->add_listener< coop_level_resume_event_t >( &debug_listener< coop_level_resume_event_t >, context );
		events->add_listener< coop_level_transition_event_t >( &debug_listener< coop_level_transition_event_t >,
		                                                       context );

		if( level == 2 )
			events->add_listener< frame_event_t >( &debug_listener< frame_event_t >, context );
	}

	void DebugCommands::add( ) {
		ConsoleCommandRegistry& commands = m_bridge.m_commands;

		commands.add( "p2sr_debug_events",
		              "Print game events to the console. 0 off, 1 every event but frame, 2 also frame.",
		              &events_command );
		commands.add( "p2sr_debug_pause_trace",
		              "Print one line per frame with the pause, the server's and the client's tick and time, and the "
		              "player (checks the console pause). 1 on, 0 off.",
		              &pause_trace_command );
		commands.add( "p2sr_debug_draw",
		              "Draw a box around the player, a line along the view and a label, following the player (again: "
		              "off). Checks world drawing.",
		              &draw_command );
		commands.add( "p2sr_debug_project",
		              "Project a point in front of the player to the screen and cast the screen centre back (world "
		              "drawing check).",
		              &project_command );
		commands.add( "p2sr_debug_binds",
		              "Print every key binding the engine holds, by key code (checks the game options' binds).",
		              &binds_command );
		commands.add( "p2sr_debug_alias",
		              "Print what an alias runs, as the client reads the game's alias list: p2sr_debug_alias <name>.",
		              &alias_command );
		commands.add( "p2sr_debug_entity_field",
		              "Print a server entity's data map field as the recorded partner reads it: "
		              "p2sr_debug_entity_field <index, name or class> <field> (every match).",
		              &entity_field_command );
		commands.add( "p2sr_debug_paint",
		              "Print the gel the recorded partner reads under a place: p2sr_debug_paint [<x> <y> <z>] (none: "
		              "under each player).",
		              &paint_command );
		commands.add( "p2sr_debug_sweep",
		              "Print whether the robots collide, and what a player's box meets between two places: "
		              "p2sr_debug_sweep [<from x y z> <to x y z> [only <index, class or none> | skip <index>]].",
		              &sweep_command );
		commands.add( "p2sr_debug_video_mode",
		              "Print the video mode the material system holds (checks the game options' display mode).",
		              &video_mode_command );
		commands.add( "p2sr_debug_drive",
		              "Print both players' server positions and whether the game holds them (a cutscene's camera); "
		              "p2sr_debug_drive <player> <ticks> makes one walk forward, with <x> <y> <z> it stands placed "
		              "there. Needs sv_cheats 1.",
		              &drive_command );
		commands.add( "p2sr_debug_teleport",
		              "Move the local player: p2sr_debug_teleport <x> <y> <z>. Needs sv_cheats 1, as setpos does.",
		              &teleport_command );
	}

	void DebugCommands::add_coop( ) {
		ConsoleCommandRegistry& commands = m_bridge.m_commands;

		commands.add( "p2sr_debug_coop",
		              "Print what the coop code sees: role, partner, the client's own statistics, the end node, the "
		              "last ScoreboardTempUpdate and the connection.",
		              &coop_command );
		commands.add( "p2sr_debug_client_player",
		              "Game tests: read the player of splitscreen slot <0|1> the way a coop guest does (client "
		              "entity and button commands) instead of the server's; -1 turns it off.",
		              &client_player_command );
		commands.add( "p2sr_debug_finished_courses",
		              "Practice only: Solo Co-op's hub has courses 1 to <0-4> alone finished from its next start on, for "
		              "the running game and only while there is no match session; -1 turns it off.",
		              &finished_courses_command );
		commands.add( "p2sr_debug_fade",
		              "Game tests: fade a player's model on this client, p2sr_debug_fade <0|1> <out|in>; "
		              "p2sr_debug_fade trace <0|1> prints both players' fades and render fields every frame.",
		              &fade_command );
	}

	bool DebugCommands::on( ) const noexcept {
		return m_draw || m_drive.m_player >= 0 || m_faded[ 0 ] || m_faded[ 1 ] || m_bridge.m_guest.view_slot( ) >= 0;
	}

	void DebugCommands::report( Report& report ) const {
		const bool streams = m_event_level > 0 || m_draw || m_pause_trace || m_fade_trace;

		report.state( "debug_events", streams ? "on" : "off" );
		report.value( "events", m_event_level );
		report.value( "world_guides", m_draw );
		report.value( "pause_trace", m_pause_trace );
		report.value( "fade_trace", m_fade_trace );
		report.value( "test_launch", m_test_launch );

		// whose values the client reads as the player's.
		const std::int32_t slot = m_bridge.m_guest.view_slot( );
		report.state( "player_state_source", slot < 0 ? "normal" : "other_slot" );
		report.value( "slot", slot );

		// who gives each player's inputs. the client's are the recorded partner's, a takeover's or an instant restart's,
		// which say so themselves.
		const bool replaced = m_bridge.m_command_sources[ 0 ].m_source || m_bridge.m_command_sources[ 1 ].m_source;
		report.state( "command_source", replaced ? "replaced" : "human" );
		report.value( "blue", source_word( 0 ) );
		report.value( "orange", source_word( 1 ) );
		report.value( "debug_ticks", m_drive.m_ticks );
		report.value( "debug_placed", m_drive.m_placed );

		// the players this client doesn't draw, or not whole.
		const PlayerFade& fade   = m_bridge.m_player_fade;
		const bool        blue   = fade.shown( 0 ) < 1.0f;
		const bool        orange = fade.shown( 1 ) < 1.0f;
		report.state( "player_fade", blue || orange ? "on" : "off" );
		report.value( "blue", blue );
		report.value( "orange", orange );
		report.value( "debug", m_faded[ 0 ] || m_faded[ 1 ] );

		const FinishedCourses& courses = m_bridge.m_finished_courses;
		report.state( "coop_hub_setup", courses.on( ) ? "on" : "off" );
		report.value( "courses", courses.wanted( ) );
		report.value( "written", courses.written( ) );
		report.value( "debug", m_courses );
	}

	const char* DebugCommands::source_word( std::int32_t player ) const noexcept {
		if( !m_bridge.m_command_sources[ player ].m_source )
			return "human";

		return m_drive.m_player == player ? "debug" : "client";
	}

	bool DebugCommands::stop( ) {
		const bool traces = m_event_level || m_pause_trace || m_fade_trace;

		if( !on( ) && !traces && !m_courses )
			return false;

		// a driven player gets their own inputs back.
		m_drive = { };

		for( command_source_t& source : m_bridge.m_command_sources ) {
			if( source.m_source == &drive_source )
				source = { };
		}

		if( m_draw )
			m_bridge.m_world_draw.clear( draw_layer_t::debug );

		m_draw = false;
		m_bridge.m_guest.read_slot( -1 );
		set_events( 0 );
		set_pause_trace( false );
		m_fade_trace = false;

		// both players come back.
		for( std::int32_t player = 0; player < 2; ++player ) {
			if( m_faded[ player ] )
				m_bridge.set_player_fade( player, true );

			m_faded[ player ] = false;
		}

		if( m_courses )
			m_bridge.set_finished_courses( FinishedCourses::off );

		m_courses = false;

		return true;
	}

	// tests/game/coop_campaign_courses.ps1 reads what it prints before it loads a map.
	void DebugCommands::finished_courses_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		std::int32_t  count{ };

		if( !bridge || command.ArgC( ) != 2 || !whole_number( command.Arg( 1 ), count ) ) {
			console_print( "[p2sr] p2sr_debug_finished_courses <0-4>, or -1 for off\n" );
			return;
		}

		// off works in every mode.
		if( count != FinishedCourses::off && !bridge->m_debug.allowed( "p2sr_debug_finished_courses" ) )
			return;

		const bool set            = bridge->set_finished_courses( count );
		bridge->m_debug.m_courses = set && count != FinishedCourses::off;

		if( bridge->m_debug.m_courses )
			console_print( "[p2sr] p2sr_debug_finished_courses: %d from the hub's next start on\n", count );
		else
			console_print( set ? "[p2sr] p2sr_debug_finished_courses: off\n"
			                   : "[p2sr] p2sr_debug_finished_courses: off, that can't be set\n" );
	}

	void DebugCommands::coop_command( const sdk::CCommand& ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( bridge && !bridge->m_debug.readable( "p2sr_debug_coop" ) )
			return;

		if( !bridge || !bridge->m_engine_client ) {
			console_print( "[p2sr] p2sr_debug_coop: the engine client isn't there\n" );
			return;
		}

		bridge->m_debug.print_coop_sides( );
		bridge->m_debug.print_coop_end( );
	}

	// who plays with whom, and the client's own view next to the server's, to
	// compare in splitscreen.
	void DebugCommands::print_coop_sides( ) {
		console_print( "[p2sr] coop role %s, partner %s, protocol %d, splitscreen %d\n",
		               coop_role_name( m_bridge.m_role ), coop_partner_name( m_bridge.m_coop.partner( ) ),
		               m_bridge.m_coop.protocol( ), m_bridge.m_game_state->m_splitscreen ? 1 : 0 );

		const auto& fields = sdk::C_Portal_Player::fields( );
		const auto& team   = sdk::C_BaseEntity::fields( ).m_iTeamNum;
		const auto& looks  = sdk::C_BaseAnimating::fields( );
		const auto& portal = sdk::C_Prop_Portal::fields( );
		console_print( "[p2sr] coop fields seconds %d portals %d team %d skin %d model %d portal origin %d secondary "
		               "%d activated %d fired_by %d\n",
		               fields.fNumSecondsTaken.offset( ), fields.iNumPortalsPlaced.offset( ), team.offset( ),
		               looks.m_nSkin.offset( ), looks.m_nModelIndex.offset( ), portal.m_ptOrigin.offset( ),
		               portal.m_bIsPortal2.offset( ), portal.m_bActivated.offset( ),
		               portal.m_hFiredByPlayer.offset( ) );

		const sdk::C_Portal_Player* player = m_bridge.m_guest.own_player( );
		const bool                  known  = fields.fNumSecondsTaken.known( ) && fields.iNumPortalsPlaced.known( );
		if( player && known && team.known( ) )
			console_print( "[p2sr] coop client player %d seconds %.4f portals %d team %d tick %d\n",
			               m_bridge.m_engine_client->GetLocalPlayer( ),
			               static_cast< double >( player->fNumSecondsTaken( ) ), player->iNumPortalsPlaced( ),
			               player->m_iTeamNum( ), m_bridge.current_tick( ) );

		if( m_bridge.m_server_active )
			console_print( "[p2sr] coop server seconds %.4f tick %d\n",
			               static_cast< double >( m_bridge.seconds_taken( ) ), m_bridge.current_tick( ) );
	}

	// what ends a level, and the connection.
	void DebugCommands::print_coop_end( ) {
		m_bridge.m_guest.print_end_node( );
		console_print( "[p2sr] coop scoreboard portals %d centiseconds %d\n", m_bridge.m_scoreboard_portals,
		               m_bridge.m_scoreboard_centiseconds );

		// the connection the HUD shows, and both channels it may come
		// from: the client's own and the server's to client 2.
		const coop_connection_t connection = m_bridge.coop_connection( );
		console_print( "[p2sr] coop connection %s ping %.1f ms loss %.1f%% choke %.1f%%; client channel %s, server "
		               "channel to client 2 %s\n",
		               coop_link_name( connection.m_link ), static_cast< double >( connection.m_latency ) * 1000.0,
		               static_cast< double >( connection.m_loss ) * 100.0,
		               static_cast< double >( connection.m_choke ) * 100.0,
		               m_bridge.m_engine_client->GetNetChannelInfo( ) ? "yes" : "no",
		               m_bridge.m_engine_server && m_bridge.m_engine_server->GetPlayerNetInfo( 2 ) ? "yes" : "no" );
	}

	void DebugCommands::client_player_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		// off works in every mode, and prints nothing of the player.
		const std::string_view text = command.ArgC( ) == 2 ? command.Arg( 1 ) : "";
		if( text == "-1" ) {
			bridge->m_guest.read_slot( -1 );
			console_print( "[p2sr] p2sr_debug_client_player: off\n" );
			return;
		}

		const bool slot = text == "0" || text == "1";
		if( !slot && command.ArgC( ) != 1 ) {
			console_print( "[p2sr] usage: p2sr_debug_client_player [-1|0|1]\n" );
			return;
		}

		// reading a slot changes what the client sees; without one it only prints.
		const DebugCommands& debug = bridge->m_debug;
		if( slot ? !debug.allowed( "p2sr_debug_client_player" ) : !debug.readable( "p2sr_debug_client_player" ) )
			return;

		if( slot )
			bridge->m_guest.read_slot( text[ 0 ] - '0' );

		debug.print_client_player( );
	}

	void DebugCommands::print_client_player( ) const {
		const auto&           fields  = sdk::C_Portal_Player::fields( );
		const player_state_t& player  = m_bridge.m_game_state->m_player;
		const player_state_t& partner = m_bridge.m_game_state->m_partner;
		console_print( "[p2sr] client player: slot %d, fields origin %d other %d velocity %d flags %d, buttons %s\n",
		               m_bridge.m_guest.view_slot( ), fields.local_vecOrigin.offset( ),
		               fields.nonlocal_vecOrigin.offset( ), fields.m_vecVelocity.offset( ), fields.m_fFlags.offset( ),
		               m_bridge.m_guest.buttons_wrapped( ) ? "wrapped" : "not wrapped" );

		char place[ 64 ];
		char velocity[ 64 ];
		console_print( "[p2sr] client player: known %d at %s velocity %s grounded %d ducked %d buttons 0x%x seen 0x%x\n",
		               player.m_known ? 1 : 0, vector_text( player.m_position, place ),
		               vector_text( player.m_velocity, velocity ), player.m_grounded ? 1 : 0, player.m_ducked ? 1 : 0,
		               player.m_buttons, player.m_buttons_seen );
		console_print( "[p2sr] client player: partner known %d at %s\n", partner.m_known ? 1 : 0,
		               vector_text( partner.m_position, place ) );

		if( m_bridge.m_server_active ) {
			const player_state_t& server = m_bridge.m_server_players[ m_bridge.m_guest.view_slot( ) == 1 ? 1 : 0 ];
			console_print( "[p2sr] server player: known %d at %s velocity %s\n", server.m_known ? 1 : 0,
			               vector_text( server.m_position, place ), vector_text( server.m_velocity, velocity ) );
		}
	}

	void DebugCommands::fade_command( const sdk::CCommand& command ) {
		EngineBridge* bridge = EngineBridge::m_instance;
		if( !bridge )
			return;

		DebugCommands&         debug  = bridge->m_debug;
		const std::string_view first  = command.ArgC( ) == 3 ? command.Arg( 1 ) : "";
		const std::string_view second = command.ArgC( ) == 3 ? command.Arg( 2 ) : "";

		// the lines; off works in every mode.
		if( first == "trace" && ( second == "0" || second == "1" ) ) {
			debug.m_fade_trace = second == "1" && debug.readable( "p2sr_debug_fade" );
			return;
		}

		const bool known_player = first == "0" || first == "1";
		if( !known_player || ( second != "out" && second != "in" ) ) {
			console_print( "[p2sr] usage: p2sr_debug_fade <0|1> <out|in>, or p2sr_debug_fade trace <0|1>\n" );
			return;
		}

		if( !debug.allowed( "p2sr_debug_fade" ) )
			return;

		// the fade itself.
		const std::int32_t player = first[ 0 ] - '0';
		const bool         out    = second == "out";
		if( !bridge->set_player_fade( player, !out ) ) {
			console_print( "[p2sr] p2sr_debug_fade: a player can't be faded outside a level; in one, p2sr_status says why\n" );
			return;
		}

		debug.m_faded[ player ] = out;
		debug.print_fade( player );
	}

	void DebugCommands::trace_fades( ) {
		if( !m_fade_trace )
			return;

		print_fade( 0 );
		print_fade( 1 );
	}

	// one player's line for tests/game/coop_campaign_fade.ps1: the fade and the alpha it set, then the render fields
	// that nothing may change, the client's of the player and of its gun and the server's.
	void DebugCommands::print_fade( std::int32_t player ) const {
		// what the client received.
		const CoopGuest&              client = m_bridge.m_guest;
		const std::int32_t            held   = client.held_weapon( player + 1 );
		sdk::C_WeaponPortalgun* const gun    = client.portal_gun_at( held );
		const render_t                model  = received_render( client.player_entity( player + 1 ) );
		const render_t                weapon = received_render( gun );
		const bool                    clone  = gun && m_bridge.m_player_fade.installed( ) && gun->clone( );

		// what the server has.
		const render_t server = server_render( m_bridge.m_server_active ? m_bridge.player_entity( player ) : nullptr );

		const PlayerFade& fade = m_bridge.m_player_fade;
		console_print( "[p2sr] fade player %d: shown %.3f set %d; received alpha %d mode %d fx %d; server alpha %d "
		               "mode %d fx %d; demo %d tick %d; weapon %d faded %d alpha %d mode %d fx %d clone %d; worn %d\n",
		               player, static_cast< double >( fade.shown( player ) ), fade.alpha( player ), model.m_alpha,
		               model.m_mode, model.m_fx, server.m_alpha, server.m_mode, server.m_fx,
		               m_bridge.m_game_state->m_demo_playback ? 1 : 0, m_bridge.current_tick( ), gun ? held : -1,
		               fade.gun( player ), weapon.m_alpha, weapon.m_mode, weapon.m_fx, clone ? 1 : 0,
		               fade.worn( player ) );
	}

}
