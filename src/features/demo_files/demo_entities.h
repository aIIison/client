#pragma once

#include "demo_messages.h"
#include "demo_reader.h"
#include "dt_common.h"
#include "server/edict.h"
#include "server/entity_list.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// the entities in a demo's packets: one entity's networked values, or every entity's, followed through the demo. set
// up a DemoEntities with follow( ), then call walk_entity_packets( ). docs/re/coop.md ("A partner's
// pings, countdowns and taunts in its demo") has the layouts. for the files in this folder only; never per frame.
namespace p2sr::demos {
	// -- the server's send tables --

	struct send_prop_t {
		std::uint32_t m_type;   // a SendPropType
		std::uint32_t m_flags;  // SPROP_* bits
		std::uint32_t m_priority;
		std::string   m_name;
		std::string   m_table;  // a data table's, or an excluded prop's

		// a number's range, and the bits it is packed in.
		float         m_low;
		float         m_high;
		std::uint32_t m_bits;

		// an array's size, and what each value is read as: the prop before it in its table.
		std::uint32_t      m_elements;
		const send_prop_t* m_element;
	};

	struct send_table_t {
		std::string                m_name;
		std::vector< send_prop_t > m_props;
	};

	// -- the values --

	// a changed value of a followed entity: whole numbers in m_integer, a
	// float in m_float, a vector in m_vector (an xy one with z zero),
	// strings in m_text; arrays read as zero.
	struct prop_value_t {
		std::int64_t m_integer;
		float        m_float;
		vector_t     m_vector;
		char         m_text[ sdk::DT_MAX_STRING_BUFFERSIZE ];
	};

	// a vector prop sent as the offset in a cell, whose cell is sent apart
	// (an entity's m_vecOrigin with m_cellX, m_cellY and m_cellZ).
	bool cell_coded( const send_prop_t& prop ) noexcept;

	// a handle prop's entity index; -1 for none.
	std::int32_t handle_index( const prop_value_t& value ) noexcept;

	// -- places --

	// where a cell-coded origin is in the world: cell times the cell's
	// width (2 to the cell bits) from the world's corner, plus the offset in
	// it.
	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept;

	// an entity's origin as the packets send it: whole, or cell-coded (its
	// cell bits and three cells apart from the offset in the cell). it is from
	// the entity's parent when it has one: EntityPlaces has it in the world.
	struct entity_origin_t {
		// a prop that is part of the origin; false for any other.
		bool take( const send_prop_t& prop, const prop_value_t& value ) noexcept;

		// where the entity is, once every part of its origin was sent.
		bool position( vector_t& position ) const noexcept;

		// the cell it is in: two to the bits wide, one number per axis.
		std::int64_t m_cell_bits;
		std::int64_t m_cells[ 3 ];

		// the origin, or the offset in its cell when cell-coded.
		vector_t m_origin;

		// which parts were sent.
		std::uint8_t m_known;
		bool         m_cell_coded;
	};

	// where a demo's entities are in the world. one with a parent (moveparent) sends its origin and rotation from it,
	// so every entity's props are taken, not only those of the entities asked for. a portal sends its place in the
	// world too (m_ptOrigin).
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
		// demo_places.cpp: this class.

		struct place_t {
			// from its parent, when it has one.
			entity_origin_t m_origin{ };
			vector_t        m_angles{ };

			// what it hangs on; attached when to a point of its parent's model.
			std::int32_t m_parent{ -1 };
			bool         m_attached{ };

			// a portal's place in the world (m_ptOrigin), once it was sent.
			vector_t m_world{ };
			bool     m_in_world{ };
		};

		std::unordered_map< std::int32_t, place_t > m_places;
	};

	// -- following entities --

	// one changed prop of a followed entity.
	using prop_visit_fn_t = void ( * )( void* context, std::int32_t entity, const send_prop_t& prop,
	                                    const prop_value_t& value );

	// an entity left the client's view (deleted when gone for good).
	using entity_leave_fn_t = void ( * )( void* context, std::int32_t entity, bool deleted );

	// follows every entity instead of one.
	inline constexpr std::int32_t every_entity{ -2 };

	class DemoEntities {
	public:
		// -- setting up --

		// each change of one entity's props (every_entity: any entity's) is
		// handed to visit.
		void follow( std::int32_t entity, prop_visit_fn_t visit, void* context ) noexcept {
			m_followed = entity;
			m_visit    = visit;
			m_context  = context;
		}

		// each entity leaving the view (any entity's, followed or not) is
		// handed to leave, with follow( )'s context.
		void set_leave( entity_leave_fn_t leave ) noexcept {
			m_leave = leave;
		}

		// -- reading a demo's frames and messages --

		// the tables, or the baselines, when that is what a frame holds; false
		// when they can't be read.
		bool read_table_frame( const frame_t& frame );

		// the tables in a data tables frame's body; false when they can't be read.
		bool read_tables( const std::uint8_t* body, std::size_t size );

		// the instance baselines in a string tables frame's body: what an
		// entering entity of a class starts from, as the packets send only the
		// props that differ from it. false when the frame can't be read.
		bool read_string_tables( const std::uint8_t* body, std::size_t size );

		// a string table's creation or update in a packet or sign-on: a class
		// whose first entity comes during the run (a dropper's cube) has its
		// baseline added then. other tables' are passed by.
		void take_string_table( const net_message_t& message );

		// a packet entities message; false when it can't be read (the
		// entities after it then can't be either). an entering entity of a
		// class with a baseline is handed the baseline's props first.
		bool read_entities( const net_message_t& message );

		// a message as a reader of entities needs it: the server's tick goes into tick, a string table and a packet's
		// entities, once the tables are known, into this; other messages are passed by. false when it can't be read.
		bool take_message( const net_message_t& message, std::int32_t& tick );

		// -- what was read --

		bool tables_read( ) const noexcept {
			return !m_tables.empty( );
		}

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
		// demo_send_tables.cpp: the send tables and classes that say what an entity's values are.

		static bool valid( std::int32_t entity ) noexcept;

		// the classes after the tables; how many there are.
		std::uint32_t read_classes( message_bits_t& bits );

		// one table's strings, whose data is kept when they are the baselines'.
		void read_strings( message_bits_t& bits, bool baselines );
		void keep_baseline( const char* key, std::string data );
		void update_baselines( message_bits_t bits, std::uint32_t changes );

		// one entity of a packet.
		void read_leave( message_bits_t& bits, std::int32_t entity );
		bool read_update( message_bits_t& bits, std::int32_t entity );
		void visit_baseline( std::int32_t entity, std::uint32_t server_class );
		bool read_props( message_bits_t& bits, std::int32_t entity, std::uint32_t server_class, bool followed );

		// the tables, and where each is by its name.
		std::vector< send_table_t >                    m_tables;
		std::unordered_map< std::string, std::size_t > m_table_index;

		// each class's table, name and props in order (put so when first asked for).
		std::vector< std::size_t >                       m_class_tables;
		std::vector< std::string >                       m_class_names;
		std::uint32_t                                    m_class_bits{ };
		std::vector< std::vector< const send_prop_t* > > m_flat;
		std::vector< bool >                              m_flat_built;

		// the class of the entity in each index; -1 for none.
		std::vector< std::int32_t > m_entity_classes;

		// each class's baseline props, and the keys of their table by entry.
		std::unordered_map< std::uint32_t, std::string > m_baselines;
		std::vector< std::string >                       m_baseline_keys;

		// the string tables created so far, and the baselines' place among them.
		std::int32_t  m_string_tables{ };
		std::int32_t  m_baseline_table{ -1 };
		std::uint32_t m_baseline_entry_bits{ };

		// who is followed, and by whom.
		std::int32_t      m_followed{ -1 };
		prop_visit_fn_t   m_visit{ };
		entity_leave_fn_t m_leave{ };
		void*             m_context{ };
		bool              m_from_baseline{ };
	};

	// follow( )'s visit for a reading of m_entities with a tracker: m_tracker gets each change with its entity's class.
	template < typename Reading >
	void track_prop( void* context, std::int32_t entity, const send_prop_t& prop, const prop_value_t& value ) {
		auto&             reading    = *static_cast< Reading* >( context );
		const char* const class_name = reading.m_entities.entity_class( entity );

		reading.m_tracker.prop( entity, class_name ? class_name : "", prop, value, reading.m_entities.from_baseline( ) );
	}

	// -- the walk --

	// once a packet's entities are read, with the server's tick it holds.
	using entity_packet_fn_t = void ( * )( void* context, std::int32_t tick );

	// walks a demo's frames with entities, which follow( ) set up: its
	// tables, then each packet's entities, and packet after each. false when
	// the demo or its entities can't be read to the end.
	bool walk_entity_packets( const std::uint8_t* bytes, std::size_t size, DemoEntities& entities,
	                          entity_packet_fn_t packet, void* context );
}
