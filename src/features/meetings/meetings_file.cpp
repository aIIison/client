#include "meetings.h"

#include "files.h"
#include "json.h"
#include "text.h"

#include <cmath>
#include <filesystem>
#include <iterator>

namespace p2sr::meetings {
	namespace {
		constexpr const char* kind_names[]{ "start", "airlock", "hub_door", "exit", "sequence_end", "both_press" };
		constexpr const char* robot_names[]{ "any", "blue", "orange" };

		template < typename value_t, std::size_t count >
		bool read_name( const json::value_t& object, const char* key, const char* const ( &names )[ count ], value_t& out ) {
			const std::string text = json::text( object, key );
			for( std::size_t index = 0; index < count; ++index ) {
				if( text == names[ index ] ) {
					out = static_cast< value_t >( index );
					return true;
				}
			}
			return false;
		}

		bool read_vector( const json::value_t& object, const char* key, vector_t& out ) {
			const json::value_t* value = json::member( object, key );
			if( !value || value->m_type != json::type_t::array || value->m_items.size( ) != 3 )
				return false;
			float* axes[]{ &out.m_x, &out.m_y, &out.m_z };
			for( std::size_t index = 0; index < 3; ++index ) {
				if( value->m_items[ index ].m_type != json::type_t::number )
					return false;
				*axes[ index ] = static_cast< float >( value->m_items[ index ].m_number );
			}
			return true;
		}

		const json::value_t* array_of( const json::value_t& object, const char* key ) {
			const json::value_t* value = json::member( object, key );
			return value && value->m_type == json::type_t::array ? value : nullptr;
		}

		bool read_meeting( const json::value_t& entry, meeting_t& meeting, std::string& error ) {
			meeting.m_name  = json::text( entry, "name" );
			meeting.m_hand  = json::boolean( entry, "hand" );
			meeting.m_logic = json::text( entry, "logic" );
			meeting.m_note  = json::text( entry, "note" );
			if( meeting.m_name.empty( ) || !read_name( entry, "kind", kind_names, meeting.m_kind ) ) {
				error = "a meeting needs a name and a kind (" + meeting.m_name + ")";
				return false;
			}

			if( const json::value_t* boxes = array_of( entry, "boxes" ) ) {
				for( const json::value_t& item : boxes->m_items ) {
					box_t box;
					if( !read_name( item, "robot", robot_names, box.m_robot ) || !read_vector( item, "mins", box.m_mins ) || !read_vector( item, "maxs", box.m_maxs ) ) {
						error = meeting.m_name + ": a box needs a robot (any, blue, orange), mins and maxs";
						return false;
					}
					meeting.m_boxes.push_back( box );
				}
			}
			if( const json::value_t* presses = array_of( entry, "presses" ) ) {
				for( const json::value_t& item : presses->m_items ) {
					press_t press;
					press.m_entity = json::text( item, "entity" );
					if( press.m_entity.empty( ) || !read_vector( item, "position", press.m_position ) ) {
						error = meeting.m_name + ": a press needs an entity and a position";
						return false;
					}
					meeting.m_presses.push_back( press );
				}
			}
			meeting.m_window = static_cast< float >( json::number( entry, "window", -1.0 ) );

			if( const json::value_t* met = json::member( entry, "met" ) ) {
				meeting.m_target = json::text( *met, "target" );
				meeting.m_input  = json::text( *met, "input" );
				meeting.m_delay  = static_cast< float >( json::number( *met, "delay" ) );
				if( meeting.m_target.empty( ) || meeting.m_input.empty( ) ) {
					error = meeting.m_name + ": met needs a target and an input";
					return false;
				}
			}

			// a hand entry may lean on the map for everything; one the map
			// fills must say where it is or how it is met.
			if( !meeting.m_hand && meeting.m_kind != kind_t::start && meeting.m_target.empty( ) ) {
				error = meeting.m_name + ": no met input";
				return false;
			}
			return true;
		}

		bool read_others( const json::value_t& root, const char* key, std::vector< other_t >& out, std::string& error ) {
			const json::value_t* list = json::member( root, key );
			if( !list )
				return true;
			if( list->m_type != json::type_t::array ) {
				error = std::string( key ) + " must be a list";
				return false;
			}
			for( const json::value_t& item : list->m_items ) {
				other_t other{ json::text( item, "logic" ), json::text( item, "why" ), json::boolean( item, "hand" ) };
				if( other.m_logic.empty( ) || other.m_why.empty( ) ) {
					error = std::string( key ) + ": each needs a logic and a why";
					return false;
				}
				out.push_back( std::move( other ) );
			}
			return true;
		}

		// rounded to a hundredth: the map's own precision, so the file stays readable.
		std::string decimal( float value ) {
			return format_decimal( std::round( value * 100.0f ) / 100.0f );
		}

		std::string vector_text( const vector_t& vector ) {
			return "[ " + decimal( vector.m_x ) + ", " + decimal( vector.m_y ) + ", " + decimal( vector.m_z ) + " ]";
		}

		void write_others( const char* key, const std::vector< other_t >& list, bool last, std::string& out ) {
			out += std::string( "  \"" ) + key + "\": [";
			for( std::size_t index = 0; index < list.size( ); ++index ) {
				const other_t& other = list[ index ];
				out += std::string( index ? ",\n" : "\n" ) + "    { \"logic\": " + json::quoted( other.m_logic ) + ", \"why\": " + json::quoted( other.m_why ) +
				       ( other.m_hand ? ", \"hand\": true" : "" ) + " }";
			}
			out += list.empty( ) ? "]" : "\n  ]";
			out += last ? "\n" : ",\n";
		}
	}

	const char* kind_name( kind_t kind ) noexcept {
		const auto index = static_cast< std::size_t >( kind );
		return index < std::size( kind_names ) ? kind_names[ index ] : "";
	}

	const char* robot_name( robot_t robot ) noexcept {
		const auto index = static_cast< std::size_t >( robot );
		return index < std::size( robot_names ) ? robot_names[ index ] : "";
	}

	bool read_meetings( const char* text, std::size_t size, meetings_t& out, std::string& error ) {
		out = { };
		json::value_t root;
		if( !json::parse( text, size, root, &error ) )
			return false;
		const json::value_t* list = array_of( root, "meetings" );
		out.m_map                 = json::text( root, "map" );
		if( json::integer( root, "version" ) != version || !list || out.m_map.empty( ) ) {
			error = "not a version 1 meetings file";
			return false;
		}
		for( const json::value_t& entry : list->m_items ) {
			meeting_t meeting;
			if( !read_meeting( entry, meeting, error ) )
				return false;
			out.m_meetings.push_back( std::move( meeting ) );
		}
		return read_others( root, "not_meetings", out.m_not_meetings, error ) && read_others( root, "unclassified", out.m_unclassified, error );
	}

	std::string write_meetings( const meetings_t& meetings ) {
		std::string out = "{\n";
		out += "  \"version\": " + std::to_string( version ) + ",\n";
		out += "  \"map\": " + json::quoted( meetings.m_map ) + ",\n";
		out += "  \"meetings\": [";
		for( std::size_t index = 0; index < meetings.m_meetings.size( ); ++index ) {
			const meeting_t& meeting = meetings.m_meetings[ index ];
			out += std::string( index ? ",\n" : "\n" ) + "    { \"name\": " + json::quoted( meeting.m_name ) + ", \"kind\": " + json::quoted( kind_name( meeting.m_kind ) );
			if( meeting.m_hand )
				out += ", \"hand\": true";
			if( !meeting.m_logic.empty( ) )
				out += ", \"logic\": " + json::quoted( meeting.m_logic );
			if( !meeting.m_boxes.empty( ) ) {
				out += ",\n      \"boxes\": [";
				for( std::size_t box = 0; box < meeting.m_boxes.size( ); ++box )
					out += std::string( box ? ", " : " " ) + "{ \"robot\": " + json::quoted( robot_name( meeting.m_boxes[ box ].m_robot ) ) + ", \"mins\": " +
					       vector_text( meeting.m_boxes[ box ].m_mins ) + ", \"maxs\": " + vector_text( meeting.m_boxes[ box ].m_maxs ) + " }";
				out += " ]";
			}
			if( !meeting.m_presses.empty( ) ) {
				out += ",\n      \"presses\": [";
				for( std::size_t press = 0; press < meeting.m_presses.size( ); ++press )
					out += std::string( press ? ", " : " " ) + "{ \"entity\": " + json::quoted( meeting.m_presses[ press ].m_entity ) + ", \"position\": " +
					       vector_text( meeting.m_presses[ press ].m_position ) + " }";
				out += " ]";
			}
			if( meeting.m_kind == kind_t::both_press && meeting.m_window >= 0.0f )  // none when the map's timers decide
				out += ", \"window\": " + decimal( meeting.m_window );
			if( !meeting.m_target.empty( ) )
				out += ",\n      \"met\": { \"target\": " + json::quoted( meeting.m_target ) + ", \"input\": " + json::quoted( meeting.m_input ) + ", \"delay\": " + decimal( meeting.m_delay ) +
				       " }";
			if( !meeting.m_note.empty( ) )
				out += ",\n      \"note\": " + json::quoted( meeting.m_note );
			out += " }";
		}
		out += meetings.m_meetings.empty( ) ? "],\n" : "\n  ],\n";
		write_others( "not_meetings", meetings.m_not_meetings, false, out );
		write_others( "unclassified", meetings.m_unclassified, true, out );
		out += "}\n";
		return out;
	}

	bool read_meetings( const std::string& folder, const std::string& map, meetings_t& out, std::string& error ) {
		const std::string path = ( std::filesystem::u8path( folder ) / ( map + extension ) ).u8string( );
		std::string       text;
		if( !read_file( path, text ) ) {
			out   = { };
			error = "can't read " + path;
			return false;
		}
		return read_meetings( text.data( ), text.size( ), out, error );
	}
}
