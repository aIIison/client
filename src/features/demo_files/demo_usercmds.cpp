#include "demo_usercmds.h"

#include "demo_reader.h"
#include "demos/demos.h"
#include "files.h"

#include <algorithm>
#include <cstring>

// a demo's user commands, unpacked field by field.
namespace p2sr::demos {
	namespace {
		constexpr std::size_t weapon_bits{ 11 };
		constexpr std::size_t weapon_subtype_bits{ 6 };

		// a command's bits, lowest first; reading past the end fails.
		struct command_bits_t {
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

			// a field after its bit: 0 without it.
			template < typename value_t >
			bool field( std::size_t count, value_t& value ) noexcept {
				std::uint32_t there{ };
				std::uint32_t raw{ };

				if( !read( 1, there ) )
					return false;

				if( there != 0 && !read( count, raw ) )
					return false;

				value = static_cast< value_t >( raw );

				return true;
			}

			bool field_float( float& value ) noexcept {
				std::uint32_t raw{ };

				if( !field( 32, raw ) )
					return false;

				std::memcpy( &value, &raw, sizeof( value ) );

				return true;
			}

			// -- the command --

			const std::uint8_t* m_bytes;
			std::size_t         m_bits;
			std::size_t         m_at;  // the next bit to read
		};

		// the weapon's subtype has its own bit, read only after a weapon.
		bool read_weapon( command_bits_t& bits, usercmd_t& out ) noexcept {
			std::uint32_t there{ };

			if( !bits.read( 1, there ) )
				return false;

			if( there == 0 )
				return true;

			std::uint32_t weapon{ };

			if( !bits.read( weapon_bits, weapon ) )
				return false;

			out.m_weapon = static_cast< std::uint16_t >( weapon );

			return bits.field( weapon_subtype_bits, out.m_weapon_subtype );
		}

		// false, and not whole, when a command breaks off.
		bool take_usercmd( const frame_t& frame, std::vector< demo_usercmd_t >& commands, bool& whole ) {
			if( frame.m_command != command_user_command || frame.m_tick < 0 )
				return true;

			demo_usercmd_t command{ };
			command.m_tick = frame.m_tick;
			command.m_slot = frame.m_slot;

			whole = decode_usercmd( frame.m_body, frame.m_body_size, command.m_command );

			if( whole )
				commands.push_back( command );

			return whole;
		}
	}

	bool decode_usercmd( const std::uint8_t* bytes, std::size_t size, usercmd_t& out ) noexcept {
		out = { };

		command_bits_t bits{ bytes, bytes ? size * 8 : 0, 0 };

		// which command it is, and the tick it was made on.
		if( !bits.field( 32, out.m_number ) || !bits.field( 32, out.m_tick ) )
			return false;

		// where the player looks and moves.
		for( float* part :
		     { &out.m_angles.m_x, &out.m_angles.m_y, &out.m_angles.m_z, &out.m_forward, &out.m_side, &out.m_up } ) {
			if( !bits.field_float( *part ) )
				return false;
		}

		// what they press, and the weapon they take.
		if( !bits.field( 32, out.m_buttons ) || !bits.field( 8, out.m_impulse ) )
			return false;

		if( !read_weapon( bits, out ) )
			return false;

		// the mouse, and what they use through which portal.
		for( std::int16_t* part : { &out.m_mouse_x, &out.m_mouse_y, &out.m_used, &out.m_used_through } ) {
			if( !bits.field( 16, *part ) )
				return false;
		}

		// the head-tracking fields after these are written only when the
		// client turns them on, which the shipped one never does.
		return bits.field( 16, out.m_unknown_42 ) && bits.field( 8, out.m_unknown_44 );
	}

	bool read_usercmds( const std::uint8_t* bytes, std::size_t size, std::vector< demo_usercmd_t >& commands ) {
		commands.clear( );

		demo_header_t header{ };

		if( !parse_header( bytes, size, header ) )
			return false;

		bool       whole{ true };
		const bool walked = walk_frames( bytes, size, header_size, false, [ & ]( const frame_t& frame ) {
			return take_usercmd( frame, commands, whole );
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
		// the first after the tick, then back to one of the slot.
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
