#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// a coop run's gates (#962, docs/recorded_partner.md): the changes
// of the entities a partner's run may have waited for, read from a demo's
// entity updates (demo_entities.h). doors and airlock doors (an animated
// entity named "...door...": its sequence or playback rate), fizzlers (a
// named CTriggerPortalCleanser turned on or off), moving parts (a named
// CFuncMoveLinear or CBaseDoor), portals (placed or gone, and who fired
// them), and named bridge and funnel projectors and gel sprayers switched on
// or off (#1496). a demo has only what its player's client had in view. an entity
// that comes back into view is handed its class's baseline first, which the
// server's update doesn't override when the client kept the entity's own
// state: those values are passed over for an entity seen before. a change is
// a value that differs from the last one known, never the first one seen.
// read on a loader thread, never per frame.
namespace p2sr::demos {
	enum class gate_kind_t : std::uint8_t {
		door,
		fizzler,
		mover,
		portal,
		pickup,     // an object the other robot picked up (#965), from demo_carried.h; never a change
		catches,    // an object the player catches in flight (#1026), from demo_carried.h; never a change
		projector,  // a named CBaseProjector or CPropTractorBeamProjector (a bridge or a funnel) switched on or off
		sprayer,    // a named CPaintSprayer (a gel sprayer) switched on or off
	};

	enum class gate_prop_t : std::uint8_t {
		sequence,       // m_nSequence: a door's animation
		playback_rate,  // m_flPlaybackRate: a door's animation running (1) or held (0)
		disabled,       // m_bDisabled: a fizzler off (1) or on (0)
		movement,       // m_movementType: a moving part's
		activated,      // m_bActivated: a portal placed (1) or gone (0); placed again elsewhere is 1 again
		enabled,        // m_bEnabled: a projector on (1) or off (0)
		active,         // m_bActive: a gel sprayer on (1) or off (0)
	};
	inline constexpr std::size_t gate_prop_count{ 7 };

	// which demo of a coop run saw a change.
	inline constexpr std::uint8_t seen_by_blue{ 1u << 0 };
	inline constexpr std::uint8_t seen_by_orange{ 1u << 1 };
	// two demos' changes of the same entity to the same value this many
	// ticks apart are one (the guest's packets come every 3 or 4 ticks).
	inline constexpr std::int32_t gate_merge_ticks{ 30 };

	struct gate_change_t {
		std::int32_t m_tick;    // the server's tick of the packet that has it
		std::int32_t m_entity;  // its index (edict): the same in both demos of a run
		gate_kind_t  m_kind;
		gate_prop_t  m_prop;
		std::int64_t m_value;       // a float prop's rounded to a whole number
		char         m_name[ 96 ];  // its targetname; empty for a portal
		vector_t     m_position;    // where it was in the world then; zero when not known (EntityPlaces)
		vector_t     m_angles;      // a portal's facing in the world then (m_qAbsAngle); zero when not sent
		std::int32_t m_owner;       // a portal's: the player who fired it, 1 (blue) or 2 (orange); 0 when not known
		std::int32_t m_portal;      // a portal's: 1 or 2 (m_bIsPortal2)
		std::uint8_t m_seen;        // seen_by_blue, seen_by_orange
	};

	// a targetname with "door" in it (any case at its first letter): a
	// door's animated parts.
	bool names_door( const char* name ) noexcept;

	// the kind of gate an entity of a server class with a targetname is;
	// false for none.
	bool gate_kind( const char* class_name, const char* name, gate_kind_t& kind ) noexcept;

	// follows the entities' props through a demo's packets and gives each
	// gate's changes. the parts are fed by the reader (read_gate_changes) and
	// by the tests.
	class GateTracker {
	public:
		// a prop of an entity of a class, in the packet being read, maybe
		// from its class's baseline; a later value of the same prop in it
		// wins.
		void prop( std::int32_t entity, const char* class_name, const send_prop_t& prop, const prop_value_t& value, bool from_baseline );
		// the packet on a server tick is read: its changes go to changes.
		void packet( std::int32_t tick, std::uint8_t seen, std::vector< gate_change_t >& changes );

	private:
		struct entity_t;
		void add( std::int32_t index, const entity_t& entity, gate_kind_t kind, gate_prop_t prop, std::int64_t value, std::int32_t tick, std::uint8_t seen,
		          std::vector< gate_change_t >& changes ) const;

		struct entity_t {
			char         m_class[ 48 ]{ };
			char         m_name[ 96 ]{ };
			std::int32_t m_owner{ };
			std::int32_t m_portal{ 1 };
			std::int64_t m_values[ gate_prop_count ]{ };  // the last value of each gate_prop_t
			std::uint8_t m_known{ };                      // which of them are known
			std::int64_t m_pending[ gate_prop_count ]{ };
			std::uint8_t m_sent{ };      // which of them this packet sent
			bool         m_touched{ };   // by this packet
			bool         m_seen{ };      // in an earlier packet
			vector_t     m_angles{ };    // its m_qAbsAngle, a portal's facing
			vector_t     m_position{ };  // where it was after the last packet
			bool         m_placed{ };    // and that was known
		};
		std::unordered_map< std::int32_t, entity_t > m_entities;
		EntityPlaces                                 m_places;
		std::vector< std::int32_t >                  m_in_packet;  // the entities this packet touched
	};

	// a demo's gate changes in tick order, seen marked with seen (whose demo
	// it is). false when the demo's entities can't be read to the end
	// (changes then holds those read before).
	bool read_gate_changes( const std::uint8_t* bytes, std::size_t size, std::uint8_t seen, std::vector< gate_change_t >& changes );

	// the other demo's changes join changes: one of the same entity (index
	// and name), prop and value within gate_merge_ticks is the same change,
	// at the earlier tick, seen by both. in tick order.
	void merge_changes( std::vector< gate_change_t >& changes, const std::vector< gate_change_t >& other );

	// a gate of the run: one opening of something, from when it opened
	// until it closed again. the entities of one door (an airlock door's
	// four panels, the exit door's two halves) are one gate: those whose
	// names differ only after the last '-' (airlock_1-door1-...).
	struct gate_t {
		char         m_name[ 96 ];  // the door's (airlock_1-door1, @exit_door), the fizzler's, the moving part's; a portal's "blue portal 1"
		gate_kind_t  m_kind;
		std::int32_t m_open;      // the server's tick it opened: a door's first change, a fizzler off, a part moving, a portal placed
		std::int32_t m_close;     // and closed again; -1 when it stayed open
		vector_t     m_position;  // its middle at the opening: its entities' origins'
		vector_t     m_angles;    // a portal's facing at the opening (#1007); zero for the rest
		std::int32_t m_owner;     // a portal's: who fired it, 1 (blue) or 2 (orange); 0 for the rest
		std::int32_t m_portal;    // a portal's: 1 or 2 (m_bIsPortal2); 0 for the rest
		std::uint8_t m_seen;      // seen_by_blue, seen_by_orange: whose demos had its opening
		std::int32_t m_entity;    // the entity index in the run of its opening change (#1007, #1496)
		// the prop of its opening change and the values that prop had while
		// it was open (#1496), at most four: a door's m_nSequence, or its
		// m_flPlaybackRate when that opened it; a fizzler's m_bDisabled 1, a
		// mover's m_movementType, a portal's m_bActivated 1, a projector's
		// m_bEnabled 1, a sprayer's m_bActive 1.
		gate_prop_t  m_prop;
		std::int64_t m_values[ 4 ];
		std::int32_t m_value_count;
	};

	// the gates in a run's changes (merged or one demo's), in opening order.
	// a door's entities change in turn, so its first change opens it and
	// the next closes it; a fizzler is open while disabled, a portal while
	// placed, and a moving part opens each time it starts moving.
	std::vector< gate_t > gates_from( const std::vector< gate_change_t >& changes );

	// a gate's kind as a word: door, fizzler, mover, portal, projector, sprayer.
	const char* gate_kind_name( gate_kind_t kind ) noexcept;
}
