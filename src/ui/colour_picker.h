#pragma once

#include "colour.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// a colour picker for colour rows (#1416): the row's colour as a swatch
// beside its hex field, and a popover the swatch opens with a saturation
// and value square, a hue strip, an alpha strip when the colour has alpha,
// the hex field, R, G and B fields (and A) and a row of preset swatches.
// Every part follows the others live: a drag on the square or a strip, a
// valid hex or channel typed, a preset picked. A field's own text is never
// rewritten while it is typed in; text that isn't a colour (or a channel)
// changes nothing and marks the field, and the field shows the colour
// again once the edit ends (Enter, leaving it, Escape). The markup is the
// theme's p2sr-colour-picker template (theme/colour_picker.rml), injected
// into a row of a data-for over rows named row that have an id, a value (the
// colour's text, as stored) and a swatch ("#RRGGBBAA"):
//   <link type="text/template" href="../../theme/colour_picker.rml"/>
//   <div data-for="row : rows"> ... <template src="p2sr-colour-picker"/> ... </div>
// and this controller, bound into the same data model, keeps the popover.
// The open popover is a key capture (screen_input.h): Escape or Enter
// closes it and a press outside closes it, while a field in it takes its own
// keys (Up and Down step a channel). Nothing runs while it is closed, and the
// open one changes only on input, without allocating. All calls on the game
// thread.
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

		// binds the popover into a screen's data model, next to its rows:
		// colour_owner, colour_alpha, colour_hue, colour_now, colour_solid
		// (without alpha), colour_alpha_fill,
		// colour_x, colour_y, colour_hue_at, colour_alpha_at, colour_hex,
		// colour_hex_bad, colour_channels, colour_presets and the events the
		// template sends. false when the UI refused any of it. The model must
		// outlive this binding.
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

		// the hex field (field 0) or a channel's (1 + its index): text as
		// typed, and the edit ending (empty text: Escape, nothing to apply).
		void typed( std::int32_t field, const char* text );
		void done( std::int32_t field, const char* text );

		// Up or Down in a channel's field (ten with Shift).
		void step( std::int32_t channel, std::int32_t direction, bool large );

		void pick_preset( std::size_t index );

		// the row's own hex field's edit ended: a colour applies, anything
		// else shows the row's colour again. Works with the popover closed.
		void set_text( std::int32_t owner, const char* text );

		// the open popover's key capture: a key (ui_key), a mouse button
		// pressed outside it, or wheel notches.
		void captured( std::int32_t key, std::int32_t button, std::int32_t wheel );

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

		bool has_alpha( ) const noexcept {
			return m_alpha;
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
		// a colour from typing or a preset: the hue (and saturation, for
		// black) kept where the colour has none.
		void take_colour( const rgba_t& colour );

		// stores the colour and shows every part.
		void apply( );
		void publish( );

		source_t        m_source{ };
		Ui*             m_ui{ };
		ui_model_t      m_model{ invalid_model };
		rgba_t          m_colour{ };
		hsv_t           m_hsv{ };
		std::int32_t    m_typing{ -1 };        // the field typed in, whose text stays as typed; -1 for none
		std::uint8_t    m_typed_alpha{ 255 };  // the alpha as the typing in it began
		bool            m_applying{ };         // the source is storing its change: refresh( ) has nothing to show
		colour_format_t m_format{ colour_format_t::rgb };

		// bound: the open row and every part of the popover.
		std::int32_t                                m_owner{ no_owner };
		bool                                        m_alpha{ };
		char                                        m_hue_css[ 12 ]{ };
		char                                        m_now_css[ 12 ]{ };
		char                                        m_solid_css[ 12 ]{ };
		char                                        m_alpha_fill[ 80 ]{ };
		float                                       m_x{ };
		float                                       m_y{ };
		float                                       m_hue_at{ };
		float                                       m_alpha_at{ };
		char                                        m_hex[ 12 ]{ };  // as typed while its field is edited (at most 9 characters)
		bool                                        m_hex_bad{ };
		std::array< colour_channel_t, 4 >           m_channels{ };
		std::size_t                                 m_channel_count{ };
		std::array< colour_preset_t, preset_count > m_presets{ };
		std::size_t                                 m_preset_count{ preset_count };
	};
}
