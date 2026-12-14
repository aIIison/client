#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// the buttons of a coop run going down and up (#1004), read from a demo's
// entity updates (demo_entities.h): each named button's animation
// (m_nSequence) leaving the one it rests in, and coming back to it. a
// floor button (CPropFloorButton, also on walls) is pressed by touch; a
// pedestal or wall button (prop_button and the like, CBaseAnimating or
// CDynamicProp) by use. which of them the partner's run pressed is decided
// by recorded_partner (outcomes_from). doors are gates, never buttons
// (names_door). an entity that comes back into view is handed its class's
// baseline first: those values are passed over for an entity seen before,
// as for the gates. read on a loader thread, never per frame.
namespace p2sr::demos {
	// how a button is pressed.
	enum class press_kind_t : std::uint8_t {
		touch,  // a floor button: stood on or touched
		use,    // the player's use
	};

	struct press_change_t {
		std::int32_t m_tick;    // the server's tick of the packet that has it
		std::int32_t m_entity;  // its index (edict): the same in both demos of a run
		press_kind_t m_kind;
		bool         m_down;        // pressed; false for back up
		char         m_name[ 96 ];  // its targetname
		vector_t     m_position;    // where it was then; zero when not sent
	};

	// the kind of button an entity of a server class with a targetname is;
	// false for none (doors, unnamed entities and every other class).
	// unnamed: an entity without a name counts too (#1146), told apart by
	// where it is.
	bool press_kind( const char* class_name, const char* name, press_kind_t& kind, bool unnamed = false ) noexcept;

	// follows the buttons' animations through a demo's packets. the parts
	// are fed by the reader (read_presses) and by the tests.
	class PressTracker {
	public:
		explicit PressTracker( bool unnamed = false ) noexcept
		    : m_unnamed( unnamed ) {
		}

		void prop( std::int32_t entity, const char* class_name, const send_prop_t& prop, const prop_value_t& value, bool from_baseline );
		// the packet on a server tick is read: its changes go to changes.
		void packet( std::int32_t tick, std::vector< press_change_t >& changes );

	private:
		struct entity_t {
			char            m_class[ 48 ]{ };
			char            m_name[ 96 ]{ };
			entity_origin_t m_origin{ };
			std::int64_t    m_rest{ };     // the animation it was first seen in
			std::int64_t    m_pending{ };  // this packet's
			bool            m_known{ };    // m_rest is
			bool            m_sent{ };     // this packet sent one
			bool            m_down{ };     // away from m_rest
			bool            m_touched{ };  // by this packet
			bool            m_seen{ };     // in an earlier packet
		};
		std::unordered_map< std::int32_t, entity_t > m_entities;
		std::vector< std::int32_t >                  m_in_packet;
		bool                                         m_unnamed{ };
	};

	// a demo's button changes in tick order. false when the demo's entities
	// can't be read to the end (changes then holds those read before).
	// unnamed: unnamed buttons' too (press_kind).
	bool read_presses( const std::uint8_t* bytes, std::size_t size, std::vector< press_change_t >& changes, bool unnamed = false );
}
