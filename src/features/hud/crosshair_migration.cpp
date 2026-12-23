#include "crosshair_migration.h"

#include "crosshair.h"
#include "crosshair_shapes.h"
#include "feature_table.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::crosshair {
	namespace {
		// a setting's value at one place: its number (toggle, integer,
		// decimal) or its text (text, choice).
		struct value_t {
			double      m_number;
			std::string m_text;
		};

		bool stores_text( const setting_info_t& info ) noexcept {
			return info.m_type == setting_type_t::text || info.m_type == setting_type_t::choice;
		}

		// the value where place holds, or the setting's own for none or
		// no value there.
		value_t value_at( const Config& config, setting_id_t setting, const char* place ) {
			const setting_info_t& info = *config.info( setting );

			for( std::size_t index = 0; place && index < config.variant_count( setting ); ++index ) {
				setting_variant_t variant{ };
				if( config.variant( setting, index, variant ) && std::strcmp( variant.m_place, place ) == 0 )
					return stores_text( info ) ? value_t{ 0.0, variant.m_text ? variant.m_text : "" }
					                           : value_t{ variant.m_value, {} };
			}

			return stores_text( info ) ? value_t{ 0.0, config.text( setting ) }
			                           : value_t{ config.saved( setting ), {} };
		}

		// whether a text setting can take text: a choice only one it offers.
		bool takes( const setting_info_t& info, const std::string& text ) noexcept {
			if( info.m_type != setting_type_t::choice )
				return true;

			for( std::size_t index = 0; index < info.m_choice_count && info.m_choices[ index ].m_id; ++index ) {
				if( text == info.m_choices[ index ].m_id )
					return true;
			}

			return false;
		}

		// what the combinations read besides the values: a picture's width.
		struct picture_widths_t {
			picture_width_fn m_width;
			void*            m_context;
		};

		using combine_fn = value_t ( * )( const value_t* values, const picture_widths_t& widths );

		// a number setting set to value by its type; false when it refuses it.
		bool set_number_value( Config& config, setting_id_t setting, setting_type_t type, double value ) {
			switch( type ) {
			case setting_type_t::toggle:
				return config.set_toggle( setting, value != 0.0 );
			case setting_type_t::integer:
				return config.set_integer( setting, static_cast< std::int32_t >( value ) );
			case setting_type_t::decimal:
				return config.set_decimal( setting, static_cast< float >( value ) );
			default:
				return false;
			}
		}

		// the target from its own value and the sources', for its value and
		// at every place any of them has one.
		void fold( Config& config, const char* target, const char* const* sources, std::size_t count,
		           combine_fn combine, const picture_widths_t& widths ) {
			std::vector< setting_id_t > ids{ config.find( target ) };

			for( std::size_t index = 0; index < count; ++index )
				ids.push_back( config.find( sources[ index ] ) );

			if( std::find( ids.begin( ), ids.end( ), invalid_setting ) != ids.end( ) )
				return;

			const setting_info_t& info    = *config.info( ids[ 0 ] );
			const bool            is_text = stores_text( info );

			// every place any of them has a value at, once.
			std::vector< std::string > places;

			for( const setting_id_t id : ids ) {
				for( std::size_t index = 0; index < config.variant_count( id ); ++index ) {
					setting_variant_t variant{ };
					if( config.variant( id, index, variant ) &&
					    std::find( places.begin( ), places.end( ), variant.m_place ) == places.end( ) )
						places.emplace_back( variant.m_place );
				}
			}

			const auto combined = [ & ]( const char* place ) {
				std::vector< value_t > values;

				for( const setting_id_t id : ids )
					values.push_back( value_at( config, id, place ) );

				return combine( values.data( ), widths );
			};

			const value_t                     own = combined( nullptr );
			std::vector< value_t >            values;
			std::vector< const std::string* > kept;
			values.reserve( places.size( ) );

			for( const std::string& place : places ) {
				values.push_back( combined( place.c_str( ) ) );

				if( !is_text || takes( info, values.back( ).m_text ) )
					kept.push_back( &place );
				else
					values.pop_back( );
			}

			std::vector< setting_variant_t > list;

			for( std::size_t index = 0; index < kept.size( ); ++index )
				list.push_back(
				    { kept[ index ]->c_str( ), values[ index ].m_number, values[ index ].m_text.c_str( ) } );

			if( is_text && own.m_text != config.text( ids[ 0 ] ) && takes( info, own.m_text ) )
				config.set_text( ids[ 0 ], own.m_text.c_str( ) );
			else if( !is_text && own.m_number != config.saved( ids[ 0 ] ) )
				set_number_value( config, ids[ 0 ], info.m_type, own.m_number );

			config.set_variants( ids[ 0 ], list.data( ), list.size( ) );
		}

		value_t text_value( std::string text ) {
			return { 0.0, std::move( text ) };
		}

		value_t number_value( double number ) {
			return { number, {} };
		}

		bool is( const std::string& text, const char* what ) noexcept {
			return text == what;
		}

		// the style, the centre dot, the picture.
		value_t crosshair_style( const value_t* values, const picture_widths_t& ) {
			const std::string& style   = values[ 0 ].m_text;
			const std::string& picture = values[ 2 ].m_text;
			if( !picture.empty( ) && !is( picture, shapes_choice ) )
				return text_value( picture_prefix + picture );

			if( values[ 1 ].m_number != 0.0 && ( is( style, "classic" ) || is( style, "t" ) ) )
				return text_value( style + "_dot" );

			return text_value( style );
		}

		// the colour and the opacity, 0 to 255.
		value_t crosshair_colour( const value_t* values, const picture_widths_t& ) {
			const double alpha = std::clamp( values[ 1 ].m_number, 0.0, 255.0 );
			if( alpha >= 255.0 )
				return values[ 0 ];

			std::uint32_t colour{ 0xFFFFFFFFu };
			parse_colour( values[ 0 ].m_text.c_str( ), colour );
			char out[ 16 ]{ };
			std::snprintf( out, sizeof( out ), "#%06X%02X", static_cast< unsigned >( colour & 0xFFFFFFu ),
			               static_cast< unsigned >( alpha + 0.5 ) );

			return text_value( out );
		}

		// the style, hidden, the picture set.
		value_t quickhud_style( const value_t* values, const picture_widths_t& ) {
			const std::string& set = values[ 2 ].m_text;

			if( values[ 1 ].m_number != 0.0 )
				return text_value( hidden_choice );

			if( !set.empty( ) && !is( set, shapes_choice ) )
				return text_value( set_prefix + set );

			return values[ 0 ];
		}

		// Each fold below keeps the target's own value while the old ones
		// are at their defaults, so a setup saved with the new settings stays
		// as it is.

		// the thickness and the old one, snapped to the steps.
		value_t thickness( const value_t* values, const picture_widths_t& ) {
			return number_value( snapped_thickness( values[ 1 ].m_number != crosshair_options_t{ }.m_thickness
			                                            ? values[ 1 ].m_number
			                                            : values[ 0 ].m_number ) );
		}

		bool scaled( const value_t& mode, const value_t& height ) {
			return is( mode.m_text, resolution_choice ) || height.m_number > 0.0;
		}

		// Scale with resolution, the size mode and the window height: either
		// scaled the custom crosshair before.
		value_t resolution( const value_t* values, const picture_widths_t& ) {
			return scaled( values[ 1 ], values[ 2 ] ) ? number_value( 1.0 ) : values[ 0 ];
		}

		// the crosshair size, the window height, the size mode, the style. A
		// window height H drew the stock crosshair stock × screen / H, which
		// is stock × 1080 / H in 1080p pixels; a picture was drawn its width,
		// with the size mode scaled by the screen over H (1080 while H was 0),
		// so in 1080p pixels its width × 1080 / H.
		value_t pixels( const value_t* values, const picture_widths_t& widths ) {
			const feature_info_t& row    = feature_info( feature_t::crosshair_pixels );
			const double          height = values[ 1 ].m_number;
			const std::string&    style  = values[ 3 ].m_text;
			const std::string     picture =
                style.rfind( picture_prefix, 0 ) == 0 ? style.substr( std::strlen( picture_prefix ) ) : std::string( );
			const std::int32_t width =
			    !picture.empty( ) && widths.m_width ? widths.m_width( widths.m_context, picture.c_str( ) ) : 0;
			double across = 0.0;

			if( width > 0 )
				across = scaled( values[ 2 ], values[ 1 ] )
				             ? width * resolution_height / ( height > 0.0 ? height : resolution_height )
				             : width;
			else if( height > 0.0 )
				across = row.m_default * resolution_height / height;
			else
				return values[ 0 ];

			return number_value( std::clamp( std::round( across ), 1.0, static_cast< double >( row.m_maximum ) ) );
		}
	}

	bool migrate_settings( Config& config, picture_width_fn picture_width, void* context ) {
		const setting_id_t version = config.find( settings_version_setting );
		if( version == invalid_setting || config.integer( version ) >= settings_version )
			return false;

		const picture_widths_t widths{ picture_width, context };
		const char*            style_sources[]{ centre_dot_setting, picture_setting };
		const char*            colour_sources[]{ alpha_setting };
		const char*            quickhud_sources[]{ hidden_setting, quickhud_picture_setting };
		const char*            thickness_sources[]{ old_thickness_setting };
		const char*            resolution_sources[]{ size_mode_setting, scale_row };
		const char*            pixels_sources[]{ scale_row, size_mode_setting, style_setting };
		fold( config, style_setting, style_sources, std::size( style_sources ), &crosshair_style, widths );
		fold( config, colour_setting, colour_sources, std::size( colour_sources ), &crosshair_colour, widths );
		fold( config, quickhud_style_setting, quickhud_sources, std::size( quickhud_sources ), &quickhud_style,
		      widths );
		fold( config, thickness_setting, thickness_sources, std::size( thickness_sources ), &thickness, widths );
		fold( config, resolution_setting, resolution_sources, std::size( resolution_sources ), &resolution, widths );
		fold( config, pixels_row, pixels_sources, std::size( pixels_sources ), &pixels, widths );

		// the old ones reset, so they leave the files.
		const char* old[]{ centre_dot_setting,       picture_setting,       alpha_setting,     hidden_setting,
		                   quickhud_picture_setting, old_thickness_setting, size_mode_setting, scale_row };

		for( const char* name : old ) {
			const setting_id_t setting = config.find( name );
			if( setting != invalid_setting ) {
				config.set_variants( setting, nullptr, 0 );
				config.reset( setting );
			}
		}

		config.set_integer( version, settings_version );
		return true;
	}
}
