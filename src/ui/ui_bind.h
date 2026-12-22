#pragma once

#include "ui.h"

#include <cstddef>
#include <cstdint>

// binds a screen's values and events to its data model, one line each.
namespace p2sr {
	// stops binding at the first failure and remembers it in m_bound.
	struct model_binder_t {
		Ui&        m_ui;
		ui_model_t m_model;
		void*      m_context{ };  // what the events' callbacks get
		bool       m_bound{ true };

		void value( const char* name, bool& value ) {
			m_bound = m_bound && m_ui.bind_toggle( m_model, name, &value );
		}

		void value( const char* name, std::int32_t& value ) {
			m_bound = m_bound && m_ui.bind_integer( m_model, name, &value );
		}

		void value( const char* name, float& value ) {
			m_bound = m_bound && m_ui.bind_decimal( m_model, name, &value );
		}

		template < std::size_t Size >
		void value( const char* name, char ( &buffer )[ Size ] ) {
			m_bound = m_bound && m_ui.bind_text( m_model, name, buffer, Size );
		}

		template < std::size_t FieldCount, typename Row >
		void list( const char* name, const ui_field_t ( &fields )[ FieldCount ], const Row* rows,
		           const std::size_t& row_count ) {
			m_bound = m_bound && m_ui.bind_list( m_model, name, fields, FieldCount, rows, sizeof( Row ), &row_count );
		}

		void event( const char* name, ui_event_fn_t callback ) {
			m_bound = m_bound && m_ui.bind_event( m_model, name, callback, m_context );
		}

		// what binds itself, such as the run badge: its result counts too.
		void also( bool bound ) {
			m_bound = m_bound && bound;
		}
	};
}
