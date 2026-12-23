#include "value_bind.h"

#include "screen_input.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <iterator>

namespace p2sr::settings {
	namespace {
		// the bar's choices, in the order it shows them.
		constexpr bind_kind_t kinds[]{ bind_kind_t::values, bind_kind_t::hold_second, bind_kind_t::hold_first };

		ValueBind& bar_of( void* context ) {
			return *static_cast< ValueBind* >( context );
		}
	}

	bool ValueBind::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		return ui.bind_toggle( model, "value_shown", &m_shown ) &&
		       ui.bind_text( model, "value_label", m_label, sizeof( m_label ) ) &&
		       ui.bind_text( model, "value_first", m_values[ 0 ], sizeof( m_values[ 0 ] ) ) &&
		       ui.bind_text( model, "value_second", m_values[ 1 ], sizeof( m_values[ 1 ] ) ) &&
		       ui.bind_text( model, "value_note", m_note, sizeof( m_note ) ) &&
		       ui.bind_integer( model, "value_kind", &m_kind_index ) &&
		       ui.bind_event(
		           model, "value_set",
		           []( void* context, const char* const* arguments, std::size_t count ) {
			           std::int32_t which{ };
			           if( argument_number( arguments, count, which ) && count > 1 )
				           bar_of( context ).set( which, arguments[ 1 ] );
		           },
		           this ) &&
		       ui.bind_event(
		           model, "value_pick",
		           []( void* context, const char* const* arguments, std::size_t count ) {
			           std::int32_t kind{ };
			           if( argument_number( arguments, count, kind ) )
				           bar_of( context ).pick( kind );
		           },
		           this ) &&
		       ui.bind_event(
		           model, "value_key",
		           []( void* context, const char* const*, std::size_t ) { bar_of( context ).choose_key( ); }, this ) &&
		       ui.bind_event(
		           model, "value_close",
		           []( void* context, const char* const*, std::size_t ) { bar_of( context ).close( ); }, this );
	}

	void ValueBind::open( const value_row_t& row, bind_kind_t kind ) {
		m_kind       = number_bind( kind ) ? kind : bind_kind_t::values;
		m_kind_index = 0;
		for( std::int32_t index = 0; index < static_cast< std::int32_t >( std::size( kinds ) ); ++index )
			m_kind_index = kinds[ index ] == m_kind ? index : m_kind_index;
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
		double value{ };
		if( !m_shown || which < 0 || which > 1 )
			return;

		// anything else leaves the field as it was.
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
		value_pair_t pair{ m_name, 0.0, 0.0 };
		if( !m_shown )
			return;
		if( !parse_decimal( m_values[ 0 ], pair.m_first ) || !parse_decimal( m_values[ 1 ], pair.m_second ) ||
		    pair.m_first == pair.m_second ) {
			copy_text( m_note, "Type two different values" );
			publish( );
			return;
		}

		// closed first: the key is taken on another page.
		close( );
		if( m_capture )
			m_capture( m_capture_context, setting_bind( m_kind, value_pair( pair ).c_str( ) ).c_str( ) );
	}

	void ValueBind::publish( ) {
		if( !m_ui || m_model == invalid_model )
			return;

		for( const char* name :
		     { "value_shown", "value_label", "value_first", "value_second", "value_note", "value_kind" } )
			m_ui->dirty( m_model, name );
	}
}
