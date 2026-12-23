#pragma once

#include "demo_entities.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

// a coop run's gates (docs/recorded_partner.md): the entities a partner's run
// may have waited for, as each player's demo had them in view. call
// read_gate_changes( ) for each demo, merge_changes( ), then gates_from( ). on
// a loader thread, never per frame.
namespace p2sr::demos {
	enum class gate_kind_t : std::uint8_t {
		door,       // an animated entity named "...door...", an airlock's too: its sequence or playback rate
		fizzler,    // a named CTriggerPortalCleanser turned on or off
		mover,      // a named CFuncMoveLinear or CBaseDoor
		portal,     // placed or gone, and who fired it
		pickup,     // an object the other robot picked up, from demo_carried.h; never a change
		catches,    // an object the player catches in flight, from demo_carried.h; never a change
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

	// a value that differs from the last one known, never the first one seen.
	struct gate_change_t {
		std::int32_t m_tick;    // the server's tick of the packet that has it
		std::int32_t m_entity;  // its index (edict): the same in both demos of a run

		// what changed; a float prop's value rounded to a whole number.
		gate_kind_t  m_kind;
		gate_prop_t  m_prop;
		std::int64_t m_value;

		char     m_name[ 96 ];  // its targetname; empty for a portal
		vector_t m_position;    // where it was in the world then; zero when not known (EntityPlaces)

		// a portal's: its facing in the world then (m_qAbsAngle; zero when not
		// sent), the player who fired it, 1 (blue) or 2 (orange; 0 when not
		// known), and which it is, 1 or 2 (m_bIsPortal2).
		vector_t     m_angles;
		std::int32_t m_owner;
		std::int32_t m_portal;

		std::uint8_t m_seen;  // seen_by_blue, seen_by_orange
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
		// a prop of an entity of a class, in the packet being read; a later
		// value of the same prop in it wins. one from its class's baseline is
		// passed over for an entity seen before: it kept its own state.
		void prop( std::int32_t entity, const char* class_name, const send_prop_t& prop, const prop_value_t& value,
		           bool from_baseline );

		// the packet on a server tick is read: its changes go to changes.
		void packet( std::int32_t tick, std::uint8_t seen, std::vector< gate_change_t >& changes );

	private:
		struct entity_t {
			char         m_class[ 48 ]{ };
			char         m_name[ 96 ]{ };
			std::int32_t m_owner{ };
			std::int32_t m_portal{ 1 };
			vector_t     m_angles{ };  // its m_qAbsAngle, a portal's facing

			// the kind of gate it was at the last packet's end, when it is one.
			gate_kind_t m_kind{ };
			bool        m_gate{ };

			// the last value of each gate_prop_t, and which of them are known.
			std::int64_t m_values[ gate_prop_count ]{ };
			std::uint8_t m_known{ };

			// those this packet sent.
			std::int64_t m_pending[ gate_prop_count ]{ };
			std::uint8_t m_sent{ };

			// touched by this packet, and seen in an earlier one.
			bool m_touched{ };
			bool m_seen{ };

			// where it was after the last packet, when that was known.
			vector_t m_position{ };
			bool     m_placed{ };
		};

		// the packet whose changes are looked for, and where they go.
		struct packet_t {
			std::int32_t                  m_tick;
			std::uint8_t                  m_seen;
			std::vector< gate_change_t >* m_changes;
		};

		void take_props( const packet_t& packet, std::int32_t index, entity_t& entity ) const;
		void take_place( const packet_t& packet, std::int32_t index, entity_t& entity ) const;
		void add( const packet_t& packet, std::int32_t index, const entity_t& entity, gate_prop_t prop,
		          std::int64_t value ) const;

		static bool stayed_up( const entity_t& entity ) noexcept;

		std::unordered_map< std::int32_t, entity_t > m_entities;
		EntityPlaces                                 m_places;
		std::vector< std::int32_t >                  m_in_packet;  // the entities this packet touched
	};

	// a demo's gate changes in tick order, seen marked with seen (whose demo
	// it is). false when the demo's entities can't be read to the end
	// (changes then holds those read before).
	bool read_gate_changes( const std::uint8_t* bytes, std::size_t size, std::uint8_t seen,
	                        std::vector< gate_change_t >& changes );

	// the other demo's changes join changes: one of the same entity (index
	// and name), prop and value within gate_merge_ticks is the same change,
	// at the earlier tick, seen by both. in tick order.
	void merge_changes( std::vector< gate_change_t >& changes, const std::vector< gate_change_t >& other );

	// a gate of the run: one opening of something, from when it opened
	// until it closed again. the entities of one door (an airlock door's
	// four panels, the exit door's two halves) are one gate: those whose
	// names differ only after the last '-' (airlock_1-door1-...).
	struct gate_t {
		// the door's (airlock_1-door1, @exit_door), the fizzler's, the moving part's; a portal's "blue portal 1".
		char        m_name[ 96 ];
		gate_kind_t m_kind;

		// the server's ticks: it opened (a door's first change, a fizzler off, a
		// part moving, a portal placed), and closed again (-1 when it stayed open).
		std::int32_t m_open;
		std::int32_t m_close;

		// its middle at the opening: its entities' origins'.
		vector_t m_position;

		// a portal's, as in gate_change_t; zero for the rest.
		vector_t     m_angles;
		std::int32_t m_owner;
		std::int32_t m_portal;

		// whose demos had its opening (seen_by_blue, seen_by_orange), and that change's entity.
		std::uint8_t m_seen;
		std::int32_t m_entity;

		// the prop of its opening change and the values that prop had while it
		// was open, at most four: a door's animations, or its playback rate when
		// that opened it; for most others just the one that means open.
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
