#include "number_row.h"

#include "elements/number_steps.h"
#include "settings/row_steps.h"
#include "settings/setting_binds.h"
#include "text.h"

#include <algorithm>

namespace p2sr::practice {
	namespace {
		const ui_field_t row_fields[]{
		    { "id", ui_value_t::integer, offsetof( card_row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( card_row_t, m_value ), sizeof( card_row_t::m_value ) },
		    { "number", ui_value_t::decimal, offsetof( card_row_t, m_number ), 0 },
		    { "minimum", ui_value_t::decimal, offsetof( card_row_t, m_minimum ), 0 },
		    { "maximum", ui_value_t::decimal, offsetof( card_row_t, m_maximum ), 0 },
		    { "along", ui_value_t::decimal, offsetof( card_row_t, m_along ), 0 },
		    { "slider", ui_value_t::toggle, offsetof( card_row_t, m_slider ), 0 },
		    { "locked", ui_value_t::toggle, offsetof( card_row_t, m_locked ), 0 },
		};

		constexpr std::size_t one_row{ 1 };
	}

	void bind_card_row( model_binder_t& bind, const char* name, const card_row_t& row ) {
		bind.list( name, row_fields, &row, one_row );
	}

	void NumberRow::follow( Config* config, const char* setting, std::int32_t id ) noexcept {
		m_config   = config;
		m_setting  = setting;
		m_row      = { };
		m_row.m_id = id;

		// - and + beside the field: a slider wouldn't stay under the mouse on a tilted panel.
		m_row.m_slider = false;
	}

	bool NumberRow::read( ) {
		const setting_id_t    setting = m_config ? m_config->find( m_setting ) : invalid_setting;
		const setting_info_t* info    = m_config ? m_config->info( setting ) : nullptr;
		if( !info )
			return false;

		const double value = m_config->decimal( setting );
		copy_text( m_row.m_value, settings::value_text( value ).c_str( ) );

		m_row.m_number  = static_cast< float >( value );
		m_row.m_minimum = static_cast< float >( info->m_minimum );
		m_row.m_maximum = static_cast< float >( info->m_maximum );
		m_row.m_along   = static_cast< float >(
            slider_place( value, settings::row_steps( m_setting ), info->m_minimum, info->m_maximum ) );

		return true;
	}

	void NumberRow::set( double value ) {
		if( !read( ) )
			return;

		const double kept = std::clamp( value, static_cast< double >( m_row.m_minimum ),
		                                static_cast< double >( m_row.m_maximum ) );
		m_config->set_decimal( m_config->find( m_setting ), static_cast< float >( kept ) );
		read( );
	}

	void NumberRow::type( const char* text ) {
		double value = m_row.m_number;
		parse_decimal( text, value );
		set( value );
	}

	void NumberRow::press( control_steps_t steps ) {
		set( step_number( m_row.m_number, steps.m_count, settings::row_steps( m_setting ), m_row.m_minimum,
		                  m_row.m_maximum, finest_decimal ) );
	}

	void NumberRow::slide( float place ) {
		set(
		    slider_value( place, settings::row_steps( m_setting ), m_row.m_minimum, m_row.m_maximum, finest_decimal ) );
	}
}
