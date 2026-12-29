#pragma once

#include "bridge/gameplay_watch.h"
#include "stamp_format.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the messages of what happens in the level: the inputs its entities get, the portals, crouch fly, a challenge mode run's
// finish and an entity slot's asked-for serial.
namespace p2sr::demos::stamp {
	struct message_reader_t;

	// -- entity inputs --

	// the inputs of about a second, for one message: each text once, and seven bytes for an input.
	class InputGroup {
	public:
		// the most bytes of a text. one that fills them is the start of a longer one.
		static constexpr std::size_t max_text{ 255 };

		// false when it has no room for it, or the input is of another level or of a time that doesn't follow: the group
		// goes out first. an empty one takes any input.
		bool add( const seen_input_t& input ) noexcept;

		MessageWriter message( ) const noexcept;

		bool empty( ) const noexcept {
			return m_count == 0;
		}

		// the game tick of its first input.
		std::int32_t first_tick( ) const noexcept {
			return m_first_tick;
		}

		void clear( ) noexcept {
			m_count      = 0;
			m_text_count = 0;
			m_text_bytes = 0;
		}

	private:
		// a message's texts and inputs share what its head leaves: the client's name and type, the map, the first tick and
		// two counts.
		static constexpr std::size_t input_bytes{ 7 };
		static constexpr std::size_t room{ max_message - 24 - max_map_name };
		static constexpr std::size_t max_count{ 255 };

		struct input_t {
			std::uint16_t                 m_after;     // ticks since the first one
			std::array< std::uint8_t, 4 > m_texts{ };  // target, class, input and parameter
			std::uint8_t                  m_flags;     // the parameter's kind, and in the bits from 4 on who set it off
		};

		bool put_text( const char* text, std::uint8_t& index ) noexcept;

		char                             m_map[ max_map_name ]{ };
		std::int32_t                     m_first_tick{ };
		std::array< input_t, max_count > m_inputs{ };
		std::size_t                      m_count{ };

		// a length byte before each text.
		std::array< std::uint8_t, room > m_texts{ };
		std::size_t                      m_text_count{ };
		std::size_t                      m_text_bytes{ };
	};

	// -- the others, all text --

	// what the client sees of the level, and what it doesn't.
	MessageWriter gameplay_sight( const gameplay_sight_t& sight );

	MessageWriter portal( const seen_portal_t& portal ) noexcept;
	MessageWriter crouch_fly( const seen_crouch_fly_t& crouch_fly ) noexcept;
	MessageWriter challenge_finish( const cm_finish_t& finish, std::int32_t tick ) noexcept;

	// a slot of the server's entity list has the serial that the player asked for. tick: the game's last one.
	MessageWriter entity_serial( std::int32_t slot, std::int32_t serial, std::int32_t tick ) noexcept;

	// -- reading --

	// one of the messages above, after its type byte. false for another type, or one that doesn't read. the inputs are a
	// line each in the entry's value.
	bool gameplay_entry( std::uint8_t type, message_reader_t& reader, entry_t& entry );

	// what the client saw of the level, and how much there was.
	std::string gameplay_text( const report_t& report );
}
