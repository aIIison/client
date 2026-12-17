#include "routes.h"

#include "json.h"
#include "snap_math.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace p2sr::viewsnaps {
	namespace {
		constexpr const char* kind_words[]{ "full", "pitch_only", "yaw_only", "turn", "fixed" };

		std::string number_text( double value ) {
			char text[ 32 ];
			std::snprintf( text, sizeof( text ), "%.9g", value );
			return text;
		}

		bool parse_kind( const std::string& word, snap_kind_t& out ) noexcept {
			for( std::size_t index = 0; index < std::size( kind_words ); ++index ) {
				if( word == kind_words[ index ] ) {
					out = static_cast< snap_kind_t >( index );
					return true;
				}
			}

			return false;
		}

		float finite_number( const json::value_t& object, const char* key ) noexcept {
			const double value = json::number( object, key );
			return std::isfinite( value ) ? static_cast< float >( value ) : 0.0f;
		}
	}

	bool route_holds( const snap_route_t& route, const settings::here_t& here, const std::string& category ) noexcept {
		if( !settings::place_holds( route.m_places, here ) )
			return false;

		return route.m_category.empty( ) || ( category == route.m_category ) != route.m_not_category;
	}

	std::string routes_text( const std::vector< snap_route_t >& routes ) {
		std::string out = "[";
		for( const snap_route_t& route : routes ) {
			out += out.size( ) > 1 ? ", " : "";
			out += "{ \"name\": " + json::quoted( route.m_name ) + ", \"only_in\": " + json::quoted( settings::condition_words( route.m_places.m_where ) ) + ", \"maps\": [";
			for( std::size_t index = 0; index < route.m_places.m_maps.size( ); ++index )
				out += ( index ? ", " : "" ) + json::quoted( route.m_places.m_maps[ index ] );
			out += "], \"category\": " + json::quoted( route.m_category ) + ", \"not_category\": " + ( route.m_not_category ? "true" : "false" ) +
			       ", \"choice\": " + json::quoted( route.m_choice ) + ", \"variant\": " + json::quoted( route.m_variant ) + ", \"intro\": " + json::quoted( route.m_intro ) +
			       ", \"auto_arm\": " + ( route.m_auto_arm ? "true" : "false" ) + ", \"steps\": [";
			for( std::size_t index = 0; index < route.m_steps.size( ); ++index ) {
				const snap_step_t& step = route.m_steps[ index ];
				out += std::string{ index ? ", " : "" } + "{ \"kind\": " + json::quoted( kind_words[ static_cast< std::size_t >( step.m_kind ) ] ) +
				       ", \"from_pitch\": " + number_text( step.m_from_pitch ) + ", \"from_yaw\": " + number_text( step.m_from_yaw ) + ", \"to_pitch\": " + number_text( step.m_to_pitch ) +
				       ", \"to_yaw\": " + number_text( step.m_to_yaw ) + ", \"mini\": " + number_text( step.m_mini ) + ", \"turn\": " + number_text( step.m_turn ) +
				       ", \"divider\": " + std::to_string( step.m_divider ) + ", \"hint\": " + json::quoted( step.m_hint ) + " }";
			}
			out += "] }";
		}

		return out + "]";
	}

	std::vector< snap_route_t > parse_routes( const char* text ) {
		std::vector< snap_route_t > routes;
		json::value_t               root;
		if( !text || !json::parse( text, std::strlen( text ), root ) || root.m_type != json::type_t::array )
			return routes;

		for( const json::value_t& item : root.m_items ) {
			if( routes.size( ) >= max_player_routes || item.m_type != json::type_t::object )
				break;

			snap_route_t route;
			route.m_name              = json::text( item, "name" );
			route.m_places.m_where    = settings::parse_condition( json::text( item, "only_in" ).c_str( ) );
			const json::value_t* maps = json::member( item, "maps" );
			for( std::size_t index = 0; maps && maps->m_type == json::type_t::array && index < maps->m_items.size( ); ++index ) {
				if( maps->m_items[ index ].m_type == json::type_t::string && !maps->m_items[ index ].m_text.empty( ) )
					route.m_places.m_maps.push_back( maps->m_items[ index ].m_text );
			}
			route.m_category           = json::text( item, "category" );
			route.m_not_category       = json::boolean( item, "not_category" );
			route.m_choice             = json::text( item, "choice" );
			route.m_variant            = json::text( item, "variant" );
			route.m_intro              = json::text( item, "intro" );
			route.m_auto_arm           = json::boolean( item, "auto_arm", true );
			const json::value_t* steps = json::member( item, "steps" );
			for( std::size_t index = 0; steps && steps->m_type == json::type_t::array && index < steps->m_items.size( ) && route.m_steps.size( ) < max_steps; ++index ) {
				const json::value_t& each = steps->m_items[ index ];
				snap_step_t          step;
				if( !parse_kind( json::text( each, "kind" ), step.m_kind ) )
					continue;
				step.m_from_pitch      = finite_number( each, "from_pitch" );
				step.m_from_yaw        = finite_number( each, "from_yaw" );
				step.m_to_pitch        = finite_number( each, "to_pitch" );
				step.m_to_yaw          = finite_number( each, "to_yaw" );
				step.m_mini            = finite_number( each, "mini" );
				step.m_turn            = finite_number( each, "turn" );
				const std::int64_t div = json::integer( each, "divider" );
				step.m_divider         = div > 0 && div <= 0xFFFFFFFF ? static_cast< std::uint32_t >( div ) : 0;
				step.m_hint            = json::text( each, "hint" );
				route.m_steps.push_back( std::move( step ) );
			}
			// a route names a map: one for no map would hold nowhere.
			if( !route.m_name.empty( ) && !route.m_places.m_maps.empty( ) )
				routes.push_back( std::move( route ) );
		}

		return routes;
	}

	snap_step_t recorded_step( float from_pitch, float from_yaw, float to_pitch, float to_yaw ) noexcept {
		snap_step_t step;
		step.m_from_pitch = clamp_pitch( from_pitch );
		step.m_from_yaw   = wrap_yaw( from_yaw );
		step.m_to_pitch   = clamp_pitch( to_pitch );
		step.m_to_yaw     = wrap_yaw( to_yaw );
		step.m_kind       = snap_kind_t::full;
		step.m_hint       = direction_hint( step );
		return step;
	}

	std::string direction_hint( const snap_step_t& step ) {
		snap_values_t values;
		if( step.m_kind == snap_kind_t::turn || step.m_kind == snap_kind_t::fixed || !snap_values( step, 1.0f, 1, values ) )
			return "Move the mouse";

		std::string hint;
		if( values.m_counts_y != 0 )
			hint = std::to_string( values.m_counts_y < 0 ? -values.m_counts_y : values.m_counts_y ) + ( values.m_counts_y < 0 ? " up" : " down" );
		if( values.m_counts_x != 0 )
			hint += ( hint.empty( ) ? "" : " " ) + std::to_string( values.m_counts_x < 0 ? -values.m_counts_x : values.m_counts_x ) + ( values.m_counts_x < 0 ? " left" : " right" );
		return hint.empty( ) ? "Hold still" : hint;
	}

	std::string pick_key( const snap_route_t& route ) {
		if( !route.m_builtin )
			return "yours:" + route.m_name;
		return "srconfigs:" + ( route.m_choice.empty( ) ? route.m_name : route.m_choice + "=" + route.m_variant );
	}

	std::string picks_set( const std::string& text, const std::string& map, const std::string& key ) {
		std::string result;
		std::size_t at = 0;
		while( at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );
			const std::string line = text.substr( at, end - at );
			if( !line.empty( ) && line.compare( 0, map.size( ) + 1, map + " " ) != 0 )
				result += line + "\n";
			at = end + 1;
		}
		if( !map.empty( ) && !key.empty( ) )
			result += map + " " + key + "\n";
		return result;
	}

	std::string picks_get( const std::string& text, const std::string& map ) {
		std::size_t at = 0;
		while( !map.empty( ) && at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );
			if( text.compare( at, map.size( ) + 1, map + " " ) == 0 )
				return text.substr( at + map.size( ) + 1, end - at - map.size( ) - 1 );
			at = end + 1;
		}

		return { };
	}

	const char* kind_label( snap_kind_t kind ) noexcept {
		for( const kind_info_t& info : kind_infos ) {
			if( info.m_kind == kind )
				return info.m_label;
		}

		return "Full";
	}

	bool kind_pickable( snap_kind_t kind ) noexcept {
		for( const kind_info_t& info : kind_infos ) {
			if( info.m_kind == kind )
				return info.m_pickable;
		}

		return false;
	}
}
