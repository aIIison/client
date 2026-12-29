#include "checkpoints.h"

#include "text.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string_view>

// folding coop's split triggers into checkpoints, and the segments between them.

namespace p2sr {
	namespace {
		// the hit with this name; null for none.
		const split_t* find_hit( const split_t* hits, std::size_t count, const char* name ) noexcept {
			const split_t* end = hits + count;
			const split_t* hit = std::find_if(
			    hits, end, [ name ]( const split_t& split ) { return std::strcmp( split.m_name, name ) == 0; } );

			return hit == end ? nullptr : hit;
		}

		// the segments written so far.
		struct segment_list_t {
			split_t*    m_segments;
			std::size_t m_capacity;
			std::size_t m_count{ };

			// the segment from start to a split; left out without a name or when time runs backwards.
			void add( const split_t& split, std::int32_t start ) noexcept {
				const std::int32_t ticks = split.m_ticks - start;
				if( ticks < 0 || !split.m_name[ 0 ] || m_count >= m_capacity )
					return;

				split_t& segment = m_segments[ m_count++ ];
				segment          = split;
				segment.m_ticks  = ticks;
			}
		};
	}

	bool player_split( const char* name, player_split_t& player ) noexcept {
		constexpr std::string_view players[]{ "Blue", "Orange" };

		// slices of the name, with no terminator and no copy.
		player = { };
		const std::string_view text{ name ? name : "" };

		for( std::size_t index = 0; index < 2; ++index ) {
			const std::string_view own   = players[ index ];
			const std::string_view other = players[ 1 - index ];

			// there has to be a name beside the player and the space.
			if( text.size( ) <= own.size( ) + 1 )
				continue;

			// does the player stand at the end ("Ground Blue"), or in front ("Blue Ground")?
			const std::size_t rest  = text.size( ) - own.size( );
			const bool        last  = text.substr( rest ) == own && text[ rest - 1 ] == ' ';
			const bool        first = text.substr( 0, own.size( ) ) == own && text[ own.size( ) ] == ' ';
			if( !last && !first )
				continue;

			// the partner's split has the other player's name in the same place.
			const std::string_view checkpoint = last ? text.substr( 0, rest - 1 ) : text.substr( own.size( ) + 1 );
			const std::string_view left       = last ? checkpoint : other;
			const std::string_view right      = last ? other : checkpoint;

			const int length = std::snprintf( player.m_partner, sizeof( player.m_partner ), "%.*s %.*s",
			                                  static_cast< int >( left.size( ) ), left.data( ),
			                                  static_cast< int >( right.size( ) ), right.data( ) );
			if( length < 0 || static_cast< std::size_t >( length ) >= sizeof( player.m_partner ) )
				return false;

			// the checkpoint's own name.
			std::snprintf( player.m_checkpoint, sizeof( player.m_checkpoint ), "%.*s",
			               static_cast< int >( checkpoint.size( ) ), checkpoint.data( ) );
			player.m_orange = index == 1;

			return true;
		}

		return false;
	}

	std::size_t fold_checkpoints( const split_t* hits, std::size_t count, split_t* checkpoints,
	                              std::size_t capacity ) noexcept {
		std::size_t folded{ };
		for( std::size_t index = 0; hits && checkpoints && index < count && folded < capacity; ++index ) {
			// one player's half waits for the other one, if that is still to come.
			player_split_t player{ };
			const bool     half = player_split( hits[ index ].m_name, player );
			if( half && find_hit( hits + index + 1, count - index - 1, player.m_partner ) )
				continue;

			// the later hit gives the checkpoint its place.
			split_t& checkpoint = checkpoints[ folded++ ];
			checkpoint          = hits[ index ];

			const split_t* other = half ? find_hit( hits, index, player.m_partner ) : nullptr;
			if( !other )
				continue;

			// both halves: it takes the checkpoint's name and the later time.
			copy_text( checkpoint.m_name, player.m_checkpoint );
			const bool known   = checkpoint.m_ticks != no_time && other->m_ticks != no_time;
			checkpoint.m_ticks = known ? std::max( checkpoint.m_ticks, other->m_ticks ) : no_time;
		}

		return folded;
	}

	bool paired_split( const player_split_t& player, const split_t* hits, std::size_t count, const char* const* names,
	                   std::size_t name_count ) noexcept {
		// was the partner's split hit?
		if( hits && find_hit( hits, count, player.m_partner ) )
			return true;

		// can it still come?
		for( std::size_t index = 0; names && index < name_count; ++index )
			if( names[ index ] && std::strcmp( names[ index ], player.m_partner ) == 0 )
				return true;

		return false;
	}

	std::int32_t player_segment_start( const split_t* hits, std::size_t count, std::size_t index,
	                                   const char* const* names, std::size_t name_count ) noexcept {
		std::int32_t start{ };

		for( std::size_t at = 0; hits && at < index && at < count; ++at ) {
			// a paired half counts only once its partner's half came too, any other split by itself.
			player_split_t player{ };
			const bool     half = player_split( hits[ at ].m_name, player ) &&
			                  paired_split( player, hits, count, names, name_count );

			const split_t* other = half ? find_hit( hits, index, player.m_partner ) : &hits[ at ];
			if( other && hits[ at ].m_ticks != no_time && other->m_ticks != no_time )
				start = std::max( { start, hits[ at ].m_ticks, other->m_ticks } );
		}

		return start;
	}

	std::size_t run_segments( const split_t* hits, std::size_t count, const split_t& finish, split_t* segments,
	                          std::size_t capacity ) noexcept {
		segment_list_t list{ segments, capacity };

		// the checkpoints, then the finish, each from the one before.
		std::array< split_t, max_store_splits > checkpoints{ };

		const std::size_t folded = fold_checkpoints( hits, std::min( count, max_store_splits ), checkpoints.data( ),
		                                             checkpoints.size( ) );
		std::int32_t      start{ };

		for( std::size_t index = 0; index < folded; ++index ) {
			list.add( checkpoints[ index ], start );
			start = checkpoints[ index ].m_ticks;
		}

		list.add( finish, start );

		// then each paired player's own.
		for( std::size_t index = 0; hits && index < count; ++index ) {
			player_split_t player{ };
			if( player_split( hits[ index ].m_name, player ) && paired_split( player, hits, count ) )
				list.add( hits[ index ], player_segment_start( hits, count, index ) );
		}

		return list.m_count;
	}
}
