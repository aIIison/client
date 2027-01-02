#include "crosshair_migration.h"

#include "crosshair.h"
#include "crosshair_pictures.h"
#include "crosshair_shapes.h"
#include "feature_table.h"
#include "setting_info.h"
#include "settings/settings_screen.h"
#include "text.h"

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

		value_t text_value( std::string text ) {
			return { 0.0, std::move( text ) };
		}

		value_t number_value( double number ) {
			return { number, {} };
		}

		// the value where place holds, or the setting's own for none or
		// no value there.
		value_t value_at( const Config& config, setting_id_t setting, const char* place ) {
			const bool is_text = stores_text( *config.info( setting ) );

			// has it a value at that place?
			for( std::size_t index = 0; place && index < config.variant_count( setting ); ++index ) {
				setting_variant_t variant{ };
				if( !config.variant( setting, index, variant ) || std::strcmp( variant.m_place, place ) != 0 )
					continue;

				if( is_text )
					return text_value( variant.m_text ? variant.m_text : "" );

				return number_value( variant.m_value );
			}

			// its own.
			return is_text ? text_value( config.text( setting ) ) : number_value( config.saved( setting ) );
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

		// a new setting's value from its own value and the old ones', in the order
		// its fold_t lists them, and from the pictures' folder.
		using combine_fn_t = value_t ( * )( const value_t* values, const std::string& pictures );

		// a new setting and the old ones folded into it; null ends the list early.
		struct fold_t {
			const char*  m_target;
			const char*  m_sources[ 3 ];
			combine_fn_t m_combine;
		};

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

		// the switches' new names in the list of favourites, each name with a comma after it.
		void rename_favourites( Config& config ) {
			const setting_id_t favourites = config.find( settings::SettingsScreen::favourites_setting );
			if( favourites == invalid_setting )
				return;

			constexpr const char* names[][ 2 ]{ { old_crosshair_row, crosshair_row }, { old_indicator_row, indicator_row } };
			std::string           list = config.text( favourites );

			for( const auto& [ old_name, name ] : names ) {
				const std::size_t at = list.find( std::string{ old_name } + "," );
				if( at != std::string::npos )
					list.replace( at, std::strlen( old_name ), name );
			}

			config.set_text( favourites, list.c_str( ) );
		}

		// what the settings make together at a place; null for their own values.
		value_t combined_at( const Config& config, const std::vector< setting_id_t >& ids, const char* place,
		                     const fold_t& row, const std::string& pictures ) {
			std::vector< value_t > values;

			for( const setting_id_t id : ids )
				values.push_back( value_at( config, id, place ) );

			return row.m_combine( values.data( ), pictures );
		}

		// every place any of the settings has a value at, once.
		std::vector< std::string > places_of( const Config& config, const std::vector< setting_id_t >& ids ) {
			std::vector< std::string > places;

			for( const setting_id_t id : ids ) {
				for( std::size_t index = 0; index < config.variant_count( id ); ++index ) {
					setting_variant_t variant{ };
					if( !config.variant( id, index, variant ) )
						continue;

					if( std::find( places.begin( ), places.end( ), variant.m_place ) == places.end( ) )
						places.emplace_back( variant.m_place );
				}
			}

			return places;
		}

		// the target from its own value and the sources', for its value and
		// at every place any of them has one.
		void fold( Config& config, const fold_t& row, const std::string& pictures ) {
			const setting_id_t          target = config.find( row.m_target );
			std::vector< setting_id_t > ids{ target };

			for( const char* source : row.m_sources ) {
				if( source )
					ids.push_back( config.find( source ) );
			}

			// all of them have to be there.
			if( std::find( ids.begin( ), ids.end( ), invalid_setting ) != ids.end( ) )
				return;

			const setting_info_t& info    = *config.info( target );
			const bool            is_text = stores_text( info );

			// the values to be, before any of them changes.
			const std::vector< std::string > places = places_of( config, ids );
			const value_t                    own    = combined_at( config, ids, nullptr, row, pictures );
			std::vector< value_t >           values;

			for( const std::string& place : places )
				values.push_back( combined_at( config, ids, place.c_str( ), row, pictures ) );

			// the ones the target takes. they point into places and values.
			std::vector< setting_variant_t > variants;

			for( std::size_t index = 0; index < places.size( ); ++index ) {
				const value_t& value = values[ index ];
				if( !is_text || takes( info, value.m_text ) )
					variants.push_back( { places[ index ].c_str( ), value.m_number, value.m_text.c_str( ) } );
			}

			// set what changed.
			if( is_text && own.m_text != config.text( target ) && takes( info, own.m_text ) )
				config.set_text( target, own.m_text.c_str( ) );
			else if( !is_text && own.m_number != config.saved( target ) )
				set_number_value( config, target, info.m_type, own.m_number );

			config.set_variants( target, variants.data( ), variants.size( ) );
		}

		// the style, the centre dot, the picture.
		value_t crosshair_style( const value_t* values, const std::string& ) {
			const std::string& style   = values[ 0 ].m_text;
			const std::string& picture = values[ 2 ].m_text;
			if( !picture.empty( ) && picture != shapes_choice )
				return text_value( picture_prefix + picture );

			const bool dot = values[ 1 ].m_number != 0.0;
			if( dot && ( style == "classic" || style == "t" ) )
				return text_value( style + "_dot" );

			return text_value( style );
		}

		// the colour and the opacity, 0 to 255.
		value_t crosshair_colour( const value_t* values, const std::string& ) {
			const double alpha = std::clamp( values[ 1 ].m_number, 0.0, 255.0 );
			if( alpha >= 255.0 )
				return values[ 0 ];

			// the opacity goes into the colour's last two digits.
			std::uint32_t colour{ 0xFFFFFFFFu };
			parse_colour( values[ 0 ].m_text.c_str( ), colour );
			char out[ 16 ]{ };
			std::snprintf( out, sizeof( out ), "#%06X%02X", static_cast< unsigned >( colour & 0xFFFFFFu ),
			               static_cast< unsigned >( alpha + 0.5 ) );

			return text_value( out );
		}

		// the style, hidden, the picture set.
		value_t quickhud_style( const value_t* values, const std::string& ) {
			const std::string& set = values[ 2 ].m_text;

			if( values[ 1 ].m_number != 0.0 )
				return text_value( hidden_choice );

			if( !set.empty( ) && set != shapes_choice )
				return text_value( set_prefix + set );

			return values[ 0 ];
		}

		// each fold below keeps the target's own value while the old ones are at
		// their defaults, so a setup saved with the new settings stays as it is.

		// the thickness and the old one, snapped to the steps.
		value_t thickness( const value_t* values, const std::string& ) {
			const double old     = values[ 1 ].m_number;
			const bool   changed = old != crosshair_options_t{ }.m_thickness;

			return number_value( snapped_thickness( changed ? old : values[ 0 ].m_number ) );
		}

		bool scaled( const value_t& mode, const value_t& height ) {
			return mode.m_text == resolution_choice || height.m_number > 0.0;
		}

		// Scale with resolution, the size mode and the window height: either
		// scaled the custom crosshair before.
		value_t resolution( const value_t* values, const std::string& ) {
			return scaled( values[ 1 ], values[ 2 ] ) ? number_value( 1.0 ) : values[ 0 ];
		}

		// how wide the crosshair picture of a style is; 0 for a shape's, and for a picture that can't be read.
		std::int32_t picture_width( const std::string& style, const std::string& pictures ) {
			if( !starts_with( style, picture_prefix ) || pictures.empty( ) )
				return 0;

			const std::string name = style.substr( std::strlen( picture_prefix ) );
			image_t           image{ };
			load_picture( pictures + "/" + picture_file( pictures, name ), image );

			return image.m_width;
		}

		// the crosshair size, the window height, the size mode, the style, in 1080p
		// pixels. a window height H drew the stock crosshair stock × screen / H, so
		// stock × 1080 / H; a picture its width, with the size mode × screen / H.
		value_t pixels( const value_t* values, const std::string& pictures ) {
			const feature_info_t& row    = feature_info( row_named( "crosshair_pixels" ) );
			const double          height = values[ 1 ].m_number;
			const std::int32_t    width  = picture_width( values[ 3 ].m_text, pictures );

			// neither a picture nor a window height: the size stays.
			if( width <= 0 && height <= 0.0 )
				return values[ 0 ];

			// how wide the crosshair was before.
			double across = width > 0 ? width : row.m_default;
			if( height > 0.0 )
				across = across * resolution_height / height;

			const double most = row.m_maximum;

			return number_value( std::clamp( std::round( across ), 1.0, most ) );
		}

		// the style, when none was set: the files leave defaults out, and these were the styles'.
		value_t was_classic( const value_t* values, const std::string& ) {
			return values[ 0 ].m_text == stock_choice ? text_value( "classic" ) : values[ 0 ];
		}

		value_t was_brackets( const value_t* values, const std::string& ) {
			return values[ 0 ].m_text == stock_choice ? text_value( "brackets" ) : values[ 0 ];
		}

		// the switch, the old one, the style: only the Hidden style hid the game's too.
		value_t indicator_switch( const value_t* values, const std::string& ) {
			const bool hidden = values[ 1 ].m_number != 0.0 && values[ 2 ].m_text == hidden_choice;
			return number_value( hidden ? 0.0 : 1.0 );
		}

		// the style, the old switch: off was the game's own.
		value_t style_drawn( const value_t* values, const std::string& ) {
			const bool drawn = values[ 1 ].m_number != 0.0 && values[ 0 ].m_text != hidden_choice;
			return drawn ? values[ 0 ] : text_value( stock_choice );
		}

		constexpr fold_t old_defaults[]{
		    { style_setting, { }, &was_classic },
		    { quickhud_style_setting, { }, &was_brackets },
		};

		// to version 3, in this order: the switch reads the style's Hidden.
		constexpr fold_t switch_folds[]{
		    { indicator_row, { old_indicator_row, quickhud_style_setting }, &indicator_switch },
		    { style_setting, { old_crosshair_row }, &style_drawn },
		    { quickhud_style_setting, { old_indicator_row }, &style_drawn },
		};

		// to version 2, in this order: the size reads the style folded before it.
		constexpr fold_t folds[]{
		    { style_setting, { centre_dot_setting, picture_setting }, &crosshair_style },
		    { colour_setting, { alpha_setting }, &crosshair_colour },
		    { quickhud_style_setting, { hidden_setting, quickhud_picture_setting }, &quickhud_style },
		    { thickness_setting, { old_thickness_setting }, &thickness },
		    { resolution_setting, { size_mode_setting, scale_row }, &resolution },
		    { pixels_row, { scale_row, size_mode_setting, style_setting }, &pixels },
		};
	}

	bool migrate_settings( Config& config, const std::string& pictures ) {
		// was it done before?
		const setting_id_t version = config.find( settings_version_setting );
		if( version == invalid_setting || config.integer( version ) >= settings_version )
			return false;

		for( const fold_t& row : old_defaults )
			fold( config, row, pictures );

		if( config.integer( version ) < 2 ) {
			for( const fold_t& row : folds )
				fold( config, row, pictures );
		}

		for( const fold_t& row : switch_folds )
			fold( config, row, pictures );

		rename_favourites( config );

		// the old ones reset, so they leave the files.
		const char* old[]{ centre_dot_setting, picture_setting, alpha_setting, hidden_setting,
		                   quickhud_picture_setting, old_thickness_setting, size_mode_setting, scale_row,
		                   old_crosshair_row, old_indicator_row };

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
