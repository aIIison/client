#include "hud_layouts_file.h"

#include "text.h"

#include <cmath>
#include <utility>

namespace p2sr::hud {
	namespace {
		json::value_t object( ) {
			json::value_t value;
			value.m_type = json::type_t::object;

			return value;
		}

		void add( json::value_t& object, const char* key, json::value_t value ) {
			object.m_keys.emplace_back( key );
			object.m_items.push_back( std::move( value ) );
		}

		json::value_t boolean( bool flag ) {
			json::value_t value;
			value.m_type    = json::type_t::boolean;
			value.m_boolean = flag;

			return value;
		}

		json::value_t integer( std::int32_t number ) {
			json::value_t value;
			value.m_type     = json::type_t::number;
			value.m_integral = true;
			value.m_integer  = number;
			value.m_number   = number;

			return value;
		}

		// a float as the shortest decimal that reads back the same, so 0.025f
		// is written 0.025.
		json::value_t decimal( float number ) {
			json::value_t value;
			value.m_type = json::type_t::number;
			parse_decimal( format_decimal( number ), value.m_number );

			return value;
		}

		json::value_t string( const char* text ) {
			json::value_t value;
			value.m_type = json::type_t::string;
			value.m_text = text;

			return value;
		}

		// the scalars and objects element_fields builds, and whatever a
		// kept element holds.
		void write_value( json::writer_t& writer, const json::value_t& value ) {
			switch( value.m_type ) {
			case json::type_t::null:
				writer.null( );

				return;
			case json::type_t::boolean:
				writer.boolean( value.m_boolean );

				return;
			case json::type_t::number:
				if( value.m_integral )
					writer.integer( value.m_integer );
				else
					writer.number( value.m_number );

				return;
			case json::type_t::string:
				writer.string( value.m_text );

				return;
			case json::type_t::array:
				writer.begin_array( );

				for( const json::value_t& item : value.m_items )
					write_value( writer, item );

				writer.end_array( );
				return;
			case json::type_t::object:
				writer.begin_object( );

				for( std::size_t index = 0; index < value.m_items.size( ); ++index ) {
					writer.key( value.m_keys[ index ] );
					write_value( writer, value.m_items[ index ] );
				}

				writer.end_object( );
				return;
			}
		}

		// an offset field in [-1, 1].
		void read_offset( const json::value_t& fields, const char* key, float& offset ) {
			const json::value_t* field = json::member( fields, key );
			if( field && field->m_type == json::type_t::number && std::fabs( field->m_number ) <= 1.0 )
				offset = static_cast< float >( field->m_number );
		}
	}

	bool read_layouts( const std::string& text, stored_layouts_t& out ) {
		out = { };
		json::value_t document;

		if( !json::parse( text.c_str( ), text.size( ), document ) || document.m_type != json::type_t::object ||
		    json::integer( document, "version" ) != layouts_file_version )
			return false;

		const json::value_t* layouts = json::member( document, "layouts" );

		for( std::size_t index = 0;
		     layouts && layouts->m_type == json::type_t::object && index < layouts->m_items.size( ); ++index ) {
			layout_id_t          id{ };
			const json::value_t& layout = layouts->m_items[ index ];
			if( !layout_named( layouts->m_keys[ index ].c_str( ), id ) || layout.m_type != json::type_t::object )
				continue;

			stored_layout_t& stored       = out[ static_cast< std::size_t >( id ) ];
			stored.m_name                 = json::text( layout, "name" );
			const json::value_t* elements = json::member( layout, "elements" );

			for( std::size_t element = 0;
			     elements && elements->m_type == json::type_t::object && element < elements->m_items.size( );
			     ++element ) {
				if( elements->m_items[ element ].m_type != json::type_t::object )
					continue;

				stored.m_ids.push_back( elements->m_keys[ element ] );
				stored.m_fields.push_back( elements->m_items[ element ] );
			}
		}

		return true;
	}

	std::string write_layouts( const stored_layouts_t& layouts ) {
		json::writer_t writer;
		writer.begin_object( );
		writer.member( "version", layouts_file_version );
		writer.key( "layouts" );
		writer.begin_object( );

		for( std::size_t index = 0; index < layout_count; ++index ) {
			const stored_layout_t& layout = layouts[ index ];
			if( layout.m_name.empty( ) && layout.m_ids.empty( ) )
				continue;

			writer.key( layout_name( static_cast< layout_id_t >( index ) ) );
			writer.begin_object( );

			if( !layout.m_name.empty( ) )
				writer.member( "name", layout.m_name );

			if( !layout.m_ids.empty( ) ) {
				writer.key( "elements" );
				writer.begin_object( );

				for( std::size_t element = 0; element < layout.m_ids.size( ) && element < layout.m_fields.size( );
				     ++element ) {
					writer.key( layout.m_ids[ element ] );
					write_value( writer, layout.m_fields[ element ] );
				}

				writer.end_object( );
			}

			writer.end_object( );
		}

		writer.end_object( );
		writer.end_object( );

		return writer.str( ) + "\n";
	}

	json::value_t element_fields( const placement_t& placement, const placement_t& fallback,
	                              const option_table_t& table, const option_values_t& values ) {
		json::value_t fields = object( );

		if( placement.m_visible != fallback.m_visible )
			add( fields, "shown", boolean( placement.m_visible ) );

		if( placement.m_layout.m_anchor != fallback.m_layout.m_anchor ) {
			const char* anchor = anchor_name( placement.m_layout.m_anchor );
			add( fields, "anchor", string( anchor ? anchor : "top_left" ) );
		}

		// within same_placement's tolerance is the same place.
		if( std::fabs( placement.m_layout.m_x - fallback.m_layout.m_x ) >= 1e-4f )
			add( fields, "x", decimal( placement.m_layout.m_x ) );

		if( std::fabs( placement.m_layout.m_y - fallback.m_layout.m_y ) >= 1e-4f )
			add( fields, "y", decimal( placement.m_layout.m_y ) );

		json::value_t options = object( );

		for( std::size_t index = 0; index < table.count( ) && index < max_options; ++index ) {
			const option_t& option = *table.at( index );
			if( values[ index ] == option.m_default || !valid_value( option, values[ index ] ) )
				continue;

			if( option.m_type == option_type_t::toggle )
				add( options, option.m_id, boolean( values[ index ] != 0 ) );
			else if( option.m_type == option_type_t::choice )
				add( options, option.m_id, string( option.m_choices[ values[ index ] ].m_id ) );
			else
				add( options, option.m_id, integer( values[ index ] ) );
		}

		if( !options.m_items.empty( ) )
			add( fields, "options", std::move( options ) );

		return fields;
	}

	void read_fields( const json::value_t& fields, const option_table_t& table, placement_t& placement,
	                  option_values_t& values ) {
		if( fields.m_type != json::type_t::object )
			return;

		const json::value_t* shown = json::member( fields, "shown" );
		if( shown && shown->m_type == json::type_t::boolean )
			placement.m_visible = shown->m_boolean;

		const json::value_t* anchor = json::member( fields, "anchor" );
		if( anchor && anchor->m_type == json::type_t::string )
			anchor_named( anchor->m_text.c_str( ), placement.m_layout.m_anchor );

		read_offset( fields, "x", placement.m_layout.m_x );
		read_offset( fields, "y", placement.m_layout.m_y );

		const json::value_t* options = json::member( fields, "options" );

		for( std::size_t index = 0;
		     options && options->m_type == json::type_t::object && index < options->m_items.size( ); ++index ) {
			const std::size_t at = table.find( options->m_keys[ index ].c_str( ) );
			if( at >= table.count( ) || at >= max_options )
				continue;

			const option_t&      option = *table.at( at );
			const json::value_t& value  = options->m_items[ index ];
			std::int32_t         parsed{ -1 };

			if( option.m_type == option_type_t::toggle && value.m_type == json::type_t::boolean )
				parsed = value.m_boolean ? 1 : 0;
			else if( option.m_type == option_type_t::choice && value.m_type == json::type_t::string ) {
				for( std::size_t choice = 0; choice < option.m_choice_count; ++choice ) {
					if( value.m_text == option.m_choices[ choice ].m_id )
						parsed = static_cast< std::int32_t >( choice );
				}
			}
			else if( option.m_type == option_type_t::number && value.m_type == json::type_t::number &&
			         value.m_integral && value.m_integer >= INT32_MIN && value.m_integer <= INT32_MAX )
				parsed = static_cast< std::int32_t >( value.m_integer );

			if( valid_value( option, parsed ) )
				values[ at ] = parsed;
		}
	}
}
