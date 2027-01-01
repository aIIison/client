#include "bridge_logic.h"

#include "bridge_types.h"
#include "coop_logic.h"
#include "server/edict.h"
#include "steam/steam_api.h"
#include "world/map_entities.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr {

	const char* bridge_state_text( bridge_state_t state ) noexcept {
		switch( state ) {
		case bridge_state_t::off:
			return "off";
		case bridge_state_t::waiting:
			return "waiting for the game to load";
		case bridge_state_t::hooked:
			return "waiting for the first frame";
		case bridge_state_t::running:
			return "running";
		case bridge_state_t::failed:
			return "off: the client module couldn't be hooked";
		default:
			return "unknown";
		}
	}

	std::int32_t ticks_from_seconds( float seconds, float interval ) noexcept {
		if( !( interval > 0.0f ) || !( seconds > 0.0f ) )
			return 0;

		return static_cast< std::int32_t >(
		    std::lround( static_cast< double >( seconds ) / static_cast< double >( interval ) ) );
	}

	void copy_map_name( const char* name, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';

		if( !name )
			return;

		if( std::strncmp( name, "maps/", 5 ) == 0 || std::strncmp( name, "maps\\", 5 ) == 0 )
			name += 5;

		std::size_t length = std::strlen( name );
		if( length >= 4 && std::strcmp( name + length - 4, ".bsp" ) == 0 )
			length -= 4;

		if( length >= size )
			length = size - 1;

		for( std::size_t index = 0; index < length; ++index )
			out[ index ] = name[ index ] == '\\' ? '/' : name[ index ];

		out[ length ] = '\0';
	}

	void format_variant( const sdk::variant_t& value, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';

		switch( value.fieldType ) {
		case sdk::FIELD_STRING:
			std::snprintf( out, size, "%s", value.iszVal ? value.iszVal : "" );
			break;
		case sdk::FIELD_FLOAT:
		case sdk::FIELD_TIME:
			std::snprintf( out, size, "%g", static_cast< double >( value.flVal ) );
			break;
		case sdk::FIELD_INTEGER:
		case sdk::FIELD_TICK:
			std::snprintf( out, size, "%d", static_cast< int >( value.iVal ) );
			break;
		case sdk::FIELD_SHORT:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int16_t >( value.iVal ) ) );
			break;
		case sdk::FIELD_CHARACTER:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int8_t >( value.iVal ) ) );
			break;
		case sdk::FIELD_BOOLEAN:
			std::snprintf( out, size, "%d", value.bVal ? 1 : 0 );
			break;
		case sdk::FIELD_VECTOR:
		case sdk::FIELD_POSITION_VECTOR:
			std::snprintf( out, size, "%g %g %g", static_cast< double >( value.vecVal[ 0 ] ),
			               static_cast< double >( value.vecVal[ 1 ] ), static_cast< double >( value.vecVal[ 2 ] ) );
			break;
		case sdk::FIELD_COLOR32:
			std::snprintf( out, size, "%u %u %u %u", value.rgbaVal[ 0 ], value.rgbaVal[ 1 ], value.rgbaVal[ 2 ],
			               value.rgbaVal[ 3 ] );
			break;
		default:
			// no value, or an entity handle: inputs that carry one have no
			// text parameter in a map's I/O.
			break;
		}
	}

	bool ends_level( const char* class_name, const char* input ) noexcept {
		if( !class_name || !input )
			return false;

		return std::strcmp( input, "OnLevelEnd" ) == 0 && std::strcmp( class_name, "portal_stats_controller" ) == 0;
	}

	cm_timer_change_t CmTimerTracker::stop( std::int32_t tick, bool finished ) noexcept {
		cm_timer_change_t change{ };
		change.m_stopped   = true;
		change.m_stop_tick = tick;
		change.m_ticks     = m_ticks;
		change.m_finished  = finished;
		m_running          = false;

		return change;
	}

	bool CmTimerTracker::loaded( float seconds ) noexcept {
		// more than the game counts from one sample to the next, also when a few are late.
		constexpr float jump_seconds{ 1.0f };

		if( m_load_wait <= 0.0f )
			return false;

		if( seconds >= m_seconds && seconds - m_seconds < jump_seconds )
			return false;

		m_load_wait = 0.0f;
		return true;
	}

	cm_timer_change_t CmTimerTracker::sample( bool challenge_mode, float seconds, std::int32_t tick,
	                                          float interval ) noexcept {
		cm_timer_change_t change{ };

		// the attempt goes on from the time the host's savestate has.
		if( loaded( seconds ) ) {
			m_finished = false;
			m_running  = challenge_mode && seconds > 0.0f;
			m_seconds  = seconds;
			m_ticks    = ticks_from_seconds( seconds, interval );

			return change;
		}

		if( m_running && !challenge_mode )
			change = stop( tick, false );

		// the count can slip back one tick at the flags. coop's full update takes it back to
		// zero or the first tick. a guest can miss those samples and see the larger drop later.
		const bool reset = seconds < m_seconds &&
		                   ( seconds <= interval || ticks_from_seconds( m_seconds - seconds, interval ) > 1 );
		if( reset )
			m_finished = false;

		if( m_running && reset ) {
			m_seconds           = seconds;
			m_ticks             = ticks_from_seconds( seconds, interval );
			change.m_started    = true;
			change.m_start_tick = tick - m_ticks;

			return change;
		}

		m_seconds = seconds;
		if( m_running ) {
			m_ticks = ticks_from_seconds( seconds, interval );
			return change;
		}

		// the timer counted for some ticks before this one; it started at the
		// tick the count began.
		const bool can_start = challenge_mode && !m_finished && !m_leaving;
		if( can_start && seconds > 0.0f ) {
			m_ticks             = ticks_from_seconds( seconds, interval );
			m_running           = true;
			change.m_started    = true;
			change.m_start_tick = tick - m_ticks;
		}

		return change;
	}

	cm_timer_change_t CmTimerTracker::finish( float seconds, std::int32_t tick, float interval ) noexcept {
		if( !m_running )
			return { };

		m_seconds = seconds;
		return finish_ticks( ticks_from_seconds( seconds, interval ), tick );
	}

	cm_timer_change_t CmTimerTracker::exit( float seconds, std::int32_t tick, float interval ) noexcept {
		m_leaving = true;

		return finish( seconds, tick, interval );
	}

	cm_timer_change_t CmTimerTracker::finish_ticks( std::int32_t ticks, std::int32_t tick ) noexcept {
		if( !m_running )
			return { };

		m_ticks    = ticks;
		m_finished = true;

		return stop( tick, true );
	}

	cm_timer_change_t CmTimerTracker::level_end( std::int32_t tick ) noexcept {
		const cm_timer_change_t change = m_running ? stop( tick, false ) : cm_timer_change_t{ };
		m_finished                     = false;
		m_leaving                      = false;
		m_load_wait                    = 0.0f;
		m_seconds                      = 0.0f;
		m_ticks                        = 0;

		return change;
	}

	bool LevelTracker::map_loaded( const char* map ) noexcept {
		copy_map_name( map, m_map, sizeof( m_map ) );
		m_loaded  = true;
		m_running = false;

		return true;
	}

	bool LevelTracker::frame( bool connected, bool in_game, bool loading, bool& restart ) noexcept {
		restart = false;

		if( !connected ) {
			m_menu = true;
			return false;
		}

		if( !m_loaded || m_running || !in_game || loading )
			return false;

		// the same map again, without the menu in between.
		restart   = !m_menu && m_previous[ 0 ] && std::strcmp( m_previous, m_map ) == 0;
		m_running = true;
		m_menu    = false;

		return true;
	}

	void LevelTracker::restarted( ) noexcept {
		std::memcpy( m_previous, m_map, sizeof( m_previous ) );
		m_menu = false;
	}

	bool LevelTracker::level_shutdown( ) noexcept {
		if( !m_loaded )
			return false;

		// a level that never started still ends: features saw its map_loaded.
		std::memcpy( m_previous, m_map, sizeof( m_previous ) );
		m_map[ 0 ] = '\0';
		m_loaded   = false;
		m_running  = false;

		return true;
	}

	std::uint64_t steam_id_from_player_info( const sdk::player_info_t& info ) noexcept {
		return info.friendsID ? sdk::player_steam_id( info.friendsID ) : 0;
	}

	bool name_command_holds( char character ) noexcept {
		return !control_character( character ) && character != '"' && character != ';';
	}

	bool second_player_name_command( const char* name, char* out, std::size_t size ) noexcept {
		if( !name || !out || size == 0 )
			return false;

		char        kept[ sdk::MAX_PLAYER_NAME_LENGTH ]{ };
		std::size_t length{ };
		for( const char* at = name; *at; ) {
			// what the console line can't hold is left out.
			if( !name_command_holds( *at ) ) {
				++at;
				continue;
			}

			// whole characters only.
			const std::size_t bytes = character_size( *at );
			if( strnlen( at, bytes ) < bytes || length + bytes >= sizeof( kept ) )
				break;

			std::memcpy( kept + length, at, bytes );
			length += bytes;
			at += bytes;
		}

		if( length == 0 )
			return false;

		const int written = std::snprintf( out, size, "name2 \"%s\"", kept );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool play_demo_command( const char* path, char* out, std::size_t size, const char*& problem ) noexcept {
		problem = "This file can't play: it isn't a demo (.dem)";

		if( !path || !out || size == 0 )
			return false;

		const std::size_t length = std::strlen( path );
		constexpr char    extension[]{ ".dem" };

		// a quote, semicolon, newline or carriage return would end or split the console line.
		constexpr char forbidden[]{ 34, 59, 10, 13, 0 };

		if( length <= 4 )
			return false;

		for( std::size_t index = 0; index < 4; ++index ) {
			const char character = path[ length - 4 + index ];
			if( lowercase( character ) != extension[ index ] )
				return false;
		}

		if( std::strpbrk( path, forbidden ) ) {
			problem = "Rename the demo or its folder: names with a quote, semicolon or line break can't play";
			return false;
		}

		const int written = std::snprintf( out, size, "playdemo \"%s\"", path );

		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			problem = "The demo can't play: the path to its file is too long. Move it to a shorter one";
			return false;
		}

		problem = nullptr;
		return true;
	}

	const char* demo_player_problem( const demo_player_state_t& state ) noexcept {
		if( state.m_closing )
			return "The demo can't play: the game is closing";

		if( !state.m_recorder_found )
			return "Demos can't play: the game's demo part wasn't found. Restart the game or update the client";

		// playdemo leaves a map first (frontend/demo_from_map.h), and the recording ends with the map.
		if( state.m_recording && !state.m_in_map )
			return "The demo can't play while the game records another. Stop that recording first";

		return nullptr;
	}

	std::uint32_t batch_buttons( const sdk::CUserCmd* commands, std::int32_t count, std::int32_t total,
	                             std::int32_t dropped, bool paused ) noexcept {
		if( !commands || paused || count <= 0 || total <= 0 )
			return 0;

		const std::int32_t wanted = dropped > 0 ? count + dropped : count;
		const std::int32_t run    = std::min( wanted, total );
		std::uint32_t      buttons{ };

		for( std::int32_t index = 0; index < run; ++index )
			buttons |= commands[ index ].buttons;

		return buttons;
	}

	void replace_commands( sdk::CUserCmd* commands, std::int32_t total, command_source_fn_t source,
	                       void* context ) noexcept {
		if( !commands || !source )
			return;

		for( std::int32_t index = 0; index < total; ++index ) {
			sdk::CUserCmd&   command = commands[ index ];
			player_command_t wanted{ };
			if( !source( context, command.tick_count, wanted ) )
				continue;

			command.viewangles     = { wanted.m_angles.m_x, wanted.m_angles.m_y, wanted.m_angles.m_z };
			command.forwardmove    = wanted.m_forward;
			command.sidemove       = wanted.m_side;
			command.upmove         = wanted.m_up;
			command.buttons        = wanted.m_buttons;
			command.impulse        = wanted.m_impulse;
			command.mousedx        = wanted.m_mouse_x;
			command.mousedy        = wanted.m_mouse_y;
			command.m_used         = wanted.m_used;
			command.m_used_through = wanted.m_used_through;
		}
	}

	bool video_mode_from_config( const sdk::MaterialSystem_Config_t& config, std::int32_t& width, std::int32_t& height,
	                             bool& windowed, bool& borderless ) noexcept {
		if( config.m_Width <= 0 || config.m_Height <= 0 )
			return false;

		const std::uint32_t flags = config.m_Flags;
		width                     = config.m_Width;
		height                    = config.m_Height;
		windowed                  = ( flags & sdk::MATSYS_VIDCFG_FLAGS_WINDOWED ) != 0;
		borderless                = windowed && ( flags & sdk::MATSYS_VIDCFG_FLAGS_NO_WINDOW_BORDER ) != 0;

		return true;
	}

	bool EntityFieldCache::find( const sdk::datamap_t* map, const char* name, sdk::fieldtype_t& type,
	                             std::ptrdiff_t& offset ) noexcept {
		if( !map || !name )
			return false;

		const std::size_t length = std::strlen( name );

		// asked before: the answer is kept, a missing field's too.
		for( std::size_t index = 0; index < m_used; ++index ) {
			const slot_t& slot = m_slots[ index ];
			if( slot.m_map == map && std::strcmp( slot.m_name, name ) == 0 ) {
				type   = slot.m_type;
				offset = slot.m_offset;

				return type != sdk::FIELD_VOID;
			}
		}

		// field_offset matches the name and the type together, so each type
		// read is asked for in turn; a field has one, so at most one answers.
		constexpr sdk::fieldtype_t readable[]{ sdk::FIELD_INTEGER, sdk::FIELD_BOOLEAN, sdk::FIELD_SHORT,
		                                       sdk::FIELD_CHARACTER, sdk::FIELD_FLOAT, sdk::FIELD_EHANDLE,
		                                       sdk::FIELD_TICK };
		type   = sdk::FIELD_VOID;
		offset = -1;

		for( const sdk::fieldtype_t candidate : readable ) {
			offset = field_offset( map, name, candidate );
			if( offset >= 0 ) {
				type = candidate;
				break;
			}
		}

		// keep it for the next time; a full table still answers.
		if( m_used < capacity && length < sizeof( slot_t::m_name ) ) {
			slot_t& slot = m_slots[ m_used++ ];
			slot.m_map   = map;
			std::memcpy( slot.m_name, name, length + 1 );
			slot.m_type   = type;
			slot.m_offset = offset;
		}

		return type != sdk::FIELD_VOID;
	}

	bool entity_field_value( const void* entity, sdk::fieldtype_t type, std::ptrdiff_t offset,
	                         std::int64_t& value ) noexcept {
		if( !entity || offset < 0 )
			return false;

		switch( type ) {
		case sdk::FIELD_INTEGER:
		case sdk::FIELD_TICK:
			value = sdk::entity_field_t< std::int32_t >{ offset }.of( entity );
			return true;

		case sdk::FIELD_SHORT:
			value = sdk::entity_field_t< std::int16_t >{ offset }.of( entity );
			return true;

		case sdk::FIELD_BOOLEAN:
			value = sdk::entity_field_t< std::uint8_t >{ offset }.of( entity ) != 0 ? 1 : 0;
			return true;

		case sdk::FIELD_CHARACTER:
			value = sdk::entity_field_t< std::uint8_t >{ offset }.of( entity );
			return true;

		case sdk::FIELD_FLOAT:
			value = static_cast< std::int64_t >( std::llround( sdk::entity_field_t< float >{ offset }.of( entity ) ) );
			return true;

		case sdk::FIELD_EHANDLE: {
			const std::uint32_t handle = sdk::entity_field_t< std::uint32_t >{ offset }.of( entity );
			value                      = handle == sdk::INVALID_EHANDLE_INDEX ? -1 : handle_index( handle );

			return true;
		}
		default:
			return false;
		}
	}

	sdk::CBaseEntity* handle_entity( const sdk::CGlobalVars& globals, std::uint32_t handle ) noexcept {
		if( handle == sdk::INVALID_EHANDLE_INDEX )
			return nullptr;

		sdk::CBaseEntity* const entity = sdk::edict_entity( globals, handle_index( handle ) );
		if( !entity )
			return nullptr;

		// the index may be another entity's by now.
		return reinterpret_cast< sdk::IHandleEntity* >( entity )->GetRefEHandle( ) == handle ? entity : nullptr;
	}

	bool held_by_game( const sdk::CGlobalVars& globals, const sdk::CBasePlayer& player ) noexcept {
		if( !sdk::CBaseEntity::fields( ).m_fFlags.known( ) || !sdk::CBasePlayer::fields( ).m_hViewEntity.known( ) )
			return false;

		const bool frozen = ( player.m_fFlags( ) & sdk::FL_FROZEN ) != 0;
		return frozen || handle_entity( globals, player.m_hViewEntity( ) );
	}

	sdk::Ray_t sweep_ray( const vector_t& from, const vector_t& to, const vector_t& mins,
	                      const vector_t& maxs ) noexcept {
		const vector_t centre{ ( mins.m_x + maxs.m_x ) * 0.5f, ( mins.m_y + maxs.m_y ) * 0.5f,
		                       ( mins.m_z + maxs.m_z ) * 0.5f };
		sdk::Ray_t     ray{ };
		ray.m_Start       = { from.m_x + centre.m_x, from.m_y + centre.m_y, from.m_z + centre.m_z };
		ray.m_Delta       = { to.m_x - from.m_x, to.m_y - from.m_y, to.m_z - from.m_z };
		ray.m_StartOffset = { -centre.m_x, -centre.m_y, -centre.m_z };
		ray.m_Extents     = { ( maxs.m_x - mins.m_x ) * 0.5f, ( maxs.m_y - mins.m_y ) * 0.5f,
		                      ( maxs.m_z - mins.m_z ) * 0.5f };
		const auto square = []( const vector_t& of ) { return of.m_x * of.m_x + of.m_y * of.m_y + of.m_z * of.m_z; };
		ray.m_IsRay       = square( ray.m_Extents ) < 1e-6f;
		ray.m_IsSwept     = square( ray.m_Delta ) != 0.0f;

		return ray;
	}

	bool SweepFilter::hits( std::int32_t entity ) const noexcept {
		return m_only ? std::find( m_only, m_only + m_count, entity ) != m_only + m_count : entity != m_skip;
	}

	bool SweepFilter::ShouldHitEntity( sdk::IHandleEntity* entity, int ) {
		return hits( handle_index( entity->GetRefEHandle( ) ) );
	}

	sdk::TraceType_t SweepFilter::GetTraceType( ) const {
		return m_only || m_count > 0 ? sdk::TRACE_ENTITIES_ONLY : sdk::TRACE_EVERYTHING;
	}

	bool SweepPastFilter::hits( std::int32_t entity ) const noexcept {
		return std::find( m_past, m_past + m_count, entity ) == m_past + m_count;
	}

	bool SweepPastFilter::ShouldHitEntity( sdk::IHandleEntity* entity, int ) {
		return hits( handle_index( entity->GetRefEHandle( ) ) );
	}

	sdk::TraceType_t SweepPastFilter::GetTraceType( ) const {
		return sdk::TRACE_EVERYTHING;
	}
}
