#include "value_bind.h"

#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"

#include <cmath>
#include <cstdio>
#include <iterator>

// the bar that gives a number a key with two values.
namespace p2sr::settings {
	namespace {
		// the bar's choices, in the order it shows them.
		constexpr bind_kind_t kinds[]{ bind_kind_t::values, bind_kind_t::hold_second, bind_kind_t::hold_first };
	}

	// its place in the page's model.
	bool ValueBind::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		model_binder_t bind{ ui, model, this };
		bind.value( "value_shown", m_shown );
		bind.value( "value_label", m_label );
		bind.value( "value_first", m_values[ 0 ] );
		bind.value( "value_second", m_values[ 1 ] );
		bind.value( "value_note", m_note );
		bind.value( "value_kind", m_kind_index );
		bind.event< &ValueBind::set >( "value_set" );
		bind.event< &ValueBind::pick >( "value_pick" );
		bind.event< &ValueBind::choose_key >( "value_key" );
		bind.event< &ValueBind::close >( "value_close" );

		return bind.m_bound;
	}

	void ValueBind::open( const value_row_t& row, bind_kind_t kind ) {
		// the key does what the number's bind did, or toggles.
		m_kind       = number_bind( kind ) ? kind : bind_kind_t::values;
		m_kind_index = 0;

		for( std::int32_t index = 0; index < static_cast< std::int32_t >( std::size( kinds ) ); ++index )
			m_kind_index = kinds[ index ] == m_kind ? index : m_kind_index;

		// the row, with its value now as the first one.
		m_name    = row.m_name;
		m_minimum = row.m_minimum;
		m_maximum = row.m_maximum;
		m_whole   = row.m_whole;
		m_shown   = true;
		copy_text( m_label, row.m_label );
		copy_text( m_values[ 0 ], value_text( row.m_value ) );
		m_values[ 1 ][ 0 ] = '\0';

		std::snprintf( m_note, sizeof( m_note ), "%s to %s", value_text( m_minimum ).c_str( ),
		               value_text( m_maximum ).c_str( ) );
		publish( );
	}

	void ValueBind::close( ) {
		if( !m_shown )
			return;

		m_shown = false;
		publish( );
	}

	void ValueBind::set( std::int32_t which, const char* text ) {
		if( !m_shown || which < 0 || which > 1 )
			return;

		// a number in the range; anything else leaves the field as it was.
		double value{ };
		if( parse_decimal( text, value ) && value >= m_minimum && value <= m_maximum )
			copy_text( m_values[ which ], value_text( m_whole ? std::round( value ) : value ) );

		publish( );
	}

	void ValueBind::pick( std::int32_t kind ) {
		if( !m_shown || kind < 0 || kind >= static_cast< std::int32_t >( std::size( kinds ) ) )
			return;

		m_kind       = kinds[ kind ];
		m_kind_index = kind;
		publish( );
	}

	void ValueBind::choose_key( ) {
		if( !m_shown )
			return;

		// two different values?
		value_pair_t pair{ m_name, 0.0, 0.0 };
		const bool   numbers = parse_decimal( m_values[ 0 ], pair.m_first ) &&
		                     parse_decimal( m_values[ 1 ], pair.m_second );
		if( !numbers || pair.m_first == pair.m_second ) {
			copy_text( m_note, "Type two different values" );
			publish( );

			return;
		}

		// closed first: the key is taken on another page.
		close( );
		if( !m_capture )
			return;

		const std::string command = setting_bind( m_kind, value_pair( pair ).c_str( ) );
		m_capture( m_capture_context, command.c_str( ) );
	}

	void ValueBind::publish( ) {
		if( !m_ui || m_model == invalid_model )
			return;

		constexpr const char* names[]{ "value_shown",  "value_label", "value_first",
		                               "value_second", "value_note",  "value_kind" };
		for( const char* name : names )
			m_ui->dirty( m_model, name );
	}
}
