#pragma once

#include "screen_input.h"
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

		// an event that calls a method of the context: one without arguments, or
		// one that takes the event's first argument as a number and isn't called
		// without it.
		template < auto Method >
		void event( const char* name ) {
			event( name, &run< Method > );
		}

		// the callback event< Method > binds.
		template < auto Method >
		static void run( void* context, const char* const* arguments, std::size_t count ) {
			call( Method, context, arguments, count );
		}

		// what binds itself, such as the run badge: its result counts too.
		void also( bool bound ) {
			m_bound = m_bound && bound;
		}

	private:
		template < typename Screen, typename Result >
		static void call( Result ( Screen::*method )( ), void* context, const char* const*, std::size_t ) {
			( static_cast< Screen* >( context )->*method )( );
		}

		template < typename Screen, typename Result >
		static void call( Result ( Screen::*method )( std::int32_t ), void* context, const char* const* arguments,
		                  std::size_t count ) {
			std::int32_t number{ };
			if( argument_number( arguments, count, number ) )
				( static_cast< Screen* >( context )->*method )( number );
		}
	};
}
