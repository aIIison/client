#pragma once

#include "setting_binds.h"
#include "ui.h"

#include <cstdint>

// the bar that gives a number a key with two values: what the key
// does with them, as a toggle row's binds do (toggles between them,
// the second while held, the first while held), two fields in the row's
// range, then the Controls page takes the key. Over the page's top bar, like a
// key capture's prompt. The template p2sr-value-bind (theme/value_bind.rml)
// shows it; bound into the page's model:
//   value_shown, value_label, value_first, value_second, value_note,
//   value_kind (0 toggle, 1 second while held, 2 first while held),
//   value_set( which, text ), value_pick( kind ), value_key( ), value_close( )
// Nothing runs while it is closed. All calls on the game thread.
namespace p2sr::settings {
	// the number a bind is for, in the units its row shows.
	struct value_row_t {
		const char* m_name;  // the setting's, or a game option's variable
		const char* m_label;
		double      m_minimum;
		double      m_maximum;
		double      m_value;
		bool        m_whole;
		bool        m_percent{ };  // shown with a %: a volume's 0 to 100
	};

	class ValueBind {
	public:
		// takes the key for a bind (GameOptionsScreen::capture_setting_bind).
		using capture_fn_t = bool ( * )( void* context, const char* command );

		ValueBind( )                             = default;
		ValueBind( const ValueBind& )            = delete;
		ValueBind& operator=( const ValueBind& ) = delete;

		bool bind( Ui& ui, ui_model_t model );

		void set_capture( capture_fn_t capture, void* context ) noexcept {
			m_capture         = capture;
			m_capture_context = context;
		}

		// shows the bar for a row: its value now, and the second left to
		// type; kind is a number's bind kind (setting_binds.h), toggle for
		// any other.
		void open( const value_row_t& row, bind_kind_t kind = bind_kind_t::values );
		void close( );

		// a field's text (0 or 1), taken when it is a number in the range.
		void set( std::int32_t which, const char* text );

		// what the key does: 0 toggles, 1 holds the second value, 2 the first.
		void pick( std::int32_t kind );

		// on to the key, once there are two different values.
		void choose_key( );

		bool showing( ) const noexcept {
			return m_shown;
		}

		const char* note( ) const noexcept {
			return m_note;
		}

		bind_kind_t kind( ) const noexcept {
			return m_kind;
		}

	private:
		void publish( );

		// the page it is in, and what takes the key.
		Ui*          m_ui{ };
		ui_model_t   m_model{ invalid_model };
		capture_fn_t m_capture{ };
		void*        m_capture_context{ };

		// the row it is for, and what the key does.
		std::string m_name;
		double      m_minimum{ };
		double      m_maximum{ };
		bool        m_whole{ };
		bind_kind_t m_kind{ bind_kind_t::values };

		// bound scalars.
		bool         m_shown{ };
		std::int32_t m_kind_index{ };
		char         m_label[ 64 ]{ };
		char         m_values[ 2 ][ 24 ]{ };
		char         m_note[ 64 ]{ };
	};
}
