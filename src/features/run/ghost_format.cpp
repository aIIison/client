#include "run/ghost.h"

#include "bytes.h"
#include "maths.h"
#include "text.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

// the ghost file and the replay maths: free functions, so the tests check
// them directly (tests/test_ghost.cpp).
namespace p2sr::ghost {
	namespace {
		constexpr char        magic[ 8 ]{ 'P', '2', 'S', 'R', 'G', 'H', 'S', 'T' };
		constexpr std::size_t header_size{ sizeof( magic ) + 4 + 4 + max_store_map + max_store_category + 4 + 4 + 4 };
		constexpr std::size_t sample_size{ 4 + 6 * 4 + 4 };

		// a sample's last field, from version 2 on.
		constexpr std::uint32_t ducked_bit{ 1 };
		constexpr std::uint32_t airborne_bit{ 2 };

		// numbers are little-endian, so the file is the same bytes on every OS.
		void put_f32( std::string& out, float value ) {
			std::uint32_t bits{ };
			std::memcpy( &bits, &value, sizeof( bits ) );
			put_u32( out, bits );
		}

		float get_f32( const std::string& in, std::size_t at ) noexcept {
			const std::uint32_t bits = u32_at( in, at );
			float               value{ };
			std::memcpy( &value, &bits, sizeof( value ) );

			return value;
		}

		void put_text( std::string& out, const char* text, std::size_t width ) {
			const std::size_t length = std::min( std::strlen( text ), width - 1 );
			out.append( text, length );
			out.append( width - length, '\0' );
		}

		// a field read back: it must hold its terminator inside its width.
		bool get_text( const std::string& in, std::size_t at, std::size_t width, char* out ) noexcept {
			const void* end = std::memchr( in.data( ) + at, '\0', width );
			if( !end )
				return false;

			copy_text( out, width, in.data( ) + at );
			return true;
		}
	}

	std::string write_ghost( const ghost_header_t& header, const sample_t* samples, std::size_t count ) {
		// the header, field by field.
		std::string out;
		out.reserve( header_size + count * sample_size );
		out.append( magic, sizeof( magic ) );
		put_u32( out, format_version );
		put_u32( out, static_cast< std::uint32_t >( header.m_source ) );
		put_text( out, header.m_map, max_store_map );
		put_text( out, header.m_category, max_store_category );
		put_f32( out, header.m_interval_per_tick );
		put_u32( out, static_cast< std::uint32_t >( header.m_ticks ) );
		put_u32( out, static_cast< std::uint32_t >( count ) );

		// then the samples.
		for( std::size_t index = 0; index < count; ++index ) {
			const sample_t& sample = samples[ index ];
			put_u32( out, static_cast< std::uint32_t >( sample.m_tick ) );

			for( const float value : { sample.m_position.m_x, sample.m_position.m_y, sample.m_position.m_z,
			                           sample.m_angles.m_x, sample.m_angles.m_y, sample.m_angles.m_z } )
				put_f32( out, value );

			const std::uint32_t ducked   = sample.m_ducked ? ducked_bit : 0;
			const std::uint32_t airborne = sample.m_airborne ? airborne_bit : 0;
			put_u32( out, ducked | airborne );
		}

		return out;
	}

	// -- reading one --

	namespace {
		// a sample's bytes: version 1's have no flags.
		std::size_t sample_step( std::uint32_t version ) noexcept {
			return version > 1 ? sample_size : sample_size - 4;
		}

		// what comes before the samples: the format's version, whose run it is, its times and how many samples follow.
		bool read_header( const std::string& bytes, std::uint32_t& version, ghost_header_t& header, std::uint32_t& count,
		                  std::string& error ) {
			// is it a ghost file at all?
			if( bytes.size( ) < header_size || std::memcmp( bytes.data( ), magic, sizeof( magic ) ) != 0 ) {
				error = "not a ghost file";
				return false;
			}

			// one this client reads?
			std::size_t at = sizeof( magic );
			version        = u32_at( bytes, at );
			at += 4;

			if( version == 0 || version > format_version ) {
				error = "ghost format " + std::to_string( version ) + " is newer than this client reads";
				return false;
			}

			// whose run it is.
			const std::uint32_t source = u32_at( bytes, at );
			at += 4;

			if( source > static_cast< std::uint32_t >( ghost_source_t::demo ) ) {
				error = "unknown ghost source " + std::to_string( source );
				return false;
			}

			header.m_source = static_cast< ghost_source_t >( source );

			if( !get_text( bytes, at, max_store_map, header.m_map ) ||
			    !get_text( bytes, at + max_store_map, max_store_category, header.m_category ) ) {
				error = "a damaged map or category name";
				return false;
			}

			// its times and how many samples follow.
			at += max_store_map + max_store_category;
			header.m_interval_per_tick = get_f32( bytes, at );
			header.m_ticks             = static_cast< std::int32_t >( u32_at( bytes, at + 4 ) );
			count                      = u32_at( bytes, at + 8 );

			if( !std::isfinite( header.m_interval_per_tick ) || header.m_interval_per_tick <= 0.0f ||
			    header.m_ticks < 0 ) {
				error = "a damaged tick interval or time";
				return false;
			}

			return true;
		}

		// the samples, whose ticks only go up.
		bool read_samples( const std::string& bytes, std::uint32_t version, std::vector< sample_t >& samples ) {
			const std::size_t step = sample_step( version );
			std::size_t       at   = header_size;

			for( std::size_t index = 0; index < samples.size( ); ++index, at += step ) {
				sample_t& sample  = samples[ index ];
				sample.m_tick     = static_cast< std::int32_t >( u32_at( bytes, at ) );
				sample.m_position = { get_f32( bytes, at + 4 ), get_f32( bytes, at + 8 ), get_f32( bytes, at + 12 ) };
				sample.m_angles   = { get_f32( bytes, at + 16 ), get_f32( bytes, at + 20 ), get_f32( bytes, at + 24 ) };

				const std::uint32_t flags = version > 1 ? u32_at( bytes, at + 28 ) : 0;
				sample.m_ducked           = ( flags & ducked_bit ) != 0;
				sample.m_airborne         = ( flags & airborne_bit ) != 0;

				if( index > 0 && sample.m_tick <= samples[ index - 1 ].m_tick )
					return false;
			}

			return true;
		}
	}

	bool read_ghost( const std::string& bytes, ghost_header_t& header, std::vector< sample_t >& samples,
	                 std::string& error ) {
		header = { };
		samples.clear( );

		std::uint32_t version{ };
		std::uint32_t count{ };
		if( !read_header( bytes, version, header, count, error ) )
			return false;

		const std::size_t samples_size = static_cast< std::size_t >( count ) * sample_step( version );
		if( count > max_samples || bytes.size( ) != header_size + samples_size ) {
			error = "the file's size doesn't match its sample count";
			return false;
		}

		samples.resize( count );
		if( !read_samples( bytes, version, samples ) ) {
			error = "sample ticks go backwards";
			samples.clear( );

			return false;
		}

		return true;
	}

	std::string ghost_path( const char* user_data, const char* map, const char* category, robot_t robot ) {
		// a workshop map's name holds folders.
		std::string name = map ? map : "";

		for( char& character : name ) {
			if( character == '/' || character == '\\' )
				character = '_';
		}

		if( robot != robot_t::none )
			name = name + "." + robot_name( robot );

		return ( std::filesystem::u8path( user_data ? user_data : "" ) / "ghosts" /
		         std::filesystem::u8path( category ? category : "" ) / std::filesystem::u8path( name + ".ghost" ) )
		    .u8string( );
	}

	float lerp_angle( float a, float b, float fraction ) noexcept {
		float difference = std::fmod( b - a, 360.0f );
		if( difference > 180.0f )
			difference -= 360.0f;
		else if( difference < -180.0f )
			difference += 360.0f;

		return a + difference * fraction;
	}

	bool sample_at( const sample_t* samples, std::size_t count, double tick, std::size_t& cursor, vector_t& position,
	                vector_t& angles ) noexcept {
		if( !samples || count == 0 )
			return false;

		if( cursor >= count )
			cursor = count - 1;

		// the last sample at or before tick, from the hint: forward as the
		// attempt plays, back after a jump.
		while( cursor + 1 < count && samples[ cursor + 1 ].m_tick <= tick )
			++cursor;

		while( cursor > 0 && samples[ cursor ].m_tick > tick )
			--cursor;

		// before the first, on a sample or after the last: it stands there.
		const sample_t& from = samples[ cursor ];
		if( tick <= from.m_tick || cursor + 1 >= count ) {
			position = from.m_position;
			angles   = from.m_angles;

			return true;
		}

		// else between the two.
		const sample_t& to = samples[ cursor + 1 ];
		const float     fraction =
		    static_cast< float >( ( tick - from.m_tick ) / static_cast< double >( to.m_tick - from.m_tick ) );
		position = between( from.m_position, to.m_position, fraction );
		angles   = { lerp_angle( from.m_angles.m_x, to.m_angles.m_x, fraction ),
		             lerp_angle( from.m_angles.m_y, to.m_angles.m_y, fraction ),
		             lerp_angle( from.m_angles.m_z, to.m_angles.m_z, fraction ) };

		return true;
	}

	std::size_t demo_samples( const demos::demo_position_t* positions, std::size_t count,
	                          std::vector< sample_t >& samples ) {
		samples.clear( );

		if( !positions || count == 0 )
			return 0;

		// a tick that repeats or goes back adds nothing, as when recording.
		samples.reserve( std::min( count, max_samples ) );
		const std::int32_t first = positions[ 0 ].m_tick;

		for( std::size_t index = 0; index < count && samples.size( ) < max_samples; ++index ) {
			const demos::demo_position_t& position = positions[ index ];
			const std::int32_t            tick     = position.m_tick - first;
			if( !samples.empty( ) && tick <= samples.back( ).m_tick )
				continue;

			samples.push_back( { tick, { position.m_origin.m_x, position.m_origin.m_y, position.m_origin.m_z }, {} } );
		}

		// facing the way to the next sample; a step under a unit keeps the
		// last direction, and the last sample keeps the one before it.
		float yaw{ };

		for( std::size_t index = 0; index < samples.size( ); ++index ) {
			if( index + 1 < samples.size( ) ) {
				const float x = samples[ index + 1 ].m_position.m_x - samples[ index ].m_position.m_x;
				const float y = samples[ index + 1 ].m_position.m_y - samples[ index ].m_position.m_y;
				if( x * x + y * y >= 1.0f )
					yaw = std::atan2( y, x ) * degrees_per_radian;
			}

			samples[ index ].m_angles = { 0.0f, yaw, 0.0f };
		}

		return samples.size( );
	}
}
