#pragma once

#include "demo_messages.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// the entities in a demo's packets (#856): the server's send tables, from the
// demo's data tables frame, and each packet's changed entities read with
// them, so one entity's networked values can be followed through the demo.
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

	// a changed value of a followed entity: whole numbers in m_integer,
	// strings in m_text, a float or a vector's parts in m_float; other kinds
	// read as zero.
	struct prop_value_t {
		std::int64_t m_integer;
		char         m_text[ 512 ];
		float        m_float[ 3 ];
	};

	using prop_visit_fn_t = void ( * )( void* context, const send_prop_t& prop, const prop_value_t& value );

	class DemoEntities {
	public:
		// the tables in a data tables frame's body; false when they can't be read.
		bool read_tables( const std::uint8_t* body, std::size_t size );

		bool has_tables( ) const noexcept {
			return !m_tables.empty( );
		}

		// each change of one entity's props is handed to visit.
		void follow( std::int32_t entity, prop_visit_fn_t visit, void* context ) noexcept {
			m_followed = entity;
			m_visit    = visit;
			m_context  = context;
		}

		// a packet entities message; false when it can't be read (the
		// entities after it then can't be either).
		bool read_entities( const net_message_t& message );

		// a class's props in the order the server sends them; null for an
		// unknown class or tables that don't fit together.
		const std::vector< const send_prop_t* >* flat_props( std::uint32_t server_class );

	private:
		bool read_props( message_bits_t& bits, std::uint32_t server_class, bool followed );

		std::vector< send_table_t >                      m_tables;
		std::unordered_map< std::string, std::size_t >   m_table_index;
		std::vector< std::size_t >                       m_class_tables;  // each class's table
		std::uint32_t                                    m_class_bits{ };
		std::vector< std::vector< const send_prop_t* > > m_flat;
		std::vector< bool >                              m_flat_built;
		std::vector< std::int32_t >                      m_entity_classes;
		std::int32_t                                     m_followed{ -1 };
		prop_visit_fn_t                                  m_visit{ };
		void*                                            m_context{ };
	};
}
