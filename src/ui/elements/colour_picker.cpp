#include "colour_picker.h"

#include "screen_input.h"
#include "text.h"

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
		    { 0xFF, 0xFF, 0xFF, 0xFF }, { 0x00, 0x00, 0x00, 0xFF }, { 0xFF, 0x5C, 0x5C, 0xFF },
		    { 0xFF, 0xA0, 0x20, 0xFF }, { 0xF2, 0xC1, 0x4E, 0xFF }, { 0x00, 0xFF, 0x00, 0xFF },
		    { 0x7F, 0xD1, 0xB9, 0xFF }, { 0x00, 0xFF, 0xFF, 0xFF }, { 0x40, 0xA0, 0xFF, 0xFF },
		    { 0xFF, 0x00, 0xFF, 0xFF },
		};

		constexpr const char* channel_labels[]{ "R", "G", "B", "A" };

		// the field numbers typed( ) and done( ) take.
		constexpr std::int32_t hex_field{ 0 };

		ColourPicker& picker_of( void* context ) {
			return *static_cast< ColourPicker* >( context );
		}

		float fraction( const char* const* arguments, std::size_t count, std::size_t index ) noexcept {
			float value{ };
			argument_decimal( arguments, count, value, index );
			return std::clamp( value, 0.0f, 1.0f );
		}

		std::uint8_t& channel( rgba_t& colour, std::int32_t index ) noexcept {
			return index == 0 ? colour.m_r : index == 1 ? colour.m_g : index == 2 ? colour.m_b : colour.m_a;
		}
	}

	bool ColourPicker::bind( Ui& ui, ui_model_t model, const source_t& source ) {
		m_ui     = &ui;
		m_model  = model;
		m_source = source;
		publish( );

		bool bound = ui.bind_integer( model, "colour_owner", &m_owner ) &&
		             ui.bind_toggle( model, "colour_alpha", &m_alpha ) &&
		             ui.bind_text( model, "colour_hue", m_hue_css, sizeof( m_hue_css ) ) &&
		             ui.bind_text( model, "colour_now", m_now_css, sizeof( m_now_css ) ) &&
		             ui.bind_text( model, "colour_solid", m_solid_css, sizeof( m_solid_css ) ) &&
		             ui.bind_text( model, "colour_alpha_fill", m_alpha_fill, sizeof( m_alpha_fill ) ) &&
		             ui.bind_decimal( model, "colour_x", &m_x ) && ui.bind_decimal( model, "colour_y", &m_y ) &&
		             ui.bind_decimal( model, "colour_hue_at", &m_hue_at ) &&
		             ui.bind_decimal( model, "colour_alpha_at", &m_alpha_at ) &&
		             ui.bind_text( model, "colour_hex", m_hex, sizeof( m_hex ) ) &&
		             ui.bind_toggle( model, "colour_hex_bad", &m_hex_bad ) &&
		             ui.bind_list( model, "colour_channels", channel_fields, std::size( channel_fields ),
		                           m_channels.data( ), sizeof( colour_channel_t ), &m_channel_count ) &&
		             ui.bind_list( model, "colour_presets", preset_fields, std::size( preset_fields ),
		                           m_presets.data( ), sizeof( colour_preset_t ), &m_preset_count );

		const auto event = [ this, &ui, model, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		// a click on a row's swatch (or Enter on the row) opens its popover;
		// while it is open, a click on the swatch is outside it and closes it.
		event( "colour_open", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t owner{ };
			if( argument_number( arguments, count, owner ) )
				picker_of( context ).toggle( owner );
		} );
		event( "colour_area", []( void* context, const char* const* arguments, std::size_t count ) {
			picker_of( context ).drag_area( fraction( arguments, count, 0 ), fraction( arguments, count, 1 ) );
		} );
		event( "colour_hue_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			picker_of( context ).drag_hue( fraction( arguments, count, 0 ) );
		} );
		event( "colour_alpha_drag", []( void* context, const char* const* arguments, std::size_t count ) {
			picker_of( context ).drag_alpha( fraction( arguments, count, 0 ) );
		} );
		event( "colour_typed", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t field{ };
			if( argument_number( arguments, count, field ) )
				picker_of( context ).typed( field, text_argument( arguments, count, 1 ) );
		} );
		event( "colour_done", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t field{ };
			if( argument_number( arguments, count, field ) )
				picker_of( context ).done( field, text_argument( arguments, count, 1 ) );
		} );
		event( "colour_step", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t channel{ };
			std::int32_t direction{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 2 );
			if( argument_number( arguments, count, channel ) && argument_number( arguments, count, direction, 1 ) )
				picker_of( context ).step( channel, direction, shift != 0 );
		} );
		event( "colour_preset", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) && index >= 0 )
				picker_of( context ).pick_preset( static_cast< std::size_t >( index ) );
		} );
		event( "colour_set", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t owner{ };
			if( argument_number( arguments, count, owner ) )
				picker_of( context ).set_text( owner, text_argument( arguments, count, 1 ) );
		} );
		event( "colour_captured", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t button{ -1 };
			std::int32_t wheel{ };
			argument_number( arguments, count, key, 0 );
			argument_number( arguments, count, button, 1 );
			argument_number( arguments, count, wheel, 2 );
			picker_of( context ).captured( key, button, wheel );
		} );

		return bound;
	}

	bool ColourPicker::open( std::int32_t owner ) {
		rgba_t          colour{ };
		colour_format_t format{ colour_format_t::rgb };
		bool            alpha{ };
		if( owner < 0 || !m_source.m_read || !m_source.m_read( m_source.m_context, owner, colour, format, alpha ) ) {
			close( );
			return false;
		}

		m_owner   = owner;
		m_colour  = colour;
		m_format  = format;
		m_alpha   = alpha;
		m_hsv     = to_hsv( colour );
		m_typing  = -1;
		m_hex_bad = false;
		for( colour_channel_t& entry : m_channels )
			entry.m_bad = false;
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

		rgba_t          colour{ };
		colour_format_t format{ colour_format_t::rgb };
		bool            alpha{ };
		if( !m_source.m_read || !m_source.m_read( m_source.m_context, m_owner, colour, format, alpha ) ) {
			close( );
			return;
		}
		if( colour == m_colour && alpha == m_alpha && format == m_format )
			return;

		m_format = format;
		m_alpha  = alpha;
		m_typing = -1;
		take_colour( colour );
		publish( );
	}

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

		// the field's bound text is what it holds, so showing the other
		// parts never writes over the typing.
		if( m_typing != field )
			m_typed_alpha = m_colour.m_a;
		m_typing = field;
		copy_text( field == hex_field ? m_hex : m_channels[ static_cast< std::size_t >( field - 1 ) ].m_text,
		           field == hex_field ? sizeof( m_hex ) : sizeof( colour_channel_t::m_text ), text ? text : "" );
		bool bad{ };
		if( field == hex_field ) {
			// digits without alpha keep the alpha the colour had before the
			// typing: "#FF88" on the way to "#FF8800" sets it for a moment only.
			rgba_t          colour{ };
			colour_format_t format{ };
			bad = m_hex_bad = !parse_hex_colour( text, colour, &format );
			if( !bad ) {
				if( format != colour_format_t::rgba || !m_alpha )
					colour.m_a = m_typed_alpha;
				take_colour( colour );
			}
		} else {
			colour_channel_t& entry = m_channels[ static_cast< std::size_t >( field - 1 ) ];
			std::uint8_t      value{ };
			bad = entry.m_bad = !parse_channel( text, value );
			if( !bad ) {
				rgba_t colour                    = m_colour;
				channel( colour, entry.m_index ) = value;
				take_colour( colour );
			}
		}

		// text that is no colour stores nothing: the field shows its mark.
		if( bad )
			publish( );
		else
			apply( );
	}

	void ColourPicker::done( std::int32_t field, const char* text ) {
		if( m_owner == no_owner )
			return;

		if( text && text[ 0 ] && field == m_typing )
			typed( field, text );
		m_typing  = -1;
		m_hex_bad = false;
		for( colour_channel_t& entry : m_channels )
			entry.m_bad = false;
		publish( );
	}

	void ColourPicker::step( std::int32_t index, std::int32_t direction, bool large ) {
		if( m_owner == no_owner || index < 0 || index >= static_cast< std::int32_t >( m_channel_count ) ||
		    direction == 0 )
			return;

		rgba_t        colour = m_colour;
		std::uint8_t& value  = channel( colour, index );
		value                = static_cast< std::uint8_t >(
            std::clamp( value + ( direction > 0 ? 1 : -1 ) * ( large ? 10 : 1 ), 0, 255 ) );
		m_typing                                                = -1;
		m_channels[ static_cast< std::size_t >( index ) ].m_bad = false;
		take_colour( colour );
		apply( );
	}

	void ColourPicker::pick_preset( std::size_t index ) {
		if( m_owner == no_owner || index >= preset_count )
			return;

		rgba_t colour = preset_colours[ index ];
		colour.m_a    = m_colour.m_a;
		m_typing      = -1;
		take_colour( colour );
		apply( );
	}

	void ColourPicker::set_text( std::int32_t owner, const char* text ) {
		rgba_t          colour{ };
		colour_format_t format{ colour_format_t::rgb };
		bool            alpha{ };
		if( owner < 0 || !m_source.m_read || !m_source.m_apply ||
		    !m_source.m_read( m_source.m_context, owner, colour, format, alpha ) )
			return;

		// a typed colour without alpha keeps the row's; anything else stores
		// the row's colour again, which shows it in the field.
		rgba_t          typed_colour{ };
		colour_format_t typed_format{ };
		if( parse_hex_colour( text, typed_colour, &typed_format ) ) {
			if( typed_format != colour_format_t::rgba || !alpha )
				typed_colour.m_a = colour.m_a;
			colour = typed_colour;
		}

		const bool open_here = owner == m_owner;
		m_applying           = open_here;
		m_source.m_apply( m_source.m_context, owner, colour );
		m_applying = false;
		if( open_here && colour != m_colour ) {
			m_typing = -1;
			take_colour( colour );
			publish( );
		}
	}

	void ColourPicker::captured( std::int32_t key, std::int32_t button, std::int32_t wheel ) {
		static_cast< void >( wheel );
		if( button >= 0 || key == ui_key::escape || key == ui_key::enter || key == ui_key::numpad_enter )
			close( );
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

	void ColourPicker::apply( ) {
		if( m_source.m_apply ) {
			m_applying = true;
			m_source.m_apply( m_source.m_context, m_owner, m_colour );
			m_applying = false;
		}
		publish( );
	}

	void ColourPicker::publish( ) {
		const rgba_t hue = from_hsv( { m_hsv.m_h, 1.0f, 1.0f } );
		format_hex_colour( hue, colour_format_t::rgb, m_hue_css, sizeof( m_hue_css ) );
		format_hex_colour( m_colour, colour_format_t::rgba, m_now_css, sizeof( m_now_css ) );
		format_hex_colour( m_colour, colour_format_t::rgb, m_solid_css, sizeof( m_solid_css ) );
		std::snprintf( m_alpha_fill, sizeof( m_alpha_fill ), "horizontal-gradient(#%02X%02X%02X00 #%02X%02X%02XFF)",
		               m_colour.m_r, m_colour.m_g, m_colour.m_b, m_colour.m_r, m_colour.m_g, m_colour.m_b );
		m_x        = m_hsv.m_s * 100.0f;
		m_y        = ( 1.0f - m_hsv.m_v ) * 100.0f;
		m_hue_at   = m_hsv.m_h / 360.0f * 100.0f;
		m_alpha_at = m_colour.m_a / 255.0f * 100.0f;

		// the field typed in keeps its text; the others show the colour, its
		// alpha digits too where it has an alpha that isn't solid.
		const bool digits = m_format == colour_format_t::rgba || ( m_alpha && m_colour.m_a != 255 );
		if( m_typing != hex_field )
			format_hex_colour( m_colour, digits ? colour_format_t::rgba : colour_format_t::rgb, m_hex,
			                   sizeof( m_hex ) );
		m_channel_count = m_alpha ? 4 : 3;
		for( std::size_t index = 0; index < m_channels.size( ); ++index ) {
			colour_channel_t& entry = m_channels[ index ];
			entry.m_index           = static_cast< std::int32_t >( index );
			copy_text( entry.m_label, channel_labels[ index ] );
			if( m_typing != static_cast< std::int32_t >( index ) + 1 )
				std::snprintf( entry.m_text, sizeof( entry.m_text ), "%d",
				               channel( m_colour, static_cast< std::int32_t >( index ) ) );
		}
		for( std::size_t index = 0; index < preset_count; ++index ) {
			colour_preset_t& entry = m_presets[ index ];
			entry.m_index          = static_cast< std::int32_t >( index );
			entry.m_current        = preset_colours[ index ].m_r == m_colour.m_r &&
			                  preset_colours[ index ].m_g == m_colour.m_g &&
			                  preset_colours[ index ].m_b == m_colour.m_b;
			format_hex_colour( preset_colours[ index ], colour_format_t::rgb, entry.m_colour,
			                   sizeof( entry.m_colour ) );
		}

		if( !m_ui || m_model == invalid_model )
			return;
		for( const char* name : { "colour_owner", "colour_alpha", "colour_hue", "colour_now", "colour_solid",
		                          "colour_alpha_fill", "colour_x", "colour_y", "colour_hue_at", "colour_alpha_at",
		                          "colour_hex", "colour_hex_bad", "colour_channels", "colour_presets" } )
			m_ui->dirty( m_model, name );
	}
}
