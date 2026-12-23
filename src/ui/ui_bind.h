#pragma once

#include "elements/number_steps.h"
#include "screen_input.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <utility>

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

		// an event that calls a method of the context with the event's arguments,
		// in their order, each as the method takes it: a std::int32_t, a
		// std::size_t (not negative) or a float, without which the method isn't
		// called; a const char* ("" when missing), a bool (false when missing) or a
		// std::optional< std::size_t > (empty when missing). a double, last, is a
		// control's steps (argument_steps: three arguments).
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
		static bool read( const char* const* arguments, std::size_t count, std::size_t index,
		                  std::int32_t& value ) noexcept {
			return argument_number( arguments, count, value, index );
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index,
		                  std::size_t& value ) noexcept {
			std::int32_t number{ };
			if( !argument_number( arguments, count, number, index ) || number < 0 )
				return false;

			value = static_cast< std::size_t >( number );
			return true;
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index,
		                  std::optional< std::size_t >& value ) noexcept {
			std::size_t number{ };
			if( read( arguments, count, index, number ) )
				value = number;

			return true;
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index, float& value ) noexcept {
			return argument_decimal( arguments, count, value, index );
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index,
		                  const char*& value ) noexcept {
			value = text_argument( arguments, count, index );
			return true;
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index, bool& value ) noexcept {
			std::int32_t number{ };
			value = argument_number( arguments, count, number, index ) && number != 0;
			return true;
		}

		static bool read( const char* const* arguments, std::size_t count, std::size_t index, double& steps ) noexcept {
			steps = argument_steps( arguments, count, index );
			return true;
		}

		template < typename Screen, typename Result, typename... Values >
		static void call( Result ( Screen::*method )( Values... ), void* context, const char* const* arguments,
		                  std::size_t count ) {
			call_with( method, *static_cast< Screen* >( context ), arguments, count,
			           std::index_sequence_for< Values... >{ } );
		}

		template < typename Screen, typename Result, typename... Values, std::size_t... Index >
		static void call_with( Result ( Screen::*method )( Values... ), Screen& screen,
		                       [[maybe_unused]] const char* const* arguments, [[maybe_unused]] std::size_t count,
		                       std::index_sequence< Index... > ) {
			[[maybe_unused]] std::tuple< Values... > values{ };
			if( ( read( arguments, count, Index, std::get< Index >( values ) ) && ... ) )
				( screen.*method )( std::get< Index >( values )... );
		}
	};
}
