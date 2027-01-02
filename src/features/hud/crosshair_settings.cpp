#include "crosshair.h"

#include "crosshair_styles.h"
#include "find_or_add.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

// the crosshair's settings: adding them, and what their values mean.
namespace p2sr::crosshair {
	namespace {
		constexpr setting_choice_t scalings[]{
		    { smooth_choice, "Smooth" },
		    { point_choice, "Point (crisp)" },
		};

		constexpr const char* default_colour{ "#FFFFFF" };
		constexpr const char* default_blue{ "#40A0FF" };
		constexpr const char* default_orange{ "#FFA020" };

		// the options but the two styles, whose lists are the Crosshair's
		// own (install adds those). The layout (settings_layout.cpp) puts
		// them in their groups.
		const setting_info_t option_settings[ option_count - 2 ]{
		    { size_setting, "client", section, "Arm length", "In pixels.", setting_type_t::decimal, 6.0, 0.0, 64.0,
		      nullptr },
		    { gap_setting, "client", section, "Gap", "In pixels.", setting_type_t::decimal, 3.0, 0.0, 64.0, nullptr },
		    { thickness_setting, "client", section, "Thickness", "In pixels.", setting_type_t::decimal, 2.0,
		      thickness_step, 16.0, nullptr },
		    { outline_setting, "client", section, "Outline", "A black border, so it shows on any wall.",
		      setting_type_t::decimal, 1.0, 0.0, 4.0, nullptr },
		    { resolution_setting, "client", section, "Scale with resolution",
		      "For the crosshair and the portal indicator: their sizes are for 1080p and grow with the screen. Off: exact "
		      "pixels.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { scaling_setting, "client", section, "Scaling",
		      "Smooth softens the edges, Point keeps every edge on a whole pixel.", setting_type_t::choice, 0.0, 0.0,
		      0.0, smooth_choice, scalings, std::size( scalings ) },
		    { colour_setting, "client", section, "Colour", "", setting_type_t::text, 0.0, 0.0, 0.0, default_colour },
		    { blue_setting, "client", section, "Blue portal colour", "", setting_type_t::text, 0.0, 0.0, 0.0,
		      default_blue },
		    { orange_setting, "client", section, "Orange portal colour", "", setting_type_t::text, 0.0, 0.0, 0.0,
		      default_orange },
		};

		// the settings before the one compact set, hidden: only folded into the ones above (crosshair_migration.h),
		// then reset. The pictures and the size mode as text, so a value no longer offered still reads; the switches,
		// the thickness and the window height with their old defaults and ranges.
		const setting_info_t old_settings[]{
		    { old_crosshair_row, "client", section, "Custom crosshair", "Folded into the style.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { old_indicator_row, "client", section, "Custom portal indicator", "Folded into the portal indicator style.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { old_thickness_setting, "client", section, "Thickness", "Folded into the thickness, in its steps.",
		      setting_type_t::decimal, 2.0, 0.25, 16.0, nullptr },
		    { size_mode_setting, "client", section, "Size mode", "Folded into Scale with resolution.",
		      setting_type_t::text, 0.0, 0.0, 0.0, nullptr },
		    { scale_row, "client", section, "Window height", "Folded into the crosshair size.", setting_type_t::integer,
		      0.0, 0.0, 4320.0, nullptr },
		    { alpha_setting, "client", section, "Opacity", "Folded into the colour.", setting_type_t::integer, 255.0,
		      0.0, 255.0, nullptr },
		    { centre_dot_setting, "client", section, "Centre dot", "Folded into the style.", setting_type_t::toggle,
		      0.0, 0.0, 0.0, nullptr },
		    { hidden_setting, "client", section, "Hide the portal indicator", "Folded into the portal indicator style.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { picture_setting, "client", section, "Crosshair picture", "Folded into the style.", setting_type_t::text,
		      0.0, 0.0, 0.0, shapes_choice },
		    { quickhud_picture_setting, "client", section, "Portal indicator pictures",
		      "Folded into the portal indicator style.", setting_type_t::text, 0.0, 0.0, 0.0, shapes_choice },
		    { settings_version_setting, "client", section, "Crosshair settings version",
		      "How far the old settings are folded in.", setting_type_t::integer, 0.0, 0.0, 1000.0, nullptr },
		};

		float decimal_or( const Config& config, const char* name, float fallback ) noexcept {
			const setting_id_t setting = config.find( name );
			return setting == invalid_setting ? fallback : config.decimal( setting );
		}

		const char* text_or( const Config& config, const char* name, const char* fallback ) noexcept {
			const setting_id_t setting = config.find( name );
			return setting == invalid_setting ? fallback : config.text( setting );
		}

		std::uint32_t colour_or( const Config& config, const char* name, const char* fallback ) noexcept {
			std::uint32_t colour{ };
			if( !parse_colour( text_or( config, name, fallback ), colour ) )
				parse_colour( fallback, colour );

			return colour;
		}

		scaling_t scaling_of( const Config& config ) noexcept {
			return std::strcmp( text_or( config, scaling_setting, smooth_choice ), point_choice ) == 0
			           ? scaling_t::point
			           : scaling_t::smooth;
		}

		// a picture's style reads as the classic shape, which isn't drawn then.
		crosshair_style_t crosshair_style_of( const char* style ) noexcept {
			if( std::strcmp( style, "t" ) == 0 || std::strcmp( style, "t_dot" ) == 0 )
				return crosshair_style_t::t_shape;

			if( std::strcmp( style, "dot" ) == 0 )
				return crosshair_style_t::dot;

			return crosshair_style_t::classic;
		}

		quickhud_style_t quickhud_style_of( const char* style ) noexcept {
			if( std::strcmp( style, "bars" ) == 0 )
				return quickhud_style_t::bars;

			if( std::strcmp( style, "squares" ) == 0 )
				return quickhud_style_t::squares;

			return quickhud_style_t::brackets;
		}
	}

	crosshair_options_t crosshair_options( const Config& config ) noexcept {
		crosshair_options_t options{ };

		// the style, and whether it has a dot.
		const char* style    = text_or( config, style_setting, "classic" );
		options.m_style      = crosshair_style_of( style );
		options.m_centre_dot = std::strcmp( style, "classic_dot" ) == 0 || std::strcmp( style, "t_dot" ) == 0;

		// the sizes.
		options.m_size      = decimal_or( config, size_setting, options.m_size );
		options.m_gap       = decimal_or( config, gap_setting, options.m_gap );
		options.m_thickness = decimal_or( config, thickness_setting, options.m_thickness );
		options.m_outline   = decimal_or( config, outline_setting, options.m_outline );

		// how it is drawn.
		options.m_colour  = colour_or( config, colour_setting, default_colour );
		options.m_scaling = scaling_of( config );

		// how wide a picture is.
		const setting_id_t pixels = config.find( pixels_row );
		if( pixels != invalid_setting )
			options.m_pixels = static_cast< float >( config.integer( pixels ) );

		return options;
	}

	quickhud_options_t quickhud_options( const Config& config ) noexcept {
		quickhud_options_t options{ };

		const char* style = text_or( config, quickhud_style_setting, "brackets" );
		options.m_style   = quickhud_style_of( style );

		options.m_blue    = colour_or( config, blue_setting, default_blue );
		options.m_orange  = colour_or( config, orange_setting, default_orange );
		options.m_scaling = scaling_of( config );

		return options;
	}

	const char* chosen_picture( const Config& config ) noexcept {
		const char* style = text_or( config, style_setting, "" );
		return starts_with( style, picture_prefix ) ? style + std::strlen( picture_prefix ) : "";
	}

	const char* chosen_set( const Config& config ) noexcept {
		const char* style = text_or( config, quickhud_style_setting, "" );
		return starts_with( style, set_prefix ) ? style + std::strlen( set_prefix ) : "";
	}

	bool resolution_mode( const Config& config ) noexcept {
		const setting_id_t setting = config.find( resolution_setting );
		return setting != invalid_setting && config.toggle( setting );
	}

	float resolution_scale( bool resolution, float height ) noexcept {
		return resolution && height > 0.0f ? height / resolution_height : 1.0f;
	}

	float snapped_thickness( double thickness ) noexcept {
		return thickness_step * static_cast< float >( std::max( 1.0, std::round( thickness / thickness_step ) ) );
	}

	// -- the crosshair's own --

	// false when one was refused.
	bool Crosshair::add_settings( ) {
		// the styles list the folder's pictures and picture sets after their shapes.
		setting_info_t style{ };
		style.m_name         = style_setting;
		style.m_owner        = "client";
		style.m_section      = section;
		style.m_label        = "Style";
		style.m_description  = "The game's own, a shape, or your own .png from the folder, up to 256 pixels a side.";
		style.m_type         = setting_type_t::choice;
		style.m_default_text = stock_choice;
		style.m_choices      = m_style_choices.m_choices.data( );
		style.m_choice_count = m_style_choices.m_choices.size( );

		setting_info_t quickhud{ };
		quickhud.m_name         = quickhud_style_setting;
		quickhud.m_owner        = "client";
		quickhud.m_section      = section;
		quickhud.m_label        = "Style";
		quickhud.m_description  = "For your own pictures, add a folder with blue_empty.png, blue_placed.png, "
		                          "orange_empty.png and orange_placed.png.";
		quickhud.m_type         = setting_type_t::choice;
		quickhud.m_default_text = stock_choice;
		quickhud.m_choices      = m_quickhud_choices.m_choices.data( );
		quickhud.m_choice_count = m_quickhud_choices.m_choices.size( );

		// the options, in the order they are shown.
		std::size_t slot     = 0;
		m_settings[ slot++ ] = find_or_add( config( ), style );
		m_settings[ slot++ ] = find_or_add( config( ), quickhud );

		for( const setting_info_t& info : option_settings )
			m_settings[ slot++ ] = find_or_add( config( ), info );

		const auto options_end = m_settings.begin( ) + option_count;
		bool       added       = std::find( m_settings.begin( ), options_end, invalid_setting ) == options_end;

		// the size row sizes a crosshair picture, and the preview follows the switches; the client adds them first.
		for( const char* row : { pixels_row, crosshair_row, indicator_row } )
			m_settings[ slot++ ] = config( ).find( row );

		// the old settings, hidden.
		for( setting_info_t info : old_settings ) {
			info.m_store = setting_store_t::state;
			added        = added && find_or_add( config( ), info ) != invalid_setting;
		}

		return added;
	}

	void Crosshair::read_options( ) {
		const Config& settings = config( );

		m_options          = crosshair_options( settings );
		m_quickhud_options = quickhud_options( settings );
		m_resolution       = resolution_mode( settings );
		m_own_crosshair    = own_crosshair_style( settings );
		m_own_quickhud     = own_indicator_style( settings );
		m_window_height    = window_height( );
		m_scale            = resolution_scale( m_resolution, m_window_height );
	}
}
