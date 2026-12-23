#include "ui_image.h"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>

// a baseline JPEG decoder (ITU T.81), just big enough for the theme's chamber
// pictures (scripts/chamber_images.py): Huffman coded, 8-bit samples, one
// interleaved scan, greyscale or YCbCr. Everything is bounds checked and a
// broken file fails rather than reading past its end.
namespace p2sr {
	namespace {
		// the order coefficients arrive in, as indexes into the 8x8 block.
		constexpr std::uint8_t zigzag[ 64 ]{ 0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
		                                     12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
		                                     35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
		                                     58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

		constexpr std::size_t  max_components{ 3 };
		constexpr std::int32_t lookup_bits{ 9 };

		// one Huffman table in canonical form: codes of each length are
		// consecutive, so a code of length l is valid when it is at most
		// m_max_code[ l ], and its value sits at m_values[ code + m_delta[ l ] ].
		// codes up to lookup_bits long are also found in one step.
		struct huffman_t {
			std::array< std::uint8_t, 256 >               m_values{ };
			std::array< std::int32_t, 18 >                m_max_code{ };
			std::array< std::int32_t, 17 >                m_delta{ };
			std::array< std::uint8_t, 1u << lookup_bits > m_lookup_length{ };  // 0: longer than lookup_bits
			std::array< std::uint8_t, 1u << lookup_bits > m_lookup_value{ };
			bool                                          m_defined{ };
		};

		struct component_t {
			std::uint8_t                m_id{ };
			std::int32_t                m_h{ 1 };  // sampling factors, 1 or 2
			std::int32_t                m_v{ 1 };
			std::int32_t                m_quant{ };
			std::int32_t                m_dc_table{ };
			std::int32_t                m_ac_table{ };
			std::int32_t                m_dc{ };     // the previous block's DC value
			std::int32_t                m_width{ };  // the plane, in whole MCUs
			std::int32_t                m_height{ };
			std::vector< std::uint8_t > m_plane;
		};

		// reads the entropy-coded data most significant bit first, removing
		// the zero after each 0xFF. at a marker it stops and feeds zeros.
		class BitReader {
		public:
			BitReader( const std::uint8_t* data, std::size_t size, std::size_t offset ) noexcept
			    : m_data( data ), m_size( size ), m_offset( offset ) {
			}

			std::uint32_t peek( std::int32_t count ) noexcept {
				fill( );
				return m_bits >> ( 32 - count );
			}

			void skip( std::int32_t count ) noexcept {
				m_bits <<= count;
				m_count -= count;
			}

			std::uint32_t take( std::int32_t count ) noexcept {
				if( count == 0 )
					return 0;

				const std::uint32_t value = peek( count );
				skip( count );

				return value;
			}

			// past an RSTn marker: drop the padding bits and read on after it.
			bool restart( ) noexcept {
				m_bits   = 0;
				m_count  = 0;
				m_marker = false;

				if( m_offset + 1 >= m_size || m_data[ m_offset ] != 0xFF || ( m_data[ m_offset + 1 ] & 0xF8 ) != 0xD0 )
					return false;

				m_offset += 2;
				return true;
			}

		private:
			// keeps at least 25 bits buffered, so any code (16 bits at most)
			// plus its extra bits can be peeked.
			void fill( ) noexcept {
				while( m_count <= 24 ) {
					std::uint32_t byte{ };

					if( !m_marker && m_offset < m_size ) {
						byte = m_data[ m_offset ];
						if( byte != 0xFF )
							++m_offset;
						else if( m_offset + 1 < m_size && m_data[ m_offset + 1 ] == 0x00 )
							m_offset += 2;
						else {
							m_marker = true;
							byte     = 0;
						}
					}

					m_bits |= byte << ( 24 - m_count );
					m_count += 8;
				}
			}

			const std::uint8_t* m_data;
			std::size_t         m_size;
			std::size_t         m_offset;
			std::uint32_t       m_bits{ };
			std::int32_t        m_count{ };
			bool                m_marker{ };
		};

		std::uint16_t read16( const std::uint8_t* data ) noexcept {
			return static_cast< std::uint16_t >( ( data[ 0 ] << 8 ) | data[ 1 ] );
		}

		// counts are the 16 code counts per length; values follow them.
		bool build_huffman( const std::uint8_t* counts, const std::uint8_t* values, std::size_t value_count,
		                    huffman_t& table ) {
			table = { };
			std::memcpy( table.m_values.data( ), values, value_count );

			std::int32_t code{ };
			std::int32_t index{ };

			for( std::int32_t length = 1; length <= 16; ++length ) {
				const std::int32_t count = counts[ length - 1 ];
				table.m_delta[ length ]  = index - code;

				for( std::int32_t entry = 0; entry < count; ++entry, ++code, ++index ) {
					// more codes than this length can hold: not a prefix code.
					if( code >= ( 1 << length ) )
						return false;

					if( length > lookup_bits )
						continue;

					// every lookup_bits-long prefix that starts with this code.
					const std::int32_t shift = lookup_bits - length;
					for( std::int32_t fill = 0; fill < ( 1 << shift ); ++fill ) {
						table.m_lookup_length[ static_cast< std::size_t >( ( code << shift ) | fill ) ] =
						    static_cast< std::uint8_t >( length );
						table.m_lookup_value[ static_cast< std::size_t >( ( code << shift ) | fill ) ] =
						    values[ index ];
					}
				}

				table.m_max_code[ length ] = count > 0 ? code - 1 : -1;
				code <<= 1;
			}

			table.m_max_code[ 17 ] = 0x7FFFFFFF;
			table.m_defined        = true;

			return true;
		}

		// the next Huffman-coded value; -1 for a code the table doesn't have.
		std::int32_t decode_huffman( BitReader& bits, const huffman_t& table ) noexcept {
			const std::uint32_t prefix = bits.peek( lookup_bits );
			if( const std::int32_t length = table.m_lookup_length[ prefix ] ) {
				bits.skip( length );
				return table.m_lookup_value[ prefix ];
			}

			for( std::int32_t length = lookup_bits + 1; length <= 16; ++length ) {
				const auto code = static_cast< std::int32_t >( bits.peek( length ) );
				if( table.m_max_code[ length ] >= 0 && code <= table.m_max_code[ length ] ) {
					bits.skip( length );
					const std::int32_t index = code + table.m_delta[ length ];

					return index >= 0 && index < 256 ? table.m_values[ static_cast< std::size_t >( index ) ] : -1;
				}
			}

			return -1;
		}

		// a value of size bits in the JPEG's one's complement style.
		std::int32_t extend( std::uint32_t value, std::int32_t size ) noexcept {
			if( size == 0 )
				return 0;

			return value < ( 1u << ( size - 1 ) ) ? static_cast< std::int32_t >( value ) - ( 1 << size ) + 1
			                                      : static_cast< std::int32_t >( value );
		}

		// the IDCT's basis: cosines[ x ][ u ] = C( u ) / 2 * cos( ( 2x + 1 ) u pi / 16 ).
		struct idct_table_t {
			float m_cosines[ 8 ][ 8 ];

			idct_table_t( ) {
				const double pi = 3.14159265358979323846;

				for( int x = 0; x < 8; ++x ) {
					for( int u = 0; u < 8; ++u ) {
						const double scale = u == 0 ? 1.0 / std::sqrt( 2.0 ) : 1.0;
						m_cosines[ x ][ u ] =
						    static_cast< float >( scale / 2.0 * std::cos( ( 2.0 * x + 1.0 ) * u * pi / 16.0 ) );
					}
				}
			}
		};

		// dequantized coefficients (natural order) to 8x8 samples in a plane.
		void inverse_dct( const float* coefficients, std::uint8_t* target, std::size_t stride ) {
			static const idct_table_t table;
			float                     rows[ 64 ];

			for( int v = 0; v < 8; ++v ) {
				for( int x = 0; x < 8; ++x ) {
					float sum{ };

					for( int u = 0; u < 8; ++u )
						sum += table.m_cosines[ x ][ u ] * coefficients[ v * 8 + u ];

					rows[ v * 8 + x ] = sum;
				}
			}

			for( int y = 0; y < 8; ++y ) {
				for( int x = 0; x < 8; ++x ) {
					float sum{ 128.0f };

					for( int v = 0; v < 8; ++v )
						sum += table.m_cosines[ y ][ v ] * rows[ v * 8 + x ];

					const float rounded      = std::floor( sum + 0.5f );
					target[ y * stride + x ] = static_cast< std::uint8_t >( rounded < 0.0f     ? 0.0f
					                                                        : rounded > 255.0f ? 255.0f
					                                                                           : rounded );
				}
			}
		}

		std::uint8_t clamp_byte( float value ) noexcept {
			const float rounded = std::floor( value + 0.5f );
			return static_cast< std::uint8_t >( rounded < 0.0f ? 0.0f : rounded > 255.0f ? 255.0f : rounded );
		}

		struct decoder_t {
			std::array< std::array< std::uint16_t, 64 >, 4 > m_quant{ };
			std::array< bool, 4 >                            m_quant_defined{ };
			std::array< huffman_t, 4 >                       m_dc{ };
			std::array< huffman_t, 4 >                       m_ac{ };
			std::array< component_t, max_components >        m_components{ };
			std::size_t                                      m_component_count{ };
			std::int32_t                                     m_width{ };
			std::int32_t                                     m_height{ };
			std::int32_t                                     m_max_h{ 1 };
			std::int32_t                                     m_max_v{ 1 };
			std::int32_t                                     m_restart_interval{ };
			bool                                             m_frame{ };
			bool                                             m_scanned{ };
		};

		bool read_quant( decoder_t& decoder, const std::uint8_t* segment, std::size_t length ) {
			std::size_t offset{ };
			while( offset < length ) {
				const std::uint8_t precision = segment[ offset ] >> 4;
				const std::uint8_t id        = segment[ offset ] & 0x0F;

				const std::size_t bytes = precision ? 128 : 64;
				if( id > 3 || precision > 1 || length - offset - 1 < bytes )
					return false;

				for( std::size_t index = 0; index < 64; ++index )
					decoder.m_quant[ id ][ index ] = precision ? read16( segment + offset + 1 + index * 2 )
					                                           : segment[ offset + 1 + index ];

				decoder.m_quant_defined[ id ] = true;
				offset += 1 + bytes;
			}

			return true;
		}

		bool read_huffman( decoder_t& decoder, const std::uint8_t* segment, std::size_t length ) {
			std::size_t offset{ };
			while( offset < length ) {
				if( length - offset < 17 )
					return false;

				const std::uint8_t  type   = segment[ offset ] >> 4;
				const std::uint8_t  id     = segment[ offset ] & 0x0F;
				const std::uint8_t* counts = segment + offset + 1;
				std::size_t         total{ };

				for( std::size_t index = 0; index < 16; ++index )
					total += counts[ index ];

				if( type > 1 || id > 3 || total > 256 || length - offset - 17 < total )
					return false;

				if( !build_huffman( counts, counts + 16, total, type == 0 ? decoder.m_dc[ id ] : decoder.m_ac[ id ] ) )
					return false;

				offset += 17 + total;
			}

			return true;
		}

		bool read_frame( decoder_t& decoder, const std::uint8_t* segment, std::size_t length ) {
			if( decoder.m_frame || length < 6 || segment[ 0 ] != 8 )
				return false;

			decoder.m_height          = read16( segment + 1 );
			decoder.m_width           = read16( segment + 3 );
			decoder.m_component_count = segment[ 5 ];

			if( decoder.m_width == 0 || decoder.m_height == 0 || decoder.m_width > max_image_side ||
			    decoder.m_height > max_image_side )
				return false;

			if( ( decoder.m_component_count != 1 && decoder.m_component_count != 3 ) ||
			    length < 6 + decoder.m_component_count * 3 )
				return false;

			for( std::size_t index = 0; index < decoder.m_component_count; ++index ) {
				const std::uint8_t* entry     = segment + 6 + index * 3;
				component_t&        component = decoder.m_components[ index ];
				component.m_id                = entry[ 0 ];
				component.m_h                 = entry[ 1 ] >> 4;
				component.m_v                 = entry[ 1 ] & 0x0F;
				component.m_quant             = entry[ 2 ];

				if( component.m_h < 1 || component.m_h > 2 || component.m_v < 1 || component.m_v > 2 ||
				    component.m_quant > 3 )
					return false;
			}

			// a single component is coded block by block whatever its factors say.
			if( decoder.m_component_count == 1 ) {
				decoder.m_components[ 0 ].m_h = 1;
				decoder.m_components[ 0 ].m_v = 1;
			}

			for( std::size_t index = 0; index < decoder.m_component_count; ++index ) {
				decoder.m_max_h = decoder.m_components[ index ].m_h > decoder.m_max_h
				                      ? decoder.m_components[ index ].m_h
				                      : decoder.m_max_h;
				decoder.m_max_v = decoder.m_components[ index ].m_v > decoder.m_max_v
				                      ? decoder.m_components[ index ].m_v
				                      : decoder.m_max_v;
			}

			decoder.m_frame = true;

			return true;
		}

		bool decode_block( BitReader& bits, decoder_t& decoder, component_t& component, std::uint8_t* target,
		                   std::size_t stride ) {
			const huffman_t& dc_table = decoder.m_dc[ static_cast< std::size_t >( component.m_dc_table ) ];
			const huffman_t& ac_table = decoder.m_ac[ static_cast< std::size_t >( component.m_ac_table ) ];
			const auto&      quant    = decoder.m_quant[ static_cast< std::size_t >( component.m_quant ) ];
			float            coefficients[ 64 ]{ };

			const std::int32_t dc_size = decode_huffman( bits, dc_table );
			if( dc_size < 0 || dc_size > 11 )
				return false;

			component.m_dc += extend( bits.take( dc_size ), dc_size );
			coefficients[ 0 ] = static_cast< float >( component.m_dc * quant[ 0 ] );

			for( std::int32_t index = 1; index < 64; ) {
				const std::int32_t symbol = decode_huffman( bits, ac_table );
				if( symbol < 0 )
					return false;

				const std::int32_t run  = symbol >> 4;
				const std::int32_t size = symbol & 0x0F;
				if( size == 0 ) {
					// end of block, or sixteen zeros.
					if( run != 15 )
						break;

					index += 16;
					continue;
				}

				index += run;

				if( index > 63 || size > 10 )
					return false;

				coefficients[ zigzag[ index ] ] = static_cast< float >( extend( bits.take( size ), size ) *
				                                                        quant[ static_cast< std::size_t >( index ) ] );
				++index;
			}

			inverse_dct( coefficients, target, stride );

			return true;
		}

		// the scan header at segment, then its entropy-coded data from data_offset.
		bool read_scan( decoder_t& decoder, const std::uint8_t* segment, std::size_t length, const std::uint8_t* data,
		                std::size_t size, std::size_t data_offset ) {
			if( !decoder.m_frame || decoder.m_scanned || length < 1 )
				return false;

			// only a single scan with every component (no progressive refinement).
			const std::size_t count = segment[ 0 ];
			if( count != decoder.m_component_count || length < 1 + count * 2 + 3 )
				return false;

			const std::uint8_t* end = segment + 1 + count * 2;
			if( end[ 0 ] != 0 || end[ 1 ] != 63 || end[ 2 ] != 0 )
				return false;

			for( std::size_t index = 0; index < count; ++index ) {
				const std::uint8_t id  = segment[ 1 + index * 2 ];
				component_t*       out = nullptr;

				for( std::size_t which = 0; which < decoder.m_component_count; ++which ) {
					if( decoder.m_components[ which ].m_id == id )
						out = &decoder.m_components[ which ];
				}

				if( !out )
					return false;

				out->m_dc_table = segment[ 2 + index * 2 ] >> 4;
				out->m_ac_table = segment[ 2 + index * 2 ] & 0x0F;
				if( out->m_dc_table > 3 || out->m_ac_table > 3 ||
				    !decoder.m_dc[ static_cast< std::size_t >( out->m_dc_table ) ].m_defined ||
				    !decoder.m_ac[ static_cast< std::size_t >( out->m_ac_table ) ].m_defined ||
				    !decoder.m_quant_defined[ static_cast< std::size_t >( out->m_quant ) ] )
					return false;
			}

			const std::int32_t mcu_width   = 8 * decoder.m_max_h;
			const std::int32_t mcu_height  = 8 * decoder.m_max_v;
			const std::int32_t mcus_across = ( decoder.m_width + mcu_width - 1 ) / mcu_width;
			const std::int32_t mcus_down   = ( decoder.m_height + mcu_height - 1 ) / mcu_height;

			for( std::size_t index = 0; index < decoder.m_component_count; ++index ) {
				component_t& component = decoder.m_components[ index ];
				component.m_width      = mcus_across * component.m_h * 8;
				component.m_height     = mcus_down * component.m_v * 8;
				component.m_plane.assign( static_cast< std::size_t >( component.m_width ) *
				                              static_cast< std::size_t >( component.m_height ),
				                          0 );
				component.m_dc = 0;
			}

			BitReader          bits{ data, size, data_offset };
			const std::int32_t total = mcus_across * mcus_down;
			for( std::int32_t mcu = 0; mcu < total; ++mcu ) {
				if( decoder.m_restart_interval > 0 && mcu > 0 && mcu % decoder.m_restart_interval == 0 ) {
					if( !bits.restart( ) )
						return false;

					for( std::size_t index = 0; index < decoder.m_component_count; ++index )
						decoder.m_components[ index ].m_dc = 0;
				}

				const std::int32_t mcu_x = mcu % mcus_across;
				const std::int32_t mcu_y = mcu / mcus_across;

				for( std::size_t index = 0; index < decoder.m_component_count; ++index ) {
					component_t& component = decoder.m_components[ index ];
					for( std::int32_t block_y = 0; block_y < component.m_v; ++block_y ) {
						for( std::int32_t block_x = 0; block_x < component.m_h; ++block_x ) {
							const std::size_t x = static_cast< std::size_t >( ( mcu_x * component.m_h + block_x ) * 8 );
							const std::size_t y = static_cast< std::size_t >( ( mcu_y * component.m_v + block_y ) * 8 );

							const std::size_t stride = static_cast< std::size_t >( component.m_width );
							if( !decode_block( bits, decoder, component, &component.m_plane[ y * stride + x ],
							                   stride ) )
								return false;
						}
					}
				}
			}

			decoder.m_scanned = true;

			return true;
		}

		// the planes to RGBA; chroma planes sampled at a lower rate are
		// stretched to the image's size.
		void convert( const decoder_t& decoder, image_t& out ) {
			out.m_width  = decoder.m_width;
			out.m_height = decoder.m_height;
			out.m_pixels.resize( static_cast< std::size_t >( decoder.m_width ) *
			                     static_cast< std::size_t >( decoder.m_height ) * 4 );

			const auto sample = [ & ]( std::size_t which, std::int32_t x, std::int32_t y ) {
				const component_t& component = decoder.m_components[ which ];
				const std::int32_t source_x  = x * component.m_h / decoder.m_max_h;
				const std::int32_t source_y  = y * component.m_v / decoder.m_max_v;

				return static_cast< float >( component.m_plane[ static_cast< std::size_t >( source_y ) *
				                                                    static_cast< std::size_t >( component.m_width ) +
				                                                static_cast< std::size_t >( source_x ) ] );
			};

			for( std::int32_t y = 0; y < decoder.m_height; ++y ) {
				for( std::int32_t x = 0; x < decoder.m_width; ++x ) {
					std::uint8_t* pixel = &out.m_pixels[ ( static_cast< std::size_t >( y ) *
					                                           static_cast< std::size_t >( decoder.m_width ) +
					                                       static_cast< std::size_t >( x ) ) *
					                                     4 ];
					const float   luma  = sample( 0, x, y );

					if( decoder.m_component_count == 1 ) {
						pixel[ 0 ] = pixel[ 1 ] = pixel[ 2 ] = clamp_byte( luma );
					}
					else {
						const float blue_difference = sample( 1, x, y ) - 128.0f;
						const float red_difference  = sample( 2, x, y ) - 128.0f;
						pixel[ 0 ]                  = clamp_byte( luma + 1.402f * red_difference );
						pixel[ 1 ] = clamp_byte( luma - 0.344136f * blue_difference - 0.714136f * red_difference );
						pixel[ 2 ] = clamp_byte( luma + 1.772f * blue_difference );
					}

					pixel[ 3 ] = 255;
				}
			}
		}
	}

	bool decode_jpeg( const std::uint8_t* data, std::size_t size, image_t& out ) {
		out = { };

		if( !data || size < 4 || data[ 0 ] != 0xFF || data[ 1 ] != 0xD8 )
			return false;

		// large: four Huffman tables of each kind with their lookups.
		auto        decoder = std::make_unique< decoder_t >( );
		std::size_t offset{ 2 };
		while( offset + 4 <= size ) {
			if( data[ offset ] != 0xFF )
				return false;

			const std::uint8_t marker = data[ offset + 1 ];

			// fill bytes before a marker.
			if( marker == 0xFF ) {
				++offset;
				continue;
			}

			if( marker == 0xD9 )
				break;

			const std::size_t length = read16( data + offset + 2 );
			if( length < 2 || offset + 2 + length > size )
				return false;

			const std::uint8_t* segment = data + offset + 4;
			const std::size_t   body    = length - 2;
			bool                ok      = true;

			switch( marker ) {
			case 0xDB:
				ok = read_quant( *decoder, segment, body );
				break;
			case 0xC4:
				ok = read_huffman( *decoder, segment, body );
				break;
			case 0xC0:  // baseline
			case 0xC1:  // extended sequential, Huffman: the same for 8-bit samples
				ok = read_frame( *decoder, segment, body );
				break;
			case 0xDD:
				ok                          = body >= 2;
				decoder->m_restart_interval = ok ? read16( segment ) : 0;
				break;
			case 0xDA:
				ok = read_scan( *decoder, segment, body, data, size, offset + 2 + length );
				if( ok ) {
					convert( *decoder, out );
					return true;
				}

				break;
			default:
				// progressive, lossless or arithmetic frames aren't supported;
				// application data and comments are skipped.
				ok = !( marker >= 0xC2 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC );
				break;
			}

			if( !ok )
				return false;

			offset += 2 + length;
		}

		return false;
	}

	bool decode_image( const std::uint8_t* data, std::size_t size, image_t& out ) {
		if( png_file( data, size ) )
			return decode_png( data, size, out );

		if( data && size >= 2 && data[ 0 ] == 0xFF && data[ 1 ] == 0xD8 )
			return decode_jpeg( data, size, out );

		return decode_tga( data, size, out );
	}
}
