#pragma once

#include "demo_messages.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// the entities in a demo's packets (#856): the server's send tables, from the
// demo's data tables frame, and each packet's changed entities read with
// them, so one entity's networked values, or every entity's (#914), can be
// followed through the demo.
// docs/re/coop.md ("A coop demo's entities") has the layouts. for the files
// in this folder only; never on the game thread's frame path.
namespace p2sr::demos {
	enum send_prop_type_t : std::uint32_t {
		prop_int        = 0,
		prop_float      = 1,
		prop_vector     = 2,
		prop_vector_xy  = 3,
		prop_string     = 4,
		prop_array      = 5,
		prop_data_table = 6,
		prop_int64      = 7,
	};

	struct send_prop_t {
		std::uint32_t      m_type;
		std::uint32_t      m_flags;
		std::uint32_t      m_priority;
		std::string        m_name;
		std::string        m_table;  // a data table's, or an excluded prop's
		float              m_low;
		float              m_high;
		std::uint32_t      m_bits;
		std::uint32_t      m_elements;  // an array's
		const send_prop_t* m_element;   // an array's: the prop before it in its table
	};

	struct send_table_t {
		std::string                m_name;
		std::vector< send_prop_t > m_props;
	};

	// a changed value of a followed entity: whole numbers in m_integer, a
	// float in m_float, a vector in m_vector (an xy one with z zero),
	// strings in m_text; arrays read as zero.
	struct prop_value_t {
		std::int64_t m_integer;
		float        m_float;
		vector_t     m_vector;
		char         m_text[ 512 ];
	};

	// a vector prop sent as the offset in a cell, whose cell is sent apart
	// (an entity's m_vecOrigin with m_cellX, m_cellY and m_cellZ).
	bool cell_coded( const send_prop_t& prop ) noexcept;

	// a networked entity handle's index and the handle of none (11 index
	// bits and 10 serial bits).
	inline constexpr std::uint32_t handle_index_mask{ 0x7ff };
	inline constexpr std::uint32_t no_handle{ 0x1fffff };
	// a handle prop's entity index; -1 for none.
	std::int32_t handle_index( const prop_value_t& value ) noexcept;
	// cell coordinates count from the world's corner, this far from its middle.
	inline constexpr float cell_origin{ 16384.0f };

	// where a cell-coded origin is in the world: cell times the cell's
	// width (2 to the cell bits) from the world's corner, plus the offset in
	// it.
	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept;

	// an entity's origin as the packets send it: whole, or cell-coded (its
	// cell bits and three cells apart from the offset in the cell). it is from
	// the entity's parent when it has one: EntityPlaces has it in the world.
	struct entity_origin_t {
		std::int64_t m_cell_bits;
		std::int64_t m_cells[ 3 ];
		vector_t     m_origin;  // the offset in its cell when cell-coded
		std::uint8_t m_known;   // which parts were sent
		bool         m_cell_coded;

		// a prop that is part of the origin; false for any other.
		bool take( const send_prop_t& prop, const prop_value_t& value ) noexcept;
		// where the entity is, once every part of its origin was sent.
		bool position( vector_t& position ) const noexcept;
	};

	// where a demo's entities are in the world (#1573). one with a parent
	// (moveparent) sends its origin and rotation from it, so every entity's
	// props are taken, not only those of the entities asked for. a portal
	// sends its place in the world too (m_ptOrigin, #1570).
	class EntityPlaces {
	public:
		// a prop that is part of an entity's place; false for any other.
		bool take( std::int32_t entity, const send_prop_t& prop, const prop_value_t& value );
		// where the entity is in the world now. false while a part of it
		// wasn't sent, and for one on a model's attachment (or whose parent
		// is): where that is only the model's animation says, not the demo.
		bool position( std::int32_t entity, vector_t& position ) const;
		// the entity is gone, or another one took its index.
		void forget( std::int32_t entity );

	private:
		struct place_t {
			entity_origin_t m_origin{ };
			vector_t        m_angles{ };
			std::int32_t    m_parent{ -1 };
			bool            m_attached{ };  // to an attachment of its parent's model
			vector_t        m_world{ };     // a portal's m_ptOrigin
			bool            m_in_world{ };  // and that was sent
		};
		std::unordered_map< std::int32_t, place_t > m_places;
	};

	using prop_visit_fn_t = void ( * )( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value );
	// an entity left the client's view (deleted when gone for good).
	using entity_leave_fn_t = void ( * )( void* context, std::int32_t entity, bool deleted );

	// follows every entity instead of one.
	inline constexpr std::int32_t every_entity{ -2 };

	class DemoEntities {
	public:
		// the tables in a data tables frame's body; false when they can't be read.
		bool read_tables( const std::uint8_t* body, std::size_t size );

		bool has_tables( ) const noexcept {
			return !m_tables.empty( );
		}

		// each change of one entity's props (every_entity: any entity's) is
		// handed to visit.
		void follow( std::int32_t entity, prop_visit_fn_t visit, void* context ) noexcept {
			m_followed = entity;
			m_visit    = visit;
			m_context  = context;
		}

		// each entity leaving the view (any entity's, followed or not) is
		// handed to leave, with follow( )'s context.
		void on_leave( entity_leave_fn_t leave ) noexcept {
			m_leave = leave;
		}

		// the instance baselines in a string tables frame's body (its
		// instancebaseline table): what an entering entity of a class starts
		// from, as the packets send only the props that differ from it.
		// false when the frame can't be read.
		bool read_string_tables( const std::uint8_t* body, std::size_t size );
		// a string table's creation or update in a packet or sign-on (#1009):
		// a class whose first entity comes during the run (a dropper's cube)
		// has its baseline added to the instancebaseline table then, after
		// the string tables frame. other tables' are passed by.
		void take_string_table( const net_message_t& message );

		// a packet entities message; false when it can't be read (the
		// entities after it then can't be either). an entering entity of a
		// class with a baseline is handed the baseline's props first.
		bool read_entities( const net_message_t& message );

		// a class's props in the order the server sends them; null for an
		// unknown class or tables that don't fit together.
		const std::vector< const send_prop_t* >* flat_props( std::uint32_t server_class );

		// the server class's name (CPortal_Player) of the entity in an
		// index, as the packets read so far left it; null for none.
		const char* entity_class( std::int32_t entity ) const noexcept;

		// while visit is handed an entering entity's class baseline: its
		// values may be stale for one seen before, whose update the server
		// sends against the last state the client kept of it instead.
		bool from_baseline( ) const noexcept {
			return m_from_baseline;
		}

	private:
		bool read_props( message_bits_t& bits, std::int32_t entity, std::uint32_t server_class, bool followed );

		std::vector< send_table_t >                      m_tables;
		std::unordered_map< std::string, std::size_t >   m_table_index;
		std::vector< std::size_t >                       m_class_tables;  // each class's table
		std::vector< std::string >                       m_class_names;
		std::uint32_t                                    m_class_bits{ };
		std::vector< std::vector< const send_prop_t* > > m_flat;
		std::vector< bool >                              m_flat_built;
		std::vector< std::int32_t >                      m_entity_classes;
		std::unordered_map< std::uint32_t, std::string > m_baselines;             // each class's baseline props
		std::vector< std::string >                       m_baseline_keys;         // the instancebaseline table's, by entry
		std::int32_t                                     m_string_tables{ };      // created so far
		std::int32_t                                     m_baseline_table{ -1 };  // the instancebaseline table's place among them
		std::uint32_t                                    m_baseline_entry_bits{ };
		std::int32_t                                     m_followed{ -1 };
		prop_visit_fn_t                                  m_visit{ };
		entity_leave_fn_t                                m_leave{ };
		void*                                            m_context{ };
		bool                                             m_from_baseline{ };
	};

	// once a packet's entities are read, with the server's tick it holds.
	using entity_packet_fn_t = void ( * )( void* context, std::int32_t tick );

	// walks a demo's frames with entities, which follow( ) set up: its
	// tables, then each packet's entities, and packet after each. false when
	// the demo or its entities can't be read to the end.
	bool walk_entity_packets( const std::uint8_t* bytes, std::size_t size, DemoEntities& entities, entity_packet_fn_t packet, void* context );
}
