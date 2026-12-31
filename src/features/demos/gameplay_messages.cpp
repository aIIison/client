#include "gameplay_messages.h"

#include "stamp_messages.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::demos::stamp {
	namespace {
		const char* actor_text( actor_t actor ) noexcept {
			switch( actor ) {
			case actor_t::nobody:
				return "the level, no player";

			case actor_t::entity:
				return "another entity, no player";

			case actor_t::first:
				return "slot 0";

			case actor_t::second:
				return "slot 1";

			case actor_t::unknown:
				break;
			}

			return "an unknown source";
		}
	}

	// -- entity inputs --

	bool InputGroup::add( const seen_input_t& input ) noexcept {
		if( empty( ) ) {
			copy_text( m_map, input.m_map );
			m_first_tick = input.m_tick;
		}

		// of the same level, at the same tick or a later one?
		const std::int64_t after   = std::int64_t{ input.m_tick } - m_first_tick;
		const bool         follows = after >= 0 && after <= 0xffff;
		const bool         here    = std::strncmp( m_map, input.m_map, sizeof( m_map ) - 1 ) == 0;

		if( !follows || !here || m_count == max_count )
			return false;

		// its texts, or none of them.
		const std::size_t text_count = m_text_count;
		const std::size_t text_bytes = m_text_bytes;
		input_t&          entry      = m_inputs[ m_count ];

		const bool texts_fit = put_text( input.m_target, entry.m_texts[ 0 ] ) &&
		                       put_text( input.m_class, entry.m_texts[ 1 ] ) &&
		                       put_text( input.m_input, entry.m_texts[ 2 ] ) &&
		                       put_text( input.m_parameter, entry.m_texts[ 3 ] );

		// an input takes room even when the group has all of its texts.
		if( !texts_fit || m_text_bytes + ( m_count + 1 ) * input_bytes > room ) {
			m_text_count = text_count;
			m_text_bytes = text_bytes;
			return false;
		}

		entry.m_after = static_cast< std::uint16_t >( after );
		entry.m_flags = static_cast< std::uint8_t >( static_cast< unsigned >( input.m_kind ) |
		                                             static_cast< unsigned >( input.m_actor ) << 4 );
		++m_count;

		return true;
	}

	// where the text is among the group's, which it joins when it isn't there yet.
	bool InputGroup::put_text( const char* text, std::uint8_t& index ) noexcept {
		const std::size_t length = std::min( std::strlen( text ), max_text );
		std::size_t       at     = 0;

		for( std::size_t known = 0; known < m_text_count; ++known ) {
			const std::uint8_t* const other = m_texts.data( ) + at;

			if( *other == length && std::memcmp( other + 1, text, length ) == 0 ) {
				index = static_cast< std::uint8_t >( known );
				return true;
			}

			at += 1 + std::size_t{ *other };
		}

		// a new one, with room left for the inputs and this one.
		const std::size_t needed = at + 1 + length + ( m_count + 1 ) * input_bytes;

		if( m_text_count == max_count || needed > room )
			return false;

		m_texts[ at ] = static_cast< std::uint8_t >( length );
		std::memcpy( m_texts.data( ) + at + 1, text, length );
		m_text_bytes = at + 1 + length;
		index        = static_cast< std::uint8_t >( m_text_count++ );

		return true;
	}

	MessageWriter InputGroup::message( ) const noexcept {
		MessageWriter out = stamp::message( message_entity_inputs );
		out.text( m_map );
		out.u32( static_cast< std::uint32_t >( m_first_tick ) );

		out.byte( static_cast< std::uint8_t >( m_text_count ) );
		out.bytes( m_texts.data( ), m_text_bytes );

		out.byte( static_cast< std::uint8_t >( m_count ) );

		for( std::size_t index = 0; index < m_count; ++index ) {
			const input_t& input = m_inputs[ index ];
			out.u16( input.m_after );
			out.bytes( input.m_texts.data( ), input.m_texts.size( ) );
			out.byte( input.m_flags );
		}

		return out;
	}

	namespace {
		// one line of printable text, however a map or a script wrote it.
		std::string plain_text( const std::string& text ) {
			std::string plain;

			for( const char character : text ) {
				if( character == '\n' )
					plain += "\\n";
				else if( character == '\t' )
					plain += "\\t";
				else if( static_cast< unsigned char >( character ) >= ' ' )
					plain += character;
			}

			if( text.size( ) == InputGroup::max_text )
				plain += "[cut here]";

			return plain;
		}

		std::string parameter_text( unsigned kind, const std::string& text ) {
			switch( static_cast< parameter_t >( kind ) ) {
			case parameter_t::none:
				return "without a parameter";

			case parameter_t::text:
				return "with \"" + plain_text( text ) + "\"";

			case parameter_t::left_out:
				return "with a command that is left out";

			case parameter_t::other:
				break;
			}

			return "with a value that is no text";
		}

		bool read_texts( message_reader_t& reader, std::vector< std::string >& texts ) {
			std::uint8_t count{ };

			if( !reader.byte( count ) )
				return false;

			texts.resize( count );

			return std::all_of( texts.begin( ), texts.end( ),
			                    [ &reader ]( std::string& text ) { return reader.short_text( text ); } );
		}

		// "at tick <n> of <map>, <target> (<class>) got <input> with "<parameter>", set off by <who>".
		bool read_input( message_reader_t& reader, const std::string& map, std::uint32_t first_tick,
		                 const std::vector< std::string >& texts, std::string& line ) {
			std::uint16_t                 after{ };
			std::array< std::uint8_t, 4 > indices{ };
			std::uint8_t                  flags{ };

			if( !reader.bytes( &after, sizeof( after ) ) || !reader.bytes( indices.data( ), indices.size( ) ) ||
			    !reader.byte( flags ) )
				return false;

			if( *std::max_element( indices.begin( ), indices.end( ) ) >= texts.size( ) )
				return false;

			const std::string target = plain_text( texts[ indices[ 0 ] ] );
			const auto        tick   = static_cast< std::int32_t >( first_tick + after );

			line = "at tick " + std::to_string( tick ) + " of " + plain_text( map ) + ", ";
			line += ( target.empty( ) ? "unnamed" : target ) + " (" + plain_text( texts[ indices[ 1 ] ] ) + ") got ";
			line += plain_text( texts[ indices[ 2 ] ] ) + " " + parameter_text( flags & 0xfu, texts[ indices[ 3 ] ] );
			line += std::string{ ", set off by " } + actor_text( static_cast< actor_t >( flags >> 4 ) );

			return true;
		}

		bool inputs_entry( message_reader_t& reader, entry_t& entry ) {
			std::string                map;
			std::uint32_t              first_tick{ };
			std::vector< std::string > texts;
			std::uint8_t               count{ };

			if( !reader.text( map ) || !reader.u32( first_tick ) || !read_texts( reader, texts ) || !reader.byte( count ) )
				return false;

			for( std::uint8_t index = 0; index < count; ++index ) {
				std::string line;

				if( !read_input( reader, map, first_tick, texts, line ) )
					return false;

				entry.m_value += ( index ? "\n" : "" ) + line;
			}

			entry.m_name = "entity inputs";

			return true;
		}
	}

	// -- what is seen --

	namespace {
		// ", <part> seen" or ", <part> not seen (<why>)".
		std::string part_text( const char* part, const char* problem ) {
			const std::string text = std::string{ ", " } + part;
			return problem ? text + " not seen (" + problem + ")" : text + " seen";
		}

		const char* side_text( coop_role_t role ) noexcept {
			if( role == coop_role_t::none )
				return "single player";

			return role == coop_role_t::host ? "the host" : "a guest";
		}
	}

	MessageWriter gameplay_sight( const gameplay_sight_t& sight ) {
		const std::string text = side_text( sight.m_role ) + part_text( "entity inputs", sight.m_inputs ) +
		                         part_text( "portals", sight.m_portals ) + part_text( "crouch fly", sight.m_crouch_fly );

		return text_message( message_gameplay_sight, text.c_str( ) );
	}

	// -- a portal --

	namespace {
		const char* step_text( portal_step_t step ) noexcept {
			switch( step ) {
			case portal_step_t::there:
				return "there already";

			case portal_step_t::placed:
				return "placed by a shot";

			case portal_step_t::opened:
				return "opened without a shot";

			case portal_step_t::moved:
				return "moved without a shot";

			case portal_step_t::gone:
				break;
			}

			return "gone";
		}
	}

	// every digit a float has.
	MessageWriter portal( const seen_portal_t& portal ) noexcept {
		char text[ 240 ]{ };
		std::snprintf( text, sizeof( text ), "at tick %d: %s portal of %s, %s at %.9g %.9g %.9g; pair %u, entity %d",
		               static_cast< int >( portal.m_tick ), portal.m_orange ? "orange" : "blue",
		               actor_text( portal.m_player ), step_text( portal.m_step ),
		               static_cast< double >( portal.m_position.m_x ), static_cast< double >( portal.m_position.m_y ),
		               static_cast< double >( portal.m_position.m_z ), static_cast< unsigned >( portal.m_pair ),
		               static_cast< int >( portal.m_entity ) );

		return text_message( message_portal, text );
	}

	// -- crouch fly --

	namespace {
		const char* crouch_fly_text( const seen_crouch_fly_t& crouch_fly ) noexcept {
			switch( crouch_fly.m_state ) {
			case crouch_fly_t::on:
				return crouch_fly.m_changed ? "acquired" : "active already";

			case crouch_fly_t::off:
				return crouch_fly.m_changed ? "lost" : "not active";

			case crouch_fly_t::unknown:
				break;
			}

			return "unknown";
		}
	}

	MessageWriter crouch_fly( const seen_crouch_fly_t& crouch_fly ) noexcept {
		char text[ 96 ]{ };
		std::snprintf( text, sizeof( text ), "at tick %d: %s, %s", static_cast< int >( crouch_fly.m_tick ),
		               actor_text( crouch_fly.m_player ), crouch_fly_text( crouch_fly ) );

		return text_message( message_crouch_fly, text );
	}

	// -- a challenge mode run's finish --

	namespace {
		const char* finish_text( finish_source_t source ) noexcept {
			switch( source ) {
			case finish_source_t::flag:
				return "the client saw the end flags";

			case finish_source_t::result:
				return "the game's result message";

			case finish_source_t::partner:
				return "the partner's client said so";

			case finish_source_t::exit:
				return "worked out from the level's exit";

			case finish_source_t::unknown:
				break;
			}

			return "an unknown source";
		}
	}

	MessageWriter challenge_finish( const cm_finish_t& finish, std::int32_t tick ) noexcept {
		const char* const player = finish.m_player == actor_t::unknown ? "an unknown player" : actor_text( finish.m_player );

		char text[ 160 ]{ };
		std::snprintf( text, sizeof( text ), "at tick %d: by %s; %s", static_cast< int >( tick ), player,
		               finish_text( finish.m_source ) );

		return text_message( message_challenge_finish, text );
	}

	// -- an entity slot's serial --

	MessageWriter entity_serial( std::int32_t slot, std::int32_t serial, std::int32_t tick ) noexcept {
		char text[ 96 ]{ };
		std::snprintf( text, sizeof( text ), "after tick %d: slot %d has serial %d, as asked for",
		               static_cast< int >( tick ), static_cast< int >( slot ), static_cast< int >( serial ) );

		return text_message( message_entity_serial, text );
	}

	// -- reading --

	bool gameplay_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry ) {
		switch( type ) {
		case message_entity_inputs:
			return inputs_entry( reader, entry );

		case message_gameplay_sight:
			entry.m_name = "gameplay";
			break;

		case message_portal:
			entry.m_name = "portal";
			break;

		case message_crouch_fly:
			entry.m_name = "crouch fly";
			break;

		case message_challenge_finish:
			entry.m_name = "challenge finish";
			break;

		case message_entity_serial:
			entry.m_name = "entity serial";
			break;

		default:
			return false;
		}

		return reader.text( entry.m_value );
	}

	std::string gameplay_text( const report_t& report ) {
		const entry_t* const sight = find( report, message_gameplay_sight );

		if( !sight )
			return "not recorded";

		std::ptrdiff_t inputs{ };

		for( const entry_t& entry : report.m_entries ) {
			if( entry.m_type == message_entity_inputs )
				inputs += std::count( entry.m_value.begin( ), entry.m_value.end( ), '\n' ) + 1;
		}

		return sight->m_value + "; " + std::to_string( inputs ) + " entity inputs";
	}
}
