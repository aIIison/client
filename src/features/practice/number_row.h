#pragma once

#include "config.h"
#include "ui_bind.h"

#include <cstddef>
#include <cstdint>

// a number setting on the Practice screen's card, as the theme's p2sr-number-field template shows and changes it.
namespace p2sr::practice {
	// a row as the theme's number and dropdown templates bind it.
	struct card_row_t {
		std::int32_t m_id;
		char         m_value[ 64 ];
		float        m_number;
		float        m_minimum;
		float        m_maximum;
		float        m_along;  // the slider's knob, 0 to 1
		bool         m_slider;
		bool         m_locked;
	};

	// binds one such row under a name; the templates want a list, so it is a list of one.
	void bind_card_row( model_binder_t& bind, const char* name, const card_row_t& row );

	class NumberRow {
	public:
		// the setting it shows, which may be added later, and the row's id in the document's events.
		void follow( Config* config, const char* setting, std::int32_t id ) noexcept;

		// reads the setting again; false while there is none.
		bool read( );

		// a new value, kept within the setting's range.
		void set( double value );

		// what the document's controls do. text that isn't a number changes nothing.
		void type( const char* text );
		void press( control_steps_t steps );
		void slide( float place );

		const card_row_t& row( ) const noexcept {
			return m_row;
		}

	private:
		Config*     m_config{ };
		const char* m_setting{ };
		card_row_t  m_row{ };
	};
}
