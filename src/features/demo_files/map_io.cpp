#include "map_io.h"

#include "maths.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

// a map's entities, their outputs and their boxes, read from its BSP file.
namespace p2sr::demos {
	namespace {
		// a Portal 2 map file (docs/re/demo_entity_rules.md): "VBSP", its
		// version, then 64 lumps of offset, length, version and the size
		// before compression (0: not compressed).
		constexpr std::uint32_t bsp_ident{ 0x50534256u };  // "VBSP"
		constexpr std::size_t   lump_count{ 64 };
		constexpr std::size_t   lump_entities{ 0 };
		constexpr std::size_t   lump_models{ 14 };
		constexpr std::size_t   model_size{ 48 };  // mins, maxs, origin, head node, first face, face count
		// more than any map's entity lump; a bigger length is a broken file.
		constexpr std::uint32_t max_lump{ 64u * 1024u * 1024u };

		// -- one key's value --

		bool same( const std::string& key, const char* name ) noexcept {
			return equal_without_case( key, name );
		}

		// whatever the locale's decimal point.
		float decimal( const std::string& text ) {
			double value{ };
			return parse_decimal( trim( text ), value ) ? static_cast< float >( value ) : 0.0f;
		}

		vector_t read_vector( const std::string& text ) {
			float       axes[ 3 ]{ };
			std::size_t from{ };

			for( float& axis : axes ) {
				const std::size_t at = text.find( ' ', from );
				axis                 = decimal( text.substr( from, at == std::string::npos ? std::string::npos : at - from ) );

				if( at == std::string::npos )
					break;

				from = at + 1;
			}

			return { axes[ 0 ], axes[ 1 ], axes[ 2 ] };
		}

		// an output's key starts with "On".
		bool names_output( const std::string& key ) noexcept {
			return key.size( ) > 2 && ( key[ 0 ] | 0x20 ) == 'o' && ( key[ 1 ] | 0x20 ) == 'n';
		}

		// an output's value: target, input, parameter, delay and times,
		// separated by ESC (commas in older maps).
		bool read_output( const std::string& key, const std::string& value, map_io_output_t& output ) {
			const char  separator = value.find( '\x1b' ) != std::string::npos ? '\x1b' : ',';
			std::string parts[ 5 ];
			std::size_t count{ };
			std::size_t from{ };

			// cut it into its parts.
			while( count < 5 ) {
				const std::size_t at = value.find( separator, from );
				parts[ count++ ]     = value.substr( from, at == std::string::npos ? std::string::npos : at - from );

				if( at == std::string::npos )
					break;

				from = at + 1;
			}

			// only the times may be missing.
			if( count < 4 || parts[ 0 ].empty( ) || parts[ 1 ].empty( ) )
				return false;

			output.m_output    = key;
			output.m_target    = parts[ 0 ];
			output.m_input     = parts[ 1 ];
			output.m_parameter = parts[ 2 ];
			output.m_delay     = decimal( parts[ 3 ] );
			output.m_times     = count == 5 ? std::atoi( parts[ 4 ].c_str( ) ) : -1;

			return true;
		}

		// -- the entity lump --

		// its text: "key" "value" pairs between braces.
		struct lump_reader_t {
			// to the next quote, brace or the end.
			void skip( ) noexcept {
				while( !ended( ) && !mark( ) )
					++m_at;
			}

			bool ended( ) const noexcept {
				return m_at >= m_size || m_text[ m_at ] == '\0';
			}

			// is a quote or a brace next? not to be asked at the end, as at( ).
			bool mark( ) const noexcept {
				return at( '"' ) || at( '{' ) || at( '}' );
			}

			// is that letter next?
			bool at( char letter ) const noexcept {
				return m_text[ m_at ] == letter;
			}

			// the text in the quotes that open here.
			bool quoted( std::string& out ) {
				if( m_at + 1 >= m_size )
					return false;

				const char* from = m_text + m_at + 1;
				const char* end  = m_text + m_size;
				const char* to   = std::find( from, end, '"' );

				if( to == end )
					return false;

				out.assign( from, to );
				m_at = static_cast< std::size_t >( to - m_text ) + 1;

				return true;
			}

			// -- the text --

			const char* m_text;
			std::size_t m_size;
			std::size_t m_at;  // the next letter to read
		};

		// one key of an entity; its brush model goes to model.
		void take_key( const std::string& key, const std::string& value, map_io_entity_t& entity, std::int32_t& model,
		               std::vector< map_io_output_t >& outputs ) {
			map_io_output_t output;

			if( same( key, "classname" ) )
				entity.m_class_name = value;
			else if( same( key, "targetname" ) )
				entity.m_target_name = value;
			else if( same( key, "filtername" ) )
				entity.m_filter = value;
			else if( same( key, "origin" ) )
				entity.m_origin = read_vector( value );
			else if( same( key, "spawnflags" ) )
				entity.m_spawnflags = std::atoi( value.c_str( ) );
			else if( same( key, "StartDisabled" ) )
				entity.m_start_disabled = std::atoi( value.c_str( ) ) != 0;
			else if( same( key, "model" ) && value.size( ) > 1 && value[ 0 ] == '*' )
				model = std::atoi( value.c_str( ) + 1 );
			else if( names_output( key ) && read_output( key, value, output ) )
				outputs.push_back( std::move( output ) );
			else
				entity.m_values.emplace_back( key, value );
		}

		// an entity's pairs, up to its closing brace; false when they break off.
		bool read_entity( lump_reader_t& reader, map_io_entity_t& entity, std::int32_t& model,
		                  std::vector< map_io_output_t >& outputs ) {
			std::string key;
			std::string value;

			while( true ) {
				reader.skip( );

				if( reader.ended( ) )
					return false;

				// is that all of it?
				if( reader.at( '}' ) ) {
					++reader.m_at;
					return true;
				}

				// a key, then its value.
				if( reader.at( '{' ) || !reader.quoted( key ) )
					return false;

				reader.skip( );

				if( reader.m_at >= reader.m_size || !reader.at( '"' ) || !reader.quoted( value ) )
					return false;

				take_key( key, value, entity, model, outputs );
			}
		}

		// -- a brush entity's box --

		// the world box of a brush model at origin, turned by the entity's
		// angles (pitch, yaw, roll) as the game turns its collision: the
		// model lump holds it unturned (docs/re/demo_entity_rules.md).
		void place_model( const map_model_t& model, const vector_t& origin, const vector_t& angles, vector_t& mins,
		                  vector_t& maxs ) {
			const turn_t turn = turn_of( angles );

			// the box as its middle and half its size.
			const float middle[ 3 ]{ ( model.m_mins.m_x + model.m_maxs.m_x ) * 0.5f,
			                         ( model.m_mins.m_y + model.m_maxs.m_y ) * 0.5f,
			                         ( model.m_mins.m_z + model.m_maxs.m_z ) * 0.5f };
			const float half[ 3 ]{ ( model.m_maxs.m_x - model.m_mins.m_x ) * 0.5f,
			                       ( model.m_maxs.m_y - model.m_mins.m_y ) * 0.5f,
			                       ( model.m_maxs.m_z - model.m_mins.m_z ) * 0.5f };
			const float at[ 3 ]{ origin.m_x, origin.m_y, origin.m_z };

			// turned, the middle moves and each side reaches further.
			float low[ 3 ];
			float high[ 3 ];

			for( int axis = 0; axis < 3; ++axis ) {
				float center = at[ axis ];
				float reach{ };

				for( int from = 0; from < 3; ++from ) {
					center += turn.m_rows[ axis ][ from ] * middle[ from ];
					reach += std::fabs( turn.m_rows[ axis ][ from ] ) * half[ from ];
				}

				// a quarter turn's sine and cosine aren't exact: keep the map's whole units.
				low[ axis ]  = std::round( ( center - reach ) * 100.0f ) / 100.0f;
				high[ axis ] = std::round( ( center + reach ) * 100.0f ) / 100.0f;
			}

			mins = { low[ 0 ], low[ 1 ], low[ 2 ] };
			maxs = { high[ 0 ], high[ 1 ], high[ 2 ] };
		}

		// -- the file --

		// one lump's place in the file, as its header has it.
		struct lump_t {
			std::uint32_t m_offset;
			std::uint32_t m_length;
			std::uint32_t m_version;
			std::uint32_t m_full_size;  // before compression; 0 when it isn't compressed
		};

		struct bsp_header_t {
			std::uint32_t m_ident;
			std::uint32_t m_version;
			lump_t        m_lumps[ lump_count ];
		};

		static_assert( sizeof( bsp_header_t ) == ( 2 + lump_count * 4 ) * sizeof( std::uint32_t ) );

		// a compressed lump isn't read.
		bool read_lump( std::ifstream& file, const lump_t& lump, std::string& out ) {
			if( lump.m_length > max_lump || lump.m_full_size != 0 )
				return false;

			out.resize( lump.m_length );

			if( out.empty( ) )
				return true;

			if( !file.seekg( lump.m_offset ) )
				return false;

			return static_cast< bool >( file.read( out.data( ), static_cast< std::streamsize >( out.size( ) ) ) );
		}

		// each brush model's box, the start of its entry in the model lump.
		std::vector< map_model_t > model_boxes( const std::string& models ) {
			std::vector< map_model_t > boxes( models.size( ) / model_size );

			for( std::size_t index = 0; index < boxes.size( ); ++index ) {
				const char* entry = models.data( ) + index * model_size;
				std::memcpy( &boxes[ index ].m_mins, entry, sizeof( vector_t ) );
				std::memcpy( &boxes[ index ].m_maxs, entry + sizeof( vector_t ), sizeof( vector_t ) );
			}

			return boxes;
		}
	}

	bool read_map_io( const std::string& path, map_io_t& map ) {
		map.m_entities.clear( );
		map.m_outputs.clear( );

		// is it a map?
		std::ifstream file( std::filesystem::u8path( path ), std::ios::binary );
		bsp_header_t  header{ };

		if( !file.read( reinterpret_cast< char* >( &header ), sizeof( header ) ) || header.m_ident != bsp_ident )
			return false;

		// its entities' text, and the boxes of their brush models.
		std::string entities;
		std::string models;

		if( !read_lump( file, header.m_lumps[ lump_entities ], entities ) )
			return false;

		if( !read_lump( file, header.m_lumps[ lump_models ], models ) )
			return false;

		return parse_map_io( entities.data( ), entities.size( ), model_boxes( models ), map );
	}

	bool parse_map_io( const char* text, std::size_t size, const std::vector< map_model_t >& models, map_io_t& map ) {
		map.m_entities.clear( );
		map.m_outputs.clear( );

		if( !text )
			return false;

		lump_reader_t reader{ text, size, 0 };

		while( true ) {
			reader.skip( );

			if( reader.ended( ) )
				return true;

			// an entity opens here.
			if( !reader.at( '{' ) )
				return false;

			++reader.m_at;

			// its keys; its outputs go to the map's.
			map_io_entity_t entity{ };
			entity.m_first_output = map.m_outputs.size( );

			std::int32_t model{ -1 };

			if( !read_entity( reader, entity, model, map.m_outputs ) )
				return false;

			entity.m_output_count = map.m_outputs.size( ) - entity.m_first_output;

			// a brush entity has a box in the world.
			if( model >= 0 && static_cast< std::size_t >( model ) < models.size( ) ) {
				const std::string* turned = map_value( entity, "angles" );
				const vector_t     angles = turned ? read_vector( *turned ) : vector_t{ };

				entity.m_box = true;
				place_model( models[ static_cast< std::size_t >( model ) ], entity.m_origin, angles, entity.m_mins,
				             entity.m_maxs );
			}

			map.m_entities.push_back( std::move( entity ) );
		}
	}

	turn_t turn_of( const vector_t& angles ) noexcept {
		// the sine and cosine of pitch, yaw and roll.
		const float sp = std::sin( angles.m_x * radians_per_degree );
		const float cp = std::cos( angles.m_x * radians_per_degree );
		const float sy = std::sin( angles.m_y * radians_per_degree );
		const float cy = std::cos( angles.m_y * radians_per_degree );
		const float sr = std::sin( angles.m_z * radians_per_degree );
		const float cr = std::cos( angles.m_z * radians_per_degree );

		return { { { cp * cy, sr * sp * cy - cr * sy, cr * sp * cy + sr * sy },
		           { cp * sy, sr * sp * sy + cr * cy, cr * sp * sy - sr * cy },
		           { -sp, sr * cp, cr * cp } } };
	}

	// -- looking things up --

	const std::string* map_value( const map_io_entity_t& entity, const char* key ) noexcept {
		for( const auto& [ name, value ] : entity.m_values ) {
			if( same( name, key ) )
				return &value;
		}

		return nullptr;
	}

	std::string map_file( const std::string& game_root, const char* map ) {
		if( game_root.empty( ) || !map || !map[ 0 ] )
			return { };

		// the DLC folders hold the maps the update added.
		for( const char* folder : { "portal2", "portal2_dlc1", "portal2_dlc2" } ) {
			const std::filesystem::path file = std::filesystem::u8path( game_root ) / folder / "maps" /
			                                   ( std::string{ map } + ".bsp" );
			std::error_code error;

			if( std::filesystem::is_regular_file( file, error ) )
				return file.u8string( );
		}

		return { };
	}

	bool button_class( const std::string& class_name ) noexcept {
		for( const char* button : { "prop_button", "prop_under_button", "prop_floor_button", "prop_floor_cube_button",
		                            "prop_floor_ball_button", "prop_under_floor_button" } ) {
			if( equal_without_case( class_name, button ) )
				return true;
		}

		return false;
	}
}
