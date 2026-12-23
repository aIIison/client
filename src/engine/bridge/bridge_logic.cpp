#include "bridge_logic.h"

#include "coop_logic.h"
#include "world/map_entities.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr {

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
		case sdk::fieldtype_t::string_type:
			std::snprintf( out, size, "%s", value.iszVal ? value.iszVal : "" );
			break;
		case sdk::fieldtype_t::float_type:
		case sdk::fieldtype_t::time_type:
			std::snprintf( out, size, "%g", static_cast< double >( value.flVal ) );
			break;
		case sdk::fieldtype_t::integer_type:
		case sdk::fieldtype_t::tick_type:
			std::snprintf( out, size, "%d", static_cast< int >( value.iVal ) );
			break;
		case sdk::fieldtype_t::short_type:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int16_t >( value.iVal ) ) );
			break;
		case sdk::fieldtype_t::character_type:
			std::snprintf( out, size, "%d", static_cast< int >( static_cast< std::int8_t >( value.iVal ) ) );
			break;
		case sdk::fieldtype_t::boolean_type:
			std::snprintf( out, size, "%d", value.bVal ? 1 : 0 );
			break;
		case sdk::fieldtype_t::vector_type:
		case sdk::fieldtype_t::position_type:
			std::snprintf( out, size, "%g %g %g", static_cast< double >( value.vecVal[ 0 ] ),
			               static_cast< double >( value.vecVal[ 1 ] ), static_cast< double >( value.vecVal[ 2 ] ) );
			break;
		case sdk::fieldtype_t::color32_type:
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

		// a player's reset reloads the level, so a lower value within one is the
		// game counting the same attempt from zero again (coop does, at the
		// players' full update). the attempt goes on from the new start.
		const bool reset = seconds < m_seconds;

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

	std::uint64_t steam_id_from_player_info( const std::uint8_t* info ) noexcept {
		if( !info )
			return 0;

		std::uint32_t account{ };
		std::memcpy( &account, info + player_info_friends_id, sizeof( account ) );

		return account ? steam_id_base + account : 0;
	}

	namespace {

		// a UTF-8 character's bytes, from its lead byte.
		std::size_t utf8_length( unsigned char lead ) noexcept {
			if( lead >= 0xF0u )
				return 4;

			if( lead >= 0xE0u )
				return 3;

			return lead >= 0xC0u ? 2 : 1;
		}

	}

	bool second_player_name_command( const char* name, char* out, std::size_t size ) noexcept {
		if( !name || !out || size == 0 )
			return false;

		char        kept[ player_info_name_size ]{ };
		std::size_t length{ };
		for( const char* at = name; *at; ) {
			// what the console line can't hold is left out.
			const auto byte = static_cast< unsigned char >( *at );
			if( byte < 0x20u || byte == 0x7Fu || byte == '"' || byte == ';' ) {
				++at;
				continue;
			}

			// whole characters only.
			const std::size_t bytes = utf8_length( byte );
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

	bool play_demo_command( const char* path, char* out, std::size_t size ) noexcept {
		if( !path || !out || size == 0 )
			return false;

		const std::size_t length = std::strlen( path );
		constexpr char    extension[]{ ".dem" };

		// a quote, semicolon, newline or carriage return would end or split the console line.
		constexpr char forbidden[]{ 34, 59, 10, 13, 0 };

		if( length <= 4 || std::strpbrk( path, forbidden ) )
			return false;

		for( std::size_t index = 0; index < 4; ++index ) {
			const char character = path[ length - 4 + index ];
			if( lowercase( character ) != extension[ index ] )
				return false;
		}

		const int written = std::snprintf( out, size, "playdemo \"%s\"", path );
		return written > 0 && static_cast< std::size_t >( written ) < size;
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

	bool ChallengeStart::queue( const char* map ) noexcept {
		if( !map || !map[ 0 ] || std::strlen( map ) >= sizeof( m_map ) )
			return false;

		copy_text( m_map, sizeof( m_map ), map );
		m_pending     = true;
		m_frames      = 0;
		m_menu_frames = 0;

		return true;
	}

	challenge_step_t ChallengeStart::frame( bool at_menu ) noexcept {
		if( !m_pending )
			return challenge_step_t::wait;

		m_menu_frames = at_menu ? m_menu_frames + 1 : 0;
		if( m_menu_frames >= 2 ) {
			m_pending = false;
			return challenge_step_t::start;
		}

		if( ++m_frames >= max_wait_frames ) {
			m_pending = false;
			return challenge_step_t::expired;
		}

		return challenge_step_t::wait;
	}

	void ChallengeStart::clear( ) noexcept {
		m_pending     = false;
		m_frames      = 0;
		m_menu_frames = 0;
	}

	bool video_mode_from_config( const sdk::MaterialSystem_Config_t& config, std::int32_t& width, std::int32_t& height,
	                             bool& windowed, bool& borderless ) noexcept {
		if( config.Width( ) <= 0 || config.Height( ) <= 0 )
			return false;

		const std::uint32_t flags = config.Flags( );
		width                     = config.Width( );
		height                    = config.Height( );
		windowed                  = ( flags & sdk::MaterialSystem_Config_t::flag_windowed ) != 0;
		borderless                = windowed && ( flags & sdk::MaterialSystem_Config_t::flag_no_window_border ) != 0;

		return true;
	}

	bool entity_field_cache_t::find( const sdk::datamap_t* map, const char* name, sdk::fieldtype_t& type,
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

				return type != sdk::fieldtype_t::void_type;
			}
		}

		// field_offset matches the name and the type together, so each type
		// read is asked for in turn; a field has one, so at most one answers.
		constexpr sdk::fieldtype_t readable[]{ sdk::fieldtype_t::integer_type, sdk::fieldtype_t::boolean_type,
		                                       sdk::fieldtype_t::short_type,   sdk::fieldtype_t::character_type,
		                                       sdk::fieldtype_t::float_type,   sdk::fieldtype_t::ehandle_type,
		                                       sdk::fieldtype_t::tick_type };
		type   = sdk::fieldtype_t::void_type;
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

		return type != sdk::fieldtype_t::void_type;
	}

	bool entity_field_value( const void* entity, sdk::fieldtype_t type, std::ptrdiff_t offset,
	                         std::int64_t& value ) noexcept {
		if( !entity || offset < 0 )
			return false;

		const std::uint8_t* at = static_cast< const std::uint8_t* >( entity ) + offset;

		switch( type ) {
		case sdk::fieldtype_t::integer_type:
		case sdk::fieldtype_t::tick_type: {
			std::int32_t read;
			std::memcpy( &read, at, sizeof( read ) );
			value = read;

			return true;
		}
		case sdk::fieldtype_t::short_type: {
			std::int16_t read;
			std::memcpy( &read, at, sizeof( read ) );
			value = read;

			return true;
		}
		case sdk::fieldtype_t::boolean_type:
			value = *at != 0 ? 1 : 0;

			return true;
		case sdk::fieldtype_t::character_type:
			value = *at;

			return true;
		case sdk::fieldtype_t::float_type: {
			float read;
			std::memcpy( &read, at, sizeof( read ) );
			value = static_cast< std::int64_t >( std::llround( read ) );

			return true;
		}
		case sdk::fieldtype_t::ehandle_type: {
			std::uint32_t read;
			std::memcpy( &read, at, sizeof( read ) );
			value = read == 0xffffffffu ? -1 : handle_index( read );

			return true;
		}
		default:
			return false;
		}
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
		return m_only || m_count > 0 ? sdk::TraceType_t::TRACE_ENTITIES_ONLY : sdk::TraceType_t::TRACE_EVERYTHING;
	}
}
