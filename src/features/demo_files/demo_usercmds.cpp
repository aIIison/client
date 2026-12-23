#include "demo_usercmds.h"

#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"

#include <algorithm>
#include <cstring>

namespace p2sr::demos {
	namespace {
		// a command's bits, lowest first; reading past the end fails.
		struct command_bits_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_bits;
			std::size_t         m_at;

			bool read( std::size_t count, std::uint32_t& value ) noexcept {
				if( count > m_bits - m_at )
					return false;

				value = 0;

				for( std::size_t bit = 0; bit < count; ++bit, ++m_at ) {
					if( ( m_bytes[ m_at / 8 ] >> ( m_at % 8 ) & 1 ) != 0 )
						value |= 1u << bit;
				}

				return true;
			}

			// a field after its bit: value stays 0 without it.
			bool field( std::size_t count, std::uint32_t& value ) noexcept {
				std::uint32_t there{ };
				value = 0;

				return read( 1, there ) && ( there == 0 || read( count, value ) );
			}

			bool field_float( float& value ) noexcept {
				std::uint32_t raw{ };

				if( !field( 32, raw ) )
					return false;

				std::memcpy( &value, &raw, sizeof( value ) );

				return true;
			}
		};

		constexpr std::size_t weapon_bits{ 11 };
		constexpr std::size_t weapon_subtype_bits{ 6 };
	}

	bool decode_usercmd( const std::uint8_t* bytes, std::size_t size, usercmd_t& out ) noexcept {
		out = { };

		command_bits_t bits{ bytes, bytes ? size * 8 : 0, 0 };
		std::uint32_t  value{ };

		if( !bits.field( 32, value ) )
			return false;

		out.m_number = static_cast< std::int32_t >( value );

		if( !bits.field( 32, value ) )
			return false;

		out.m_tick = static_cast< std::int32_t >( value );

		for( float* angle :
		     { &out.m_angles.m_x, &out.m_angles.m_y, &out.m_angles.m_z, &out.m_forward, &out.m_side, &out.m_up } ) {
			if( !bits.field_float( *angle ) )
				return false;
		}

		if( !bits.field( 32, out.m_buttons ) || !bits.field( 8, value ) )
			return false;

		out.m_impulse = static_cast< std::uint8_t >( value );

		// the weapon's subtype has its own bit, read only after a weapon.
		std::uint32_t weapon{ };

		if( !bits.read( 1, weapon ) )
			return false;

		if( weapon != 0 ) {
			if( !bits.read( weapon_bits, value ) )
				return false;

			out.m_weapon = static_cast< std::uint16_t >( value );

			if( !bits.field( weapon_subtype_bits, value ) )
				return false;

			out.m_weapon_subtype = static_cast< std::uint8_t >( value );
		}

		if( !bits.field( 16, value ) )
			return false;

		out.m_mouse_x = static_cast< std::int16_t >( static_cast< std::uint16_t >( value ) );

		if( !bits.field( 16, value ) )
			return false;

		out.m_mouse_y = static_cast< std::int16_t >( static_cast< std::uint16_t >( value ) );

		for( std::int16_t* field : { &out.m_used, &out.m_used_through } ) {
			if( !bits.field( 16, value ) )
				return false;

			*field = static_cast< std::int16_t >( static_cast< std::uint16_t >( value ) );
		}

		if( !bits.field( 16, value ) )
			return false;

		out.m_unknown_42 = static_cast< std::uint16_t >( value );

		if( !bits.field( 8, value ) )
			return false;

		out.m_unknown_44 = static_cast< std::uint8_t >( value );

		// the head-tracking fields after these are written only when the
		// client turns them on, which the shipped one never does.
		return true;
	}

	namespace {
		// false when a command breaks off.
		bool take_usercmd( const frame_t& frame, std::vector< demo_usercmd_t >& commands ) {
			if( frame.m_command != command_user_command || frame.m_tick < 0 )
				return true;

			demo_usercmd_t command{ frame.m_tick, frame.m_slot, {} };

			if( !decode_usercmd( frame.m_body, frame.m_body_size, command.m_command ) )
				return false;

			commands.push_back( command );

			return true;
		}
	}

	bool read_usercmds( const std::uint8_t* bytes, std::size_t size, std::vector< demo_usercmd_t >& commands ) {
		commands.clear( );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		bool       whole  = true;
		const bool walked = walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			whole = take_usercmd( frame, commands );
			return whole;
		} );

		return walked && whole;
	}

	bool read_usercmds_file( const std::string& path, std::vector< demo_usercmd_t >& commands ) {
		std::string bytes;

		if( !read_file( path, bytes ) ) {
			commands.clear( );
			return false;
		}

		return read_usercmds( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), commands );
	}

	const demo_usercmd_t* usercmd_at( const std::vector< demo_usercmd_t >& commands, std::int32_t tick,
	                                  std::uint8_t slot ) noexcept {
		auto after = std::upper_bound(
		    commands.begin( ), commands.end( ), tick,
		    []( std::int32_t wanted, const demo_usercmd_t& command ) { return wanted < command.m_tick; } );

		while( after != commands.begin( ) ) {
			--after;

			if( after->m_slot == slot )
				return &*after;
		}

		return nullptr;
	}
}
