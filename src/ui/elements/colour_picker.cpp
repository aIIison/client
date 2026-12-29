#include "colour_picker.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace p2sr {
	namespace {
		const ui_field_t channel_fields[]{
		    { "index", ui_value_t::integer, offsetof( colour_channel_t, m_index ), 0 },
		    { "bad", ui_value_t::toggle, offsetof( colour_channel_t, m_bad ), 0 },
		    { "label", ui_value_t::text, offsetof( colour_channel_t, m_label ), sizeof( colour_channel_t::m_label ) },
		    { "text", ui_value_t::text, offsetof( colour_channel_t, m_text ), sizeof( colour_channel_t::m_text ) },
		};

		const ui_field_t preset_fields[]{
		    { "index", ui_value_t::integer, offsetof( colour_preset_t, m_index ), 0 },
		    { "current", ui_value_t::toggle, offsetof( colour_preset_t, m_current ), 0 },
		    { "colour", ui_value_t::text, offsetof( colour_preset_t, m_colour ), sizeof( colour_preset_t::m_colour ) },
		};

		// common crosshair colours and the theme's own: white, black, red,
		// Portal's orange, yellow, green, mint, cyan, Portal's blue, magenta.
		constexpr rgba_t preset_colours[ ColourPicker::preset_count ]{
		    { 0xFF, 0xFF, 0xFF, 0xFF },
		    { 0x00, 0x00, 0x00, 0xFF },
		    { 0xFF, 0x5C, 0x5C, 0xFF },
		    { 0xFF, 0xA0, 0x20, 0xFF },
		    { 0xF2, 0xC1, 0x4E, 0xFF },
		    { 0x00, 0xFF, 0x00, 0xFF },
		    { 0x7F, 0xD1, 0xB9, 0xFF },
		    { 0x00, 0xFF, 0xFF, 0xFF },
		    { 0x40, 0xA0, 0xFF, 0xFF },
		    { 0xFF, 0x00, 0xFF, 0xFF },
		};

		constexpr const char* channel_labels[]{ "R", "G", "B", "A" };

		// the field numbers typed( ) and done( ) take.
		constexpr std::int32_t hex_field{ 0 };

		// an event's argument as a fraction, 0 to 1.
		float fraction( const char* const* arguments, std::size_t count, std::size_t index ) noexcept {
			float value{ };
			argument_decimal( arguments, count, value, index );

			return std::clamp( value, 0.0f, 1.0f );
		}

		std::uint8_t& channel( rgba_t& colour, std::int32_t index ) noexcept {
			switch( index ) {
			case 0:
				return colour.m_r;
			case 1:
				return colour.m_g;
			case 2:
				return colour.m_b;
			default:
				return colour.m_a;
			}
		}

		// the same colour, whatever its alpha.
		bool same_solid( const rgba_t& left, const rgba_t& right ) noexcept {
			return left.m_r == right.m_r && left.m_g == right.m_g && left.m_b == right.m_b;
		}
	}

	// -- binding --

	bool ColourPicker::bind( Ui& ui, ui_model_t model, const source_t& source ) {
		m_ui     = &ui;
		m_model  = model;
		m_source = source;
		publish( );

		// the open row and the popover's parts.
		model_binder_t bind{ ui, model, this };
		bind.value( "colour_owner", m_owner );
		bind.value( "colour_alpha", m_alpha );
		bind.value( "colour_hue", m_hue_css );
		bind.value( "colour_now", m_now_css );
		bind.value( "colour_solid", m_solid_css );
		bind.value( "colour_alpha_fill", m_alpha_fill );
		bind.value( "colour_x", m_x );
		bind.value( "colour_y", m_y );
		bind.value( "colour_hue_at", m_hue_at );
		bind.value( "colour_alpha_at", m_alpha_at );
		bind.value( "colour_hex", m_hex );
		bind.value( "colour_hex_bad", m_hex_bad );
		bind.list( "colour_channels", channel_fields, m_channels.data( ), m_channel_count );
		bind.list( "colour_presets", preset_fields, m_presets.data( ), m_preset_count );

		// a click on a row's swatch (or Enter on the row) opens its popover;
		// while it is open, a click on the swatch is outside it and closes it.
		bind.event< &ColourPicker::toggle >( "colour_open" );

		// what happens in the popover, and in the row's own field.
		bind.event( "colour_area", member_callback< &ColourPicker::area_event > );
		bind.event( "colour_hue_drag", member_callback< &ColourPicker::hue_event > );
		bind.event( "colour_alpha_drag", member_callback< &ColourPicker::alpha_event > );
		bind.event( "colour_typed", member_callback< &ColourPicker::typed_event > );
		bind.event( "colour_done", member_callback< &ColourPicker::done_event > );
		bind.event( "colour_step", member_callback< &ColourPicker::step_event > );
		bind.event< &ColourPicker::preset_event >( "colour_preset" );
		bind.event( "colour_set", member_callback< &ColourPicker::set_event > );
		bind.event( "colour_captured", member_callback< &ColourPicker::captured_event > );

		return bind.m_bound;
	}

	void ColourPicker::area_event( const char* const* arguments, std::size_t count ) {
		drag_area( fraction( arguments, count, 0 ), fraction( arguments, count, 1 ) );
	}

	void ColourPicker::hue_event( const char* const* arguments, std::size_t count ) {
		drag_hue( fraction( arguments, count, 0 ) );
	}

	void ColourPicker::alpha_event( const char* const* arguments, std::size_t count ) {
		drag_alpha( fraction( arguments, count, 0 ) );
	}

	void ColourPicker::typed_event( const char* const* arguments, std::size_t count ) {
		std::int32_t field{ };
		if( argument_number( arguments, count, field ) )
			typed( field, text_argument( arguments, count, 1 ) );
	}

	void ColourPicker::done_event( const char* const* arguments, std::size_t count ) {
		std::int32_t field{ };
		if( argument_number( arguments, count, field ) )
			done( field, text_argument( arguments, count, 1 ) );
	}

	void ColourPicker::step_event( const char* const* arguments, std::size_t count ) {
		std::int32_t channel{ };
		std::int32_t direction{ };
		std::int32_t shift{ };
		argument_number( arguments, count, shift, 2 );

		if( argument_number( arguments, count, channel ) && argument_number( arguments, count, direction, 1 ) )
			step( channel, direction, shift != 0 );
	}

	void ColourPicker::preset_event( std::int32_t index ) {
		if( index >= 0 )
			pick_preset( static_cast< std::size_t >( index ) );
	}

	void ColourPicker::set_event( const char* const* arguments, std::size_t count ) {
		std::int32_t owner{ };
		if( argument_number( arguments, count, owner ) )
			set_text( owner, text_argument( arguments, count, 1 ) );
	}

	void ColourPicker::captured_event( const char* const* arguments, std::size_t count ) {
		std::int32_t key{ };
		std::int32_t button{ -1 };
		argument_number( arguments, count, key, 0 );
		argument_number( arguments, count, button, 1 );
		captured( key, button );
	}

	// -- opening and closing --

	bool ColourPicker::read( std::int32_t owner, row_colour_t& row ) const {
		return owner >= 0 && m_source.m_read &&
		       m_source.m_read( m_source.m_context, owner, row.m_colour, row.m_format, row.m_alpha );
	}

	bool ColourPicker::open( std::int32_t owner ) {
		// a row without a colour to pick closes whatever was open.
		row_colour_t row;

		if( !read( owner, row ) ) {
			close( );
			return false;
		}

		// start from the row's colour, with nothing typed yet.
		m_owner  = owner;
		m_colour = row.m_colour;
		m_format = row.m_format;
		m_alpha  = row.m_alpha;
		m_hsv    = to_hsv( row.m_colour );
		m_typing = -1;
		clear_marks( );
		publish( );

		return true;
	}

	void ColourPicker::toggle( std::int32_t owner ) {
		if( owner == m_owner )
			close( );
		else
			open( owner );
	}

	void ColourPicker::close( ) {
		if( m_owner == no_owner )
			return;

		m_owner  = no_owner;
		m_typing = -1;
		publish( );
	}

	void ColourPicker::refresh( ) {
		if( m_owner == no_owner || m_applying )
			return;

		// the row lost its colour (locked, gone): nothing left to pick.
		row_colour_t row;

		if( !read( m_owner, row ) ) {
			close( );
			return;
		}

		// is that what the popover shows already?
		if( row.m_colour == m_colour && row.m_alpha == m_alpha && row.m_format == m_format )
			return;

		m_format = row.m_format;
		m_alpha  = row.m_alpha;
		m_typing = -1;
		take_colour( row.m_colour );
		publish( );
	}

	void ColourPicker::captured( std::int32_t key, std::int32_t button ) {
		const bool enter = key == ui_key::enter || key == ui_key::numpad_enter;
		if( button >= 0 || key == ui_key::escape || enter )
			close( );
	}

	// -- picking --

	void ColourPicker::drag_area( float x, float y ) {
		if( m_owner == no_owner )
			return;

		m_hsv.m_s = std::clamp( x, 0.0f, 1.0f );
		m_hsv.m_v = 1.0f - std::clamp( y, 0.0f, 1.0f );
		m_colour  = from_hsv( m_hsv, m_colour.m_a );
		m_typing  = -1;
		apply( );
	}

	void ColourPicker::drag_hue( float x ) {
		if( m_owner == no_owner )
			return;

		m_hsv.m_h = std::clamp( x, 0.0f, 1.0f ) * 360.0f;
		m_colour  = from_hsv( m_hsv, m_colour.m_a );
		m_typing  = -1;
		apply( );
	}

	void ColourPicker::drag_alpha( float x ) {
		if( m_owner == no_owner || !m_alpha )
			return;

		m_colour.m_a = static_cast< std::uint8_t >( std::lround( std::clamp( x, 0.0f, 1.0f ) * 255.0f ) );
		m_typing     = -1;
		apply( );
	}

	void ColourPicker::typed( std::int32_t field, const char* text ) {
		if( m_owner == no_owner || field < hex_field || field > static_cast< std::int32_t >( m_channel_count ) )
			return;

		// the typing begins: remember the alpha the colour has.
		if( m_typing != field )
			m_typed_alpha = m_colour.m_a;

		m_typing = field;

		const bool taken = field == hex_field ? take_hex( text )
		                                      : take_channel( static_cast< std::size_t >( field - 1 ), text );

		// text that is no colour stores nothing: the field shows its mark.
		if( taken )
			apply( );
		else
			publish( );
	}

	bool ColourPicker::take_hex( const char* text ) {
		// the bound text is what the field holds, so showing the other parts
		// never writes over the typing.
		copy_text( m_hex, text ? text : "" );

		rgba_t          colour{ };
		colour_format_t format{ };
		m_hex_bad = !parse_hex_colour( text, colour, &format );

		if( m_hex_bad )
			return false;

		// digits without alpha keep the alpha the colour had before the
		// typing: "#FF88" on the way to "#FF8800" sets it for a moment only.
		if( format != colour_format_t::rgba || !m_alpha )
			colour.m_a = m_typed_alpha;

		take_colour( colour );
		return true;
	}

	bool ColourPicker::take_channel( std::size_t index, const char* text ) {
		colour_channel_t& entry = m_channels[ index ];
		copy_text( entry.m_text, text ? text : "" );

		// a number out of range marks its field, and changes nothing.
		std::uint8_t value{ };
		entry.m_bad = !parse_channel( text, value );

		if( entry.m_bad )
			return false;

		// the colour with this channel changed.
		rgba_t colour                    = m_colour;
		channel( colour, entry.m_index ) = value;
		take_colour( colour );

		return true;
	}

	void ColourPicker::done( std::int32_t field, const char* text ) {
		if( m_owner == no_owner )
			return;

		// the last of what was typed counts too.
		if( text && text[ 0 ] && field == m_typing )
			typed( field, text );

		m_typing = -1;
		clear_marks( );
		publish( );
	}

	void ColourPicker::step( std::int32_t index, std::int32_t direction, bool large ) {
		if( m_owner == no_owner || direction == 0 )
			return;

		if( index < 0 || index >= static_cast< std::int32_t >( m_channel_count ) )
			return;

		// move the channel, within what a byte holds.
		const int     size   = large ? 10 : 1;
		rgba_t        colour = m_colour;
		std::uint8_t& value  = channel( colour, index );
		value                = static_cast< std::uint8_t >( std::clamp( direction > 0 ? value + size : value - size, 0, 255 ) );

		// its field shows the new value, whatever was typed there.
		m_typing                                                = -1;
		m_channels[ static_cast< std::size_t >( index ) ].m_bad = false;

		take_colour( colour );
		apply( );
	}

	void ColourPicker::pick_preset( std::size_t index ) {
		if( m_owner == no_owner || index >= preset_count )
			return;

		// a preset has no alpha of its own: the colour keeps the one it has.
		rgba_t colour = preset_colours[ index ];
		colour.m_a    = m_colour.m_a;
		m_typing      = -1;
		take_colour( colour );
		apply( );
	}

	void ColourPicker::set_text( std::int32_t owner, const char* text ) {
		row_colour_t row;

		if( !m_source.m_apply || !read( owner, row ) )
			return;

		// a typed colour without alpha keeps the row's; anything else stores
		// the row's colour again, which shows it in the field.
		rgba_t colour = row.m_colour;
		rgba_t typed_colour{ };

		colour_format_t typed_format{ };
		if( parse_hex_colour( text, typed_colour, &typed_format ) ) {
			if( typed_format != colour_format_t::rgba || !row.m_alpha )
				typed_colour.m_a = row.m_colour.m_a;

			colour = typed_colour;
		}

		// store it, without refresh( ) answering our own change.
		const bool open_here = owner == m_owner;
		m_applying           = open_here;
		m_source.m_apply( m_source.m_context, owner, colour );
		m_applying = false;

		// the row's own popover follows.
		if( open_here && colour != m_colour ) {
			m_typing = -1;
			take_colour( colour );
			publish( );
		}
	}

	void ColourPicker::take_colour( const rgba_t& colour ) {
		const hsv_t hsv = to_hsv( colour );

		// a grey has no hue and black no saturation either: the square and
		// the strip stay where they were, so dragging on from there works.
		if( hsv.m_s > 0.0f )
			m_hsv.m_h = hsv.m_h;

		if( hsv.m_v > 0.0f )
			m_hsv.m_s = hsv.m_s;

		m_hsv.m_v = hsv.m_v;
		m_colour  = colour;
	}

	void ColourPicker::clear_marks( ) noexcept {
		m_hex_bad = false;

		for( colour_channel_t& entry : m_channels )
			entry.m_bad = false;
	}

	void ColourPicker::apply( ) {
		if( m_source.m_apply ) {
			m_applying = true;
			m_source.m_apply( m_source.m_context, m_owner, m_colour );
			m_applying = false;
		}

		publish( );
	}

	// -- showing --

	void ColourPicker::publish( ) {
		show_position( );
		show_fields( );
		show_presets( );

		// the tests have no UI to tell.
		if( !m_ui || m_model == invalid_model )
			return;

		for( const char* name : { "colour_owner", "colour_alpha", "colour_hue", "colour_now", "colour_solid",
		                          "colour_alpha_fill", "colour_x", "colour_y", "colour_hue_at", "colour_alpha_at",
		                          "colour_hex", "colour_hex_bad", "colour_channels", "colour_presets" } )
			m_ui->dirty( m_model, name );
	}

	void ColourPicker::show_position( ) {
		// the square's own hue, the colour with its alpha and without it.
		const rgba_t hue = from_hsv( { m_hsv.m_h, 1.0f, 1.0f } );
		format_hex_colour( hue, colour_format_t::rgb, m_hue_css, sizeof( m_hue_css ) );
		format_hex_colour( m_colour, colour_format_t::rgba, m_now_css, sizeof( m_now_css ) );
		format_hex_colour( m_colour, colour_format_t::rgb, m_solid_css, sizeof( m_solid_css ) );

		// the alpha strip runs from clear to solid.
		std::snprintf( m_alpha_fill, sizeof( m_alpha_fill ), "horizontal-gradient(#%02X%02X%02X00 #%02X%02X%02XFF)",
		               m_colour.m_r, m_colour.m_g, m_colour.m_b, m_colour.m_r, m_colour.m_g, m_colour.m_b );

		// where the handles stand, in percent.
		m_x        = m_hsv.m_s * 100.0f;
		m_y        = ( 1.0f - m_hsv.m_v ) * 100.0f;
		m_hue_at   = m_hsv.m_h / 360.0f * 100.0f;
		m_alpha_at = m_colour.m_a / 255.0f * 100.0f;
	}

	void ColourPicker::show_fields( ) {
		// the field typed in keeps its text; the others show the colour, its
		// alpha digits too where it has an alpha that isn't solid.
		const bool            alpha_digits = m_format == colour_format_t::rgba || ( m_alpha && m_colour.m_a != 255 );
		const colour_format_t format       = alpha_digits ? colour_format_t::rgba : colour_format_t::rgb;

		if( m_typing != hex_field )
			format_hex_colour( m_colour, format, m_hex, sizeof( m_hex ) );

		// R, G and B, and A for a colour that has it.
		m_channel_count = m_alpha ? 4 : 3;

		for( std::size_t index = 0; index < m_channels.size( ); ++index ) {
			const std::int32_t number = static_cast< std::int32_t >( index );
			colour_channel_t&  entry  = m_channels[ index ];
			entry.m_index             = number;
			copy_text( entry.m_label, channel_labels[ index ] );

			if( m_typing != number + 1 )
				std::snprintf( entry.m_text, sizeof( entry.m_text ), "%d", channel( m_colour, number ) );
		}
	}

	void ColourPicker::show_presets( ) {
		for( std::size_t index = 0; index < preset_count; ++index ) {
			const rgba_t&    preset = preset_colours[ index ];
			colour_preset_t& entry  = m_presets[ index ];
			entry.m_index           = static_cast< std::int32_t >( index );
			entry.m_current         = same_solid( preset, m_colour );
			format_hex_colour( preset, colour_format_t::rgb, entry.m_colour, sizeof( entry.m_colour ) );
		}
	}
}
