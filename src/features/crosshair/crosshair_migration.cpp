#include "crosshair_migration.h"

#include "crosshair.h"
#include "crosshair_shapes.h"

#include <algorithm>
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
					return stores_text( info ) ? value_t{ 0.0, variant.m_text ? variant.m_text : "" } : value_t{ variant.m_value, {} };
			}
			return stores_text( info ) ? value_t{ 0.0, config.text( setting ) } : value_t{ config.saved( setting ), {} };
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

		using combine_fn = std::string ( * )( const value_t* values );

		// the target (a text or choice setting) from its own value and the
		// sources', for its value and at every place any of them has one;
		// then the sources reset, when they are old ones.
		void fold( Config& config, const char* target, const char* const* sources, std::size_t count, combine_fn combine, bool reset_sources ) {
			std::vector< setting_id_t > ids{ config.find( target ) };
			for( std::size_t index = 0; index < count; ++index )
				ids.push_back( config.find( sources[ index ] ) );
			if( std::find( ids.begin( ), ids.end( ), invalid_setting ) != ids.end( ) )
				return;
			const setting_info_t& info = *config.info( ids[ 0 ] );
			if( !stores_text( info ) )
				return;

			// every place any of them has a value at, once.
			std::vector< std::string > places;
			for( const setting_id_t id : ids ) {
				for( std::size_t index = 0; index < config.variant_count( id ); ++index ) {
					setting_variant_t variant{ };
					if( config.variant( id, index, variant ) && std::find( places.begin( ), places.end( ), variant.m_place ) == places.end( ) )
						places.emplace_back( variant.m_place );
				}
			}
			const auto combined = [ & ]( const char* place ) {
				std::vector< value_t > values;
				for( const setting_id_t id : ids )
					values.push_back( value_at( config, id, place ) );
				return combine( values.data( ) );
			};

			const std::string                 own = combined( nullptr );
			std::vector< std::string >        texts;
			std::vector< const std::string* > kept;
			texts.reserve( places.size( ) );
			for( const std::string& place : places ) {
				texts.push_back( combined( place.c_str( ) ) );
				const std::string& text = texts.back( );
				if( takes( info, text ) )
					kept.push_back( &place );
				else
					texts.pop_back( );
			}
			std::vector< setting_variant_t > list;
			for( std::size_t index = 0; index < kept.size( ); ++index )
				list.push_back( { kept[ index ]->c_str( ), 0.0, texts[ index ].c_str( ) } );

			if( own != config.text( ids[ 0 ] ) && takes( info, own ) )
				config.set_text( ids[ 0 ], own.c_str( ) );
			config.set_variants( ids[ 0 ], list.data( ), list.size( ) );
			for( std::size_t index = 1; reset_sources && index < ids.size( ); ++index ) {
				config.set_variants( ids[ index ], nullptr, 0 );
				config.reset( ids[ index ] );
			}
		}

		bool is( const std::string& text, const char* what ) noexcept {
			return text == what;
		}

		// the style, the centre dot, the picture.
		std::string crosshair_style( const value_t* values ) {
			const std::string& style   = values[ 0 ].m_text;
			const std::string& picture = values[ 2 ].m_text;
			if( !picture.empty( ) && !is( picture, shapes_choice ) )
				return picture_prefix + picture;
			if( values[ 1 ].m_number != 0.0 && ( is( style, "classic" ) || is( style, "t" ) ) )
				return style + "_dot";
			return style;
		}

		// the colour and the opacity, 0 to 255.
		std::string crosshair_colour( const value_t* values ) {
			const double alpha = std::clamp( values[ 1 ].m_number, 0.0, 255.0 );
			if( alpha >= 255.0 )
				return values[ 0 ].m_text;
			std::uint32_t colour{ 0xFFFFFFFFu };
			parse_colour( values[ 0 ].m_text.c_str( ), colour );
			char text[ 16 ]{ };
			std::snprintf( text, sizeof( text ), "#%06X%02X", static_cast< unsigned >( colour & 0xFFFFFFu ), static_cast< unsigned >( alpha + 0.5 ) );
			return text;
		}

		// the style, hidden, the picture set.
		std::string quickhud_style( const value_t* values ) {
			const std::string& set = values[ 2 ].m_text;
			if( values[ 1 ].m_number != 0.0 )
				return hidden_choice;
			if( !set.empty( ) && !is( set, shapes_choice ) )
				return set_prefix + set;
			return values[ 0 ].m_text;
		}

		// the size mode and crosshair_scale's window height: one set scaled
		// the custom crosshair too, as resolution mode does now. Each fold
		// keeps the target's own value while the old ones are at their
		// defaults, so a setup saved with the new settings stays as it is.
		std::string size_mode( const value_t* values ) {
			return values[ 1 ].m_number > 0.0 ? std::string( resolution_choice ) : values[ 0 ].m_text;
		}
	}

	bool migrate_settings( Config& config ) {
		const setting_id_t version = config.find( settings_version_setting );
		if( version == invalid_setting || config.integer( version ) >= settings_version )
			return false;

		const char* style_sources[]{ centre_dot_setting, picture_setting };
		const char* colour_sources[]{ alpha_setting };
		const char* quickhud_sources[]{ hidden_setting, quickhud_picture_setting };
		const char* scale_sources[]{ scale_row };
		fold( config, style_setting, style_sources, std::size( style_sources ), &crosshair_style, true );
		fold( config, colour_setting, colour_sources, std::size( colour_sources ), &crosshair_colour, true );
		fold( config, quickhud_style_setting, quickhud_sources, std::size( quickhud_sources ), &quickhud_style, true );
		fold( config, size_mode_setting, scale_sources, std::size( scale_sources ), &size_mode, false );
		config.set_integer( version, settings_version );
		return true;
	}
}
