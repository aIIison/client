#include "blake3.h"

#include "text.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

// BLAKE3: the compression function, and the tree of chunks it is used on. the names and constants are the paper's.

namespace p2sr {
	namespace {
		// the chaining value every chunk and parent starts from: SHA-256's.
		constexpr std::array< std::uint32_t, 8 > iv{ 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		                                             0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };

		// the order the message words take after each round.
		constexpr std::uint8_t permutation[ 16 ]{ 2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8 };

		constexpr std::size_t chunk_size{ 1024 };
		constexpr std::size_t block_size{ 64 };

		// what a block is, for the compression function.
		constexpr std::uint32_t chunk_start{ 1u << 0 };
		constexpr std::uint32_t chunk_end{ 1u << 1 };
		constexpr std::uint32_t parent{ 1u << 2 };
		constexpr std::uint32_t root{ 1u << 3 };

		constexpr std::uint32_t rotate( std::uint32_t value, int bits ) noexcept {
			return ( value >> bits ) | ( value << ( 32 - bits ) );
		}

		// the quarter round: mixes two message words into four words of the state.
		void mix( std::uint32_t* state, int a, int b, int c, int d, std::uint32_t x, std::uint32_t y ) noexcept {
			state[ a ] = state[ a ] + state[ b ] + x;
			state[ d ] = rotate( state[ d ] ^ state[ a ], 16 );
			state[ c ] = state[ c ] + state[ d ];
			state[ b ] = rotate( state[ b ] ^ state[ c ], 12 );
			state[ a ] = state[ a ] + state[ b ] + y;
			state[ d ] = rotate( state[ d ] ^ state[ a ], 8 );
			state[ c ] = state[ c ] + state[ d ];
			state[ b ] = rotate( state[ b ] ^ state[ c ], 7 );
		}

		// the compression function: the new chaining value, the first 8 words of its output.
		std::array< std::uint32_t, 8 > compress( const std::array< std::uint32_t, 8 >& chaining,
		                                         const std::uint8_t* block, std::uint64_t counter, std::uint32_t length,
		                                         std::uint32_t flags ) noexcept {
			// the block as 16 little-endian words.
			std::uint32_t message[ 16 ];

			for( int index = 0; index < 16; ++index ) {
				const std::uint8_t* bytes = block + index * 4;
				message[ index ]          = std::uint32_t{ bytes[ 0 ] } | std::uint32_t{ bytes[ 1 ] } << 8 |
				                   std::uint32_t{ bytes[ 2 ] } << 16 | std::uint32_t{ bytes[ 3 ] } << 24;
			}

			// the state starts as the chaining value, half of the constants, and what the block is.
			std::uint32_t state[ 16 ]{ chaining[ 0 ],
			                           chaining[ 1 ],
			                           chaining[ 2 ],
			                           chaining[ 3 ],
			                           chaining[ 4 ],
			                           chaining[ 5 ],
			                           chaining[ 6 ],
			                           chaining[ 7 ],
			                           iv[ 0 ],
			                           iv[ 1 ],
			                           iv[ 2 ],
			                           iv[ 3 ],
			                           static_cast< std::uint32_t >( counter ),
			                           static_cast< std::uint32_t >( counter >> 32 ),
			                           length,
			                           flags };

			for( int round = 0; round < 7; ++round ) {
				// the columns, then the diagonals.
				mix( state, 0, 4, 8, 12, message[ 0 ], message[ 1 ] );
				mix( state, 1, 5, 9, 13, message[ 2 ], message[ 3 ] );
				mix( state, 2, 6, 10, 14, message[ 4 ], message[ 5 ] );
				mix( state, 3, 7, 11, 15, message[ 6 ], message[ 7 ] );

				mix( state, 0, 5, 10, 15, message[ 8 ], message[ 9 ] );
				mix( state, 1, 6, 11, 12, message[ 10 ], message[ 11 ] );
				mix( state, 2, 7, 8, 13, message[ 12 ], message[ 13 ] );
				mix( state, 3, 4, 9, 14, message[ 14 ], message[ 15 ] );

				// put the message words in their next order.
				std::uint32_t permuted[ 16 ];

				for( int index = 0; index < 16; ++index )
					permuted[ index ] = message[ permutation[ index ] ];

				for( int index = 0; index < 16; ++index )
					message[ index ] = permuted[ index ];
			}

			// the two halves of the state fold into the output.
			std::array< std::uint32_t, 8 > out{ };

			for( std::size_t index = 0; index < 8; ++index )
				out[ index ] = state[ index ] ^ state[ index + 8 ];

			return out;
		}

		// a parent node's block: the left and the right child's chaining values.
		std::array< std::uint8_t, block_size > parent_block( const std::array< std::uint32_t, 8 >& left,
		                                                     const std::array< std::uint32_t, 8 >& right ) noexcept {
			std::array< std::uint8_t, block_size > block{ };

			// 16 words, little-endian.
			for( std::size_t index = 0; index < 16; ++index ) {
				const std::uint32_t word = index < 8 ? left[ index ] : right[ index - 8 ];

				for( std::size_t byte = 0; byte < 4; ++byte )
					block[ index * 4 + byte ] = static_cast< std::uint8_t >( word >> ( byte * 8 ) );
			}

			return block;
		}
	}

	Blake3::Blake3( ) noexcept : m_chaining{ iv } {
	}

	// the waiting block joins the chunk's chaining value; last says it ends the chunk.
	void Blake3::compress_block( bool last ) noexcept {
		std::uint32_t flags = m_blocks_done == 0 ? chunk_start : 0u;
		if( last )
			flags |= chunk_end;

		m_chaining = compress( m_chaining, m_block.data( ), m_chunk, static_cast< std::uint32_t >( m_block_used ),
		                       flags );

		// the next block starts empty.
		++m_blocks_done;
		m_block.fill( 0 );
		m_block_used = 0;
	}

	// a finished chunk's chaining value joins the tree: every subtree it completes merges into its parent.
	void Blake3::push_chunk( const words_t& chaining ) noexcept {
		words_t       node   = chaining;
		std::uint64_t chunks = m_chunk + 1;

		// the count of chunks has one zero bit at its end for each subtree this one completes.
		while( ( chunks & 1 ) == 0 && m_stack_size > 0 ) {
			const auto block = parent_block( m_stack[ --m_stack_size ], node );
			node             = compress( iv, block.data( ), 0, block_size, parent );
			chunks >>= 1;
		}

		m_stack[ m_stack_size++ ] = node;
	}

	void Blake3::update( const void* data, std::size_t size ) noexcept {
		const auto* bytes = static_cast< const std::uint8_t* >( data );

		while( size > 0 ) {
			// a full chunk with more to come: it is no root, so it ends here.
			if( m_blocks_done * block_size + m_block_used == chunk_size ) {
				compress_block( true );
				push_chunk( m_chaining );
				++m_chunk;
				m_chaining    = iv;
				m_blocks_done = 0;
			}

			// a full block with more to come isn't the chunk's last.
			if( m_block_used == block_size )
				compress_block( false );

			// fill the waiting block as far as the bytes go.
			const std::size_t take = std::min( size, block_size - m_block_used );
			std::copy_n( bytes, take, m_block.begin( ) + static_cast< std::ptrdiff_t >( m_block_used ) );

			m_block_used += take;
			bytes += take;
			size -= take;
		}
	}

	blake3_digest_t Blake3::finish( ) noexcept {
		// the last chunk's last block. whichever node is compressed last is the root, and with no subtree
		// waiting that is this one.
		std::uint32_t flags = ( m_blocks_done == 0 ? chunk_start : 0u ) | chunk_end;
		if( m_stack_size == 0 )
			flags |= root;

		words_t node = compress( m_chaining, m_block.data( ), m_chunk, static_cast< std::uint32_t >( m_block_used ),
		                         flags );

		// then each subtree on the stack, from the newest.
		for( std::size_t index = m_stack_size; index-- > 0; ) {
			const auto block = parent_block( m_stack[ index ], node );
			node             = compress( iv, block.data( ), 0, block_size, parent | ( index == 0 ? root : 0u ) );
		}

		// its words, little-endian.
		blake3_digest_t digest{ };

		for( std::size_t index = 0; index < digest.size( ); ++index )
			digest[ index ] = static_cast< std::uint8_t >( node[ index / 4 ] >> ( ( index % 4 ) * 8 ) );

		return digest;
	}

	std::string blake3_hex( const blake3_digest_t& digest ) {
		return hex_text( digest.data( ), digest.size( ) );
	}

	bool file_blake3( const std::string& path, blake3_digest_t& digest ) {
		digest = { };
		std::ifstream file{ std::filesystem::u8path( path ), std::ios::binary };
		if( !file )
			return false;

		Blake3 hash;
		char   buffer[ 64 * 1024 ];

		// piece by piece; the last one isn't full.
		while( file.read( buffer, sizeof( buffer ) ) || file.gcount( ) > 0 )
			hash.update( buffer, static_cast< std::size_t >( file.gcount( ) ) );

		if( file.bad( ) )
			return false;

		digest = hash.finish( );
		return true;
	}
}
