#pragma once

#include "colour.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// a colour picker for rows: a swatch beside the row's hex field, and a popover it opens with a saturation and value
// square, hue and alpha strips, hex and channel fields and presets, where each part follows the others live.
// The markup is the p2sr-colour-picker template (theme/colour_picker.rml), used in a data-for over rows named row
// that have an id, a value (the colour's text) and a swatch ("#RRGGBBAA"); this controller shares their data model.
// Nothing runs while it is closed, and an open one changes only on input, without allocating. Game thread.
namespace p2sr {
	// one of the R, G, B and A fields as RML binds it.
	struct colour_channel_t {
		std::int32_t m_index;  // 0 R, 1 G, 2 B, 3 A
		bool         m_bad;    // its text isn't a channel (0 to 255)
		char         m_label[ 4 ];
		char         m_text[ 8 ];  // as typed while its field is edited (at most 3 characters)
	};

	// one preset swatch as RML binds it.
	struct colour_preset_t {
		std::int32_t m_index;
		bool         m_current;  // the colour now, alpha aside
		char         m_colour[ 12 ];
	};

	class ColourPicker {
	public:
		static constexpr std::int32_t no_owner{ -1 };
		static constexpr std::size_t  preset_count{ 10 };

		// what the page behind the rows does. owner is the row's id.
		struct source_t {
			// the row's colour now, the format its hex field shows it in and
			// whether it has alpha (digits of its own or a separate opacity);
			// false when the row has no colour to pick now (locked, gone).
			bool ( *m_read )( void* context, std::int32_t owner, rgba_t& colour, colour_format_t& format, bool& alpha );

			// stores a colour, the way the page stores any change, and shows
			// it. Called with the colour as it is after a rejected edit of the
			// row's own field, so the field shows it again.
			void ( *m_apply )( void* context, std::int32_t owner, const rgba_t& colour );

			void* m_context;
		};

		ColourPicker( )                                = default;
		ColourPicker( const ColourPicker& )            = delete;
		ColourPicker& operator=( const ColourPicker& ) = delete;

		// binds the popover's values and events (all named colour_...) into the
		// data model of its rows, which must outlive this. false when the UI
		// refused any of it.
		bool bind( Ui& ui, ui_model_t model, const source_t& source );

		// without a UI (the tests): the same picker, nothing shown.
		void set_source( const source_t& source ) noexcept {
			m_source = source;
		}

		// opens the row's popover (closing another one); false when the row
		// has no colour now. toggle closes the row's own popover instead.
		bool open( std::int32_t owner );
		void toggle( std::int32_t owner );
		void close( );

		// the owner's colour changed from elsewhere (its Reset, a key bind):
		// the popover shows it. Its own changes are already shown.
		void refresh( );

		// a press or drag on the square (x saturation, y down from full
		// value), the hue strip or the alpha strip, as fractions of their
		// size (ui_pointer_fraction).
		void drag_area( float x, float y );
		void drag_hue( float x );
		void drag_alpha( float x );

		// the hex field (field 0) or a channel's (1 + its index): its text as
		// typed. the field keeps that text while it is edited; text that is no
		// colour changes nothing and marks the field.
		void typed( std::int32_t field, const char* text );

		// the edit of a field ends, and it shows the colour again. empty text
		// (Escape) applies nothing.
		void done( std::int32_t field, const char* text );

		// Up or Down in a channel's field (ten with Shift).
		void step( std::int32_t channel, std::int32_t direction, bool large );

		void pick_preset( std::size_t index );

		// the row's own hex field's edit ended: a colour applies, anything
		// else shows the row's colour again. Works with the popover closed.
		void set_text( std::int32_t owner, const char* text );

		// what the open popover captures: a key (ui_key) or a mouse button
		// pressed outside it. Escape, Enter and any such press close it; the
		// fields in it handle their own keys first.
		void captured( std::int32_t key, std::int32_t button );

		bool showing( ) const noexcept {
			return m_owner != no_owner;
		}

		std::int32_t owner( ) const noexcept {
			return m_owner;
		}

		const rgba_t& colour( ) const noexcept {
			return m_colour;
		}

		const hsv_t& hsv( ) const noexcept {
			return m_hsv;
		}

		const char* hex( ) const noexcept {
			return m_hex;
		}

		bool hex_bad( ) const noexcept {
			return m_hex_bad;
		}

		const colour_channel_t* channels( ) const noexcept {
			return m_channels.data( );
		}

		std::size_t channel_count( ) const noexcept {
			return m_channel_count;
		}

		const colour_preset_t* presets( ) const noexcept {
			return m_presets.data( );
		}

	private:
		// a row's colour as its page has it now.
		struct row_colour_t {
			rgba_t          m_colour{ };
			colour_format_t m_format{ colour_format_t::rgb };
			bool            m_alpha{ };
		};

		// asks the page for a row's colour; false when it has none to pick.
		bool read( std::int32_t owner, row_colour_t& row ) const;

		// a colour from typing or a preset: the hue (and saturation, for
		// black) kept where the colour has none.
		void take_colour( const rgba_t& colour );

		// what was typed in a field, taken when it is a colour or a channel's value;
		// false when it isn't.
		bool take_hex( const char* text );
		bool take_channel( std::size_t index, const char* text );

		// no field is marked as wrong any more.
		void clear_marks( ) noexcept;

		// stores the colour and shows every part.
		void apply( );

		// fills every bound value from the colour, and tells the UI.
		void publish( );
		void show_position( );
		void show_fields( );
		void show_presets( );

		// the template's events (bind).
		void area_event( const char* const* arguments, std::size_t count );
		void hue_event( const char* const* arguments, std::size_t count );
		void alpha_event( const char* const* arguments, std::size_t count );
		void typed_event( const char* const* arguments, std::size_t count );
		void done_event( const char* const* arguments, std::size_t count );
		void step_event( const char* const* arguments, std::size_t count );
		void preset_event( std::int32_t index );
		void set_event( const char* const* arguments, std::size_t count );
		void captured_event( const char* const* arguments, std::size_t count );

		// the page behind the rows, and the UI this is bound to.
		source_t   m_source{ };
		Ui*        m_ui{ };
		ui_model_t m_model{ invalid_model };

		// the colour being picked.
		rgba_t          m_colour{ };
		hsv_t           m_hsv{ };
		colour_format_t m_format{ colour_format_t::rgb };

		// the field typed in, whose text stays as typed (-1 for none), and the alpha as the typing began.
		std::int32_t m_typing{ -1 };
		std::uint8_t m_typed_alpha{ 255 };

		// the page is storing our own change: refresh( ) has nothing to show.
		bool m_applying{ };

		// bound: the open row, its swatches and where the handles stand (percent).
		std::int32_t m_owner{ no_owner };
		bool         m_alpha{ };
		char         m_hue_css[ 12 ]{ };
		char         m_now_css[ 12 ]{ };
		char         m_solid_css[ 12 ]{ };  // the colour without its alpha
		char         m_alpha_fill[ 80 ]{ };
		float        m_x{ };
		float        m_y{ };
		float        m_hue_at{ };
		float        m_alpha_at{ };

		// bound: the fields and the presets.
		char m_hex[ 12 ]{ };  // as typed while its field is edited (at most 9 characters)
		bool m_hex_bad{ };

		std::array< colour_channel_t, 4 >           m_channels{ };
		std::size_t                                 m_channel_count{ };
		std::array< colour_preset_t, preset_count > m_presets{ };
		std::size_t                                 m_preset_count{ preset_count };
	};
}
