#include "config.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "colour.h"
#include "elements/colour_picker.h"
#include "screen_input.h"

#include "ui_test_support.h"
#include "tests.h"
#include "ui.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace p2sr::tests {
	namespace {
		bool test_colour_hex( ) {
			// every form a player may type, '#' or not, either case, blanks around.
			rgba_t          colour{ };
			colour_format_t format{ };

			bool passed = parse_hex_colour( "#40a0FF", colour, &format ) && colour == rgba_t{ 0x40, 0xA0, 0xFF, 0xFF } &&
			              format == colour_format_t::rgb;
			passed = passed && parse_hex_colour( " 00ff00 ", colour ) && colour == rgba_t{ 0x00, 0xFF, 0x00, 0xFF };
			passed = passed && parse_hex_colour( "#F80", colour, &format ) && colour == rgba_t{ 0xFF, 0x88, 0x00, 0xFF } &&
			         format == colour_format_t::rgb;
			passed = passed && parse_hex_colour( "#F808", colour, &format ) && colour == rgba_t{ 0xFF, 0x88, 0x00, 0x88 } &&
			         format == colour_format_t::rgba;
			passed = passed && parse_hex_colour( "#11223380", colour, &format ) && colour == rgba_t{ 0x11, 0x22, 0x33, 0x80 } &&
			         format == colour_format_t::rgba;

			// anything else changes nothing.
			const rgba_t kept = colour;

			for( const char* wrong : { "", "#", "#12345", "#1234567", "#123456789", "zz0000", "#12 3456", "#ff00gg",
			                           "rgb(1,2,3)", "##ff0000" } )
				passed = passed && !parse_hex_colour( wrong, colour ) && colour == kept;

			// nothing at all, and the format of a setting's default.
			passed = passed && !parse_hex_colour( nullptr, colour ) && hex_format( "#FFFFFF" ) == colour_format_t::rgb &&
			         hex_format( "#FFFFFFFF" ) == colour_format_t::rgba && hex_format( "add" ) == colour_format_t::rgb &&
			         hex_format( "hello" ) == colour_format_t::none;

			// written back upper case, in the format asked for.
			char text[ 12 ]{ };
			format_hex_colour( { 0xAB, 0x0C, 0xFF, 0x7F }, colour_format_t::rgb, text, sizeof( text ) );
			passed = passed && std::strcmp( text, "#AB0CFF" ) == 0;
			format_hex_colour( { 0xAB, 0x0C, 0xFF, 0x7F }, colour_format_t::rgba, text, sizeof( text ) );
			passed = passed && std::strcmp( text, "#AB0CFF7F" ) == 0;
			format_hex_colour( { }, colour_format_t::none, text, sizeof( text ) );
			passed = passed && text[ 0 ] == '\0';

			// every colour reads back as written.
			for( std::uint32_t value = 0; passed && value <= 0xFFFFFFu; value += 0x010307u ) {
				const rgba_t written{ static_cast< std::uint8_t >( value >> 16 ),
				                      static_cast< std::uint8_t >( value >> 8 ), static_cast< std::uint8_t >( value ),
				                      static_cast< std::uint8_t >( value >> 4 ) };
				rgba_t       read{ };
				format_hex_colour( written, colour_format_t::rgba, text, sizeof( text ) );
				passed = parse_hex_colour( text, read ) && read == written;
			}

			return passed;
		}

		bool test_colour_channels( ) {
			// 0 to 255, blanks and leading zeros allowed.
			std::uint8_t value = 7;

			if( !( parse_channel( "0", value ) && value == 0 && parse_channel( " 255 ", value ) && value == 255 &&
			       parse_channel( "042", value ) && value == 42 ) )
				return false;

			// anything else leaves the value.
			for( const char* wrong : { "", " ", "256", "-1", "1.5", "0x10", "12a", "1000" } )
				if( !( !parse_channel( wrong, value ) && value == 42 ) )
					return false;

			return !parse_channel( nullptr, value );
		}

		bool hsv_is( const hsv_t& hsv, float h, float s, float v ) {
			return std::fabs( hsv.m_h - h ) < 0.01f && std::fabs( hsv.m_s - s ) < 0.001f &&
			       std::fabs( hsv.m_v - v ) < 0.001f;
		}

		bool test_colour_hsv( ) {
			const auto close_to = []( float left, float right ) { return std::fabs( left - right ) < 0.001f; };

			// the primaries, black and grey.
			bool passed = hsv_is( to_hsv( { 255, 0, 0 } ), 0.0f, 1.0f, 1.0f ) &&
			              hsv_is( to_hsv( { 0, 255, 0 } ), 120.0f, 1.0f, 1.0f ) &&
			              hsv_is( to_hsv( { 0, 0, 255 } ), 240.0f, 1.0f, 1.0f ) &&
			              hsv_is( to_hsv( { 255, 0, 255 } ), 300.0f, 1.0f, 1.0f ) &&
			              hsv_is( to_hsv( { 0, 0, 0 } ), 0.0f, 0.0f, 0.0f ) &&
			              hsv_is( to_hsv( { 128, 128, 128 } ), 0.0f, 0.0f, 128.0f / 255.0f );
			// a colour between them.
			const hsv_t blue = to_hsv( { 0x40, 0xA0, 0xFF } );
			passed           = passed && close_to( blue.m_h, 60.0f * ( ( 64.0f - 160.0f ) / 191.0f + 4.0f ) ) &&
			         close_to( blue.m_s, 191.0f / 255.0f ) && close_to( blue.m_v, 1.0f );
			// back to colours; hue wraps, the rest is clamped.
			passed = passed && from_hsv( { 0.0f, 1.0f, 1.0f } ) == rgba_t{ 255, 0, 0, 255 } &&
			         from_hsv( { 360.0f, 1.0f, 1.0f } ) == rgba_t{ 255, 0, 0, 255 } &&
			         from_hsv( { -120.0f, 1.0f, 1.0f } ) == rgba_t{ 0, 0, 255, 255 } &&
			         from_hsv( { 60.0f, 1.0f, 1.0f }, 9 ) == rgba_t{ 255, 255, 0, 9 } &&
			         from_hsv( { 180.0f, 2.0f, -1.0f } ) == rgba_t{ 0, 0, 0, 255 } &&
			         from_hsv( { 90.0f, 0.0f, 1.0f } ) == rgba_t{ 255, 255, 255, 255 };

			// every colour comes back through its hue, saturation and value.
			for( std::uint32_t value = 0; passed && value <= 0xFFFFFFu; value += 0x010101u * 3u + 0x000100u ) {
				const rgba_t colour{ static_cast< std::uint8_t >( value >> 16 ),
				                     static_cast< std::uint8_t >( value >> 8 ), static_cast< std::uint8_t >( value ),
				                     200 };
				passed = from_hsv( to_hsv( colour ), 200 ) == colour;
			}

			// and a grid over all three channels.
			for( int r = 0; passed && r < 256; r += 5 )
				for( int g = 0; passed && g < 256; g += 3 )
					for( int b = 0; passed && b < 256; b += 7 ) {
						const rgba_t colour{ static_cast< std::uint8_t >( r ), static_cast< std::uint8_t >( g ),
						                     static_cast< std::uint8_t >( b ), 255 };
						passed = from_hsv( to_hsv( colour ) ) == colour;
					}

			return passed;
		}

		// a colour row behind a picker, for its tests.
		struct picker_row_t {
			rgba_t          m_colour{ 0xFF, 0xFF, 0xFF, 0xFF };
			colour_format_t m_format{ colour_format_t::rgb };
			bool            m_alpha{ };
			bool            m_locked{ };
			int             m_applied{ };

			static bool read( void* context, std::int32_t owner, rgba_t& colour, colour_format_t& format,
			                  bool& alpha ) {
				const picker_row_t& row = *static_cast< picker_row_t* >( context );
				colour                  = row.m_colour;
				format                  = row.m_format;
				alpha                   = row.m_alpha;

				return owner == 3 && !row.m_locked;
			}

			static void apply( void* context, std::int32_t, const rgba_t& colour ) {
				picker_row_t& row = *static_cast< picker_row_t* >( context );
				row.m_colour      = colour;
				++row.m_applied;
			}

			ColourPicker::source_t source( ) {
				ColourPicker::source_t out{ };
				out.m_read    = read;
				out.m_apply   = apply;
				out.m_context = this;

				return out;
			}
		};

		// opening, the square and the strips.
		bool picker_drags( ColourPicker& picker, picker_row_t& row ) {
			// opens only on a row that is there.
			const bool opened = !picker.open( 4 ) && picker.open( 3 ) && picker.showing( ) &&
			                    picker.channel_count( ) == 3 && std::strcmp( picker.hex( ), "#FFFFFF" ) == 0 &&
			                    picker.presets( )[ 0 ].m_current;

			// the square and the strips, live; no alpha strip without alpha.
			picker.drag_hue( 2.0f / 3.0f );
			const bool still_white = row.m_colour == rgba_t{ 255, 255, 255, 255 } &&
			                         std::fabs( picker.hsv( ).m_h - 240.0f ) < 0.01f;
			picker.drag_area( 1.0f, 0.0f );
			const bool blue = row.m_colour == rgba_t{ 0, 0, 255, 255 } &&
			                  std::strcmp( picker.hex( ), "#0000FF" ) == 0 &&
			                  std::strcmp( picker.channels( )[ 2 ].m_text, "255" ) == 0;
			picker.drag_alpha( 0.0f );
			const bool no_alpha = row.m_colour.m_a == 255;

			// dragging to black and back keeps the hue: a grey has none.
			picker.drag_area( 1.0f, 1.0f );
			picker.drag_area( 1.0f, 0.0f );
			const bool hue_kept = row.m_colour == rgba_t{ 0, 0, 255, 255 };

			return opened && still_white && blue && no_alpha && hue_kept;
		}

		// typing: a valid colour applies at once and the field keeps its text; text that is no
		// colour applies nothing and is marked; the end of the edit shows the colour again.
		bool picker_takes_typing( ColourPicker& picker, picker_row_t& row ) {
			picker.typed( 0, "ff8800" );
			const bool typed = row.m_colour == rgba_t{ 0xFF, 0x88, 0x00, 0xFF } &&
			                   std::strcmp( picker.hex( ), "ff8800" ) == 0 && !picker.hex_bad( ) &&
			                   std::strcmp( picker.channels( )[ 1 ].m_text, "136" ) == 0;
			const int applied = row.m_applied;
			picker.typed( 0, "ff88" );
			picker.typed( 0, "ff88z" );
			const bool rejected = picker.hex_bad( ) && row.m_applied == applied + 1 &&
			                      row.m_colour == rgba_t{ 0xFF, 0xFF, 0x88, 0xFF } &&
			                      std::strcmp( picker.hex( ), "ff88z" ) == 0;
			picker.done( 0, "" );
			const bool restored = !picker.hex_bad( ) && std::strcmp( picker.hex( ), "#FFFF88" ) == 0;

			// the R, G and B fields, then - and + on them.
			picker.typed( 2, "300" );
			const bool channel_bad = picker.channels( )[ 1 ].m_bad && row.m_colour.m_g == 0xFF;
			picker.typed( 2, "16" );
			const bool channel = !picker.channels( )[ 1 ].m_bad && row.m_colour == rgba_t{ 0xFF, 16, 0x88, 0xFF } &&
			                     std::strcmp( picker.channels( )[ 1 ].m_text, "16" ) == 0 &&
			                     std::strcmp( picker.hex( ), "#FF1088" ) == 0;
			picker.done( 2, "16" );
			picker.step( 0, -1, true );
			picker.step( 1, 1, false );
			const bool stepped = row.m_colour == rgba_t{ 245, 17, 0x88, 0xFF } &&
			                     std::strcmp( picker.channels( )[ 0 ].m_text, "245" ) == 0;

			return typed && rejected && restored && channel_bad && channel && stepped;
		}

		bool picker_presets_and_closing( ColourPicker& picker, picker_row_t& row ) {
			// a preset keeps the alpha; an A field only with alpha.
			picker.pick_preset( 5 );
			const bool preset = row.m_colour == rgba_t{ 0, 255, 0, 255 } && picker.presets( )[ 5 ].m_current &&
			                    !picker.presets( )[ 0 ].m_current;
			picker.typed( 4, "10" );
			const bool no_a = row.m_colour.m_a == 255;

			// a change from elsewhere shows; Escape, Enter or a press outside closes.
			row.m_colour = { 10, 20, 30, 255 };
			picker.refresh( );
			const bool refreshed = std::strcmp( picker.hex( ), "#0A141E" ) == 0;
			picker.captured( ui_key::a, -1 );
			const bool open_on = picker.showing( );
			picker.captured( 0, 0 );
			const bool closed = !picker.showing( );

			return preset && no_a && refreshed && open_on && closed;
		}

		bool picker_with_alpha( ColourPicker& picker, picker_row_t& row ) {
			// with alpha: the A field and strip; a hex without alpha digits keeps it.
			row.m_alpha  = true;
			row.m_format = colour_format_t::rgba;
			picker.toggle( 3 );
			picker.drag_alpha( 0.5f );
			const bool alpha = picker.channel_count( ) == 4 && row.m_colour.m_a == 128 &&
			                   std::strcmp( picker.hex( ), "#0A141E80" ) == 0;
			picker.typed( 0, "#123456" );
			const bool kept_alpha = row.m_colour == rgba_t{ 0x12, 0x34, 0x56, 128 };

			// typing past a short "#RGBA" on the way leaves the alpha as it was.
			picker.done( 0, "" );
			picker.typed( 0, "ff88" );
			picker.typed( 0, "ff8800" );
			const bool passed_short = row.m_colour == rgba_t{ 0xFF, 0x88, 0x00, 128 };
			picker.typed( 0, "#12345640" );
			picker.typed( 4, "255" );
			const bool a_field = row.m_colour.m_a == 255;
			picker.toggle( 3 );
			const bool toggled = !picker.showing( );

			// the row's own field: a colour applies, anything else shows the row's again.
			row.m_applied = 0;
			picker.set_text( 3, "#abc" );
			const bool row_text = row.m_colour == rgba_t{ 0xAA, 0xBB, 0xCC, 255 } && row.m_applied == 1;
			picker.set_text( 3, "nope" );
			const bool row_rejected = row.m_colour == rgba_t{ 0xAA, 0xBB, 0xCC, 255 } && row.m_applied == 2;

			// a locked row opens nothing.
			row.m_locked = true;
			return alpha && kept_alpha && passed_short && a_field && toggled && row_text && row_rejected &&
			       !picker.open( 3 );
		}

		bool test_colour_picker( ) {
			picker_row_t row;
			ColourPicker picker;
			picker.set_source( row.source( ) );

			// each step carries on where the one before left the row.
			return picker_drags( picker, row ) && picker_takes_typing( picker, row ) &&
			       picker_presets_and_closing( picker, row ) && picker_with_alpha( picker, row );
		}

		// the colour rows the settings colour test works on.
		struct colour_settings_t {
			setting_id_t m_colour{ };
			setting_id_t m_opacity{ };
			setting_id_t m_tint{ };
			setting_id_t m_word{ };
			setting_id_t m_blue{ };
		};

		colour_settings_t add_colour_settings( Config& config ) {
			colour_settings_t out{ };
			out.m_colour  = config.add( { "crosshair_colour", "client", "Crosshair", "Colour", "The crosshair's colour.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "#FFFFFF" } );
			out.m_opacity = config.add( { "crosshair_alpha", "client", "Crosshair", "Opacity", "How opaque.",
			                              setting_type_t::integer, 255.0, 0.0, 255.0, nullptr } );
			out.m_tint    = config.add( { "test_tint", "client", "Crosshair", "Tint", "A colour with alpha.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "#11223344" } );
			out.m_word    = config.add( { "test_word", "client", "Crosshair", "Word", "Text that happens to be hex.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "add" } );
			out.m_blue    = config.add( { "test_blue", "client", "Crosshair", "Blue", "#RRGGBB, or #RRGGBBAA.",
			                              setting_type_t::text, 0.0, 0.0, 0.0, "#40A0FF" } );

			return out;
		}

		// which rows get a swatch and a picker.
		bool colour_rows_listed( const settings::SettingsModel& model, const colour_settings_t& ids ) {
			const settings::row_t* colour  = row_of( model, ids.m_colour );
			const settings::row_t* tint    = row_of( model, ids.m_tint );
			const settings::row_t* word    = row_of( model, ids.m_word );
			const settings::row_t* opacity = row_of( model, ids.m_opacity );

			return colour && colour->m_colour && std::strcmp( colour->m_swatch, "#FF8000FF" ) == 0 && tint &&
			       tint->m_colour && std::strcmp( tint->m_swatch, "#11223344" ) == 0 && word && !word->m_colour &&
			       opacity && !opacity->m_colour;
		}

		// the picker on a setting with a paired opacity, and the row's own field.
		bool colour_writes_paired( settings::SettingsScreen& screen, Config& config, const colour_settings_t& ids ) {
			const settings::SettingsModel& model  = screen.model( );
			const setting_id_t             colour = ids.m_colour;
			ColourPicker&                  picker = screen.colours( );

			// the picker writes the setting's own format, and the paired opacity.
			const bool opened = picker.open( static_cast< std::int32_t >( colour ) ) && picker.channel_count( ) == 4 &&
			                    std::strcmp( picker.hex( ), "#FF8000" ) == 0;
			picker.drag_alpha( 0.0f );
			picker.typed( 0, "#0f0" );
			const bool written = std::strcmp( config.text( colour ), "#00FF00" ) == 0 &&
			                     config.integer( ids.m_opacity ) == 0 &&
			                     std::strcmp( row_of( model, colour )->m_swatch, "#00FF0000" ) == 0;

			// a change from elsewhere (its Reset) shows in the open picker.
			config.set_integer( ids.m_opacity, 255 );
			screen.model( ).reset( colour );
			const bool reset = std::strcmp( picker.hex( ), "#FFFFFF" ) == 0 && picker.colour( ).m_a == 255;

			// the row's own field: normalised, or shown again.
			picker.set_text( static_cast< std::int32_t >( colour ), " 4080ff " );
			const bool typed = std::strcmp( config.text( colour ), "#4080FF" ) == 0;
			picker.set_text( static_cast< std::int32_t >( colour ), "blue" );
			const bool kept = std::strcmp( config.text( colour ), "#4080FF" ) == 0;

			return opened && written && reset && typed && kept;
		}

		// settings whose own text holds the alpha.
		bool colour_writes_alpha_digits( ColourPicker& picker, Config& config, const colour_settings_t& ids ) {
			const setting_id_t tint = ids.m_tint;
			const setting_id_t blue = ids.m_blue;

			// alpha digits of its own, and no picker for a word.
			const bool tinted = picker.open( static_cast< std::int32_t >( tint ) ) && picker.channel_count( ) == 4 &&
			                    std::strcmp( picker.hex( ), "#11223344" ) == 0;
			picker.drag_area( 0.0f, 0.0f );
			const bool white = std::strcmp( config.text( tint ), "#FFFFFF44" ) == 0;
			const bool words = !picker.open( static_cast< std::int32_t >( ids.m_word ) ) && !picker.showing( );

			// "#RRGGBB" with alpha digits of its own: written only while it isn't solid.
			const bool blue_open = picker.open( static_cast< std::int32_t >( blue ) ) && picker.channel_count( ) == 4 &&
			                       std::strcmp( picker.hex( ), "#40A0FF" ) == 0;
			picker.drag_alpha( 0.5f );
			const bool see_through = std::strlen( config.text( blue ) ) == 9 &&
			                         std::strncmp( config.text( blue ), "#40A0FF", 7 ) == 0 &&
			                         std::strcmp( picker.hex( ), config.text( blue ) ) == 0;

			// solid again, the digits go.
			picker.drag_alpha( 1.0f );
			const bool solid = std::strcmp( config.text( blue ), "#40A0FF" ) == 0;

			return tinted && white && words && blue_open && see_through && solid;
		}

		bool test_settings_colour( ) {
			Ui                       ui;
			Config                   config;
			const colour_settings_t  ids    = add_colour_settings( config );
			const setting_id_t       colour = ids.m_colour;
			settings::SettingsScreen screen( config, ui );

			if( !config.set_text( colour, "#ff8000" ) || !screen.install( ) ||
			    !screen.set_colour_alpha( "crosshair_colour", "crosshair_alpha" ) ||
			    !screen.set_colour_alpha( "test_blue", nullptr ) )
				return false;

			// the section's rows.
			screen.select_section( "Crosshair" );
			const bool rows = colour_rows_listed( screen.model( ), ids );

			// what the picker and the fields write.
			ColourPicker& picker = screen.colours( );
			const bool    paired = colour_writes_paired( screen, config, ids );
			const bool    own    = colour_writes_alpha_digits( picker, config, ids );

			// leaving Settings closes it.
			picker.open( static_cast< std::int32_t >( colour ) );
			screen.close( );

			return rows && paired && own && !picker.showing( );
		}

		constexpr test_t tests[]{
		    { "colour hex", test_colour_hex },
		    { "colour channels", test_colour_channels },
		    { "colour hsv", test_colour_hsv },
		    { "colour picker", test_colour_picker },
		    { "settings colour", test_settings_colour },
		};
	}

	test_table_t colour_picker_tests( ) noexcept {
		return make_table( tests );
	}
}
