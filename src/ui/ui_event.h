#pragma once

#include "text.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr {
	// a bound event as Ui::bind_event made it: whose callback, for which model.
	struct ui_event_binding_t {
		ui_event_fn_t m_callback;
		void*         m_context;
		ui_model_t    m_model;

		// the model's generation when the event was bound (UiBackend): an
		// event raised for a model destroyed since is dropped, never run
		// against a context its owner may have freed.
		std::uint32_t m_generation;
	};

	// one bound event on its way from the presenting thread, where RmlUi raised it, to the game thread,
	// which runs it: fixed-size data with the arguments copied in, so handing it over never allocates.
	struct ui_event_t {
		static constexpr std::size_t max_arguments{ 8 };

		// every argument's text, terminators included; a text field's value
		// is the longest any screen sends.
		static constexpr std::size_t text_capacity{ 512 };

		ui_event_binding_t m_binding;

		// raised by a form control (a text field) that keeps its own value:
		// its model's values wait until it ran (UiBackend::apply_dirty).
		bool          m_holds;
		std::uint8_t  m_count;
		std::uint16_t m_offsets[ max_arguments ];
		char          m_text[ text_capacity ];

		// copies the arguments in: past max_arguments they are dropped, and
		// text that doesn't fit is cut at a whole UTF-8 character.
		void set_arguments( const char* const* arguments, std::size_t count ) noexcept {
			m_count = static_cast< std::uint8_t >( count < max_arguments ? count : max_arguments );
			std::size_t used{ };

			for( std::size_t index = 0; index < m_count; ++index ) {
				// once full, the rest are the last terminator: empty.
				if( used == text_capacity ) {
					m_offsets[ index ] = static_cast< std::uint16_t >( text_capacity - 1 );
					continue;
				}

				// each text goes behind the one before, its terminator included.
				const char* text   = arguments && arguments[ index ] ? arguments[ index ] : "";
				m_offsets[ index ] = static_cast< std::uint16_t >( used );
				copy_text( m_text + used, text_capacity - used, text );
				used += std::strlen( m_text + used ) + 1;
			}
		}

		// the arguments as the callback takes them; how many.
		std::size_t arguments( const char* ( &out )[ max_arguments ] ) const noexcept {
			for( std::size_t index = 0; index < m_count; ++index )
				out[ index ] = m_text + m_offsets[ index ];

			return m_count;
		}
	};
}
