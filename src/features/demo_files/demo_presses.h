#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// the buttons of a coop run going down and up, read from a demo's entity
// updates: each button's animation (m_nSequence) leaving the one it rests in,
// and coming back to it. call read_presses( ); recorded_partner decides which
// of them the partner pressed. on a loader thread, never per frame.
namespace p2sr::demos {
	// how a button is pressed.
	enum class press_kind_t : std::uint8_t {
		touch,  // a floor button (CPropFloorButton, also on walls): stood on or touched
		use,    // a pedestal or wall button (CBaseAnimating or CDynamicProp): the player's use
	};

	struct press_change_t {
		std::int32_t m_tick;    // the server's tick of the packet that has it
		std::int32_t m_entity;  // its index (edict): the same in both demos of a run
		press_kind_t m_kind;
		bool         m_down;        // pressed; false for back up
		char         m_name[ 96 ];  // its targetname
		vector_t     m_position;    // where it was in the world then; zero when not known (EntityPlaces)
	};

	// the kind of button an entity of a server class is; false for none
	// (doors and every other class). an unnamed one counts too
	// (Vault Entrance's sprayer buttons), told apart by where it is.
	bool press_kind( const char* class_name, const char* name, press_kind_t& kind ) noexcept;

	// follows the buttons' animations through a demo's packets. the parts
	// are fed by the reader (read_presses) and by the tests.
	class PressTracker {
	public:
		// a prop of an entity of a class, in the packet being read. one from its
		// class's baseline is passed over for an entity seen before, as for the gates.
		void prop( std::int32_t entity, const char* class_name, const send_prop_t& prop, const prop_value_t& value,
		           bool from_baseline );

		// the packet on a server tick is read: its changes go to changes.
		void packet( std::int32_t tick, std::vector< press_change_t >& changes );

	private:
		struct entity_t {
			char m_class[ 48 ]{ };
			char m_name[ 96 ]{ };

			// the animation it was first seen in, and whether that is known.
			std::int64_t m_rest{ };
			bool         m_known{ };

			// the one this packet sent, if any.
			std::int64_t m_pending{ };
			bool         m_sent{ };

			bool m_down{ };     // away from m_rest
			bool m_touched{ };  // by this packet
			bool m_seen{ };     // in an earlier packet

			// how many times its animation was started, modulo 8: this packet's, and as of the last.
			std::int64_t m_started{ };
			std::int64_t m_started_before{ -1 };
		};

		// what a packet did to one button.
		void        take_animation( std::int32_t index, entity_t& entity, std::int32_t tick,
		                            std::vector< press_change_t >& changes );
		static bool pressed_between( const entity_t& entity ) noexcept;

		// a button went down or up on tick; one that isn't a press changes nothing.
		void change( std::int32_t index, bool down, std::int32_t tick, std::vector< press_change_t >& changes );

		std::unordered_map< std::int32_t, entity_t > m_entities;
		EntityPlaces                                 m_places;
		std::vector< std::int32_t >                  m_in_packet;  // the entities this packet touched
	};

	// a demo's button changes in tick order. false when the demo's entities
	// can't be read to the end (changes then holds those read before).
	bool read_presses( const std::uint8_t* bytes, std::size_t size, std::vector< press_change_t >& changes );
}
