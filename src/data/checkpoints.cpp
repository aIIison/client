#include "checkpoints.h"

#include "text.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace p2sr {
	namespace {
		// the hit before this one that names the checkpoint's other half.
		const split_t* find_hit( const split_t* hits, std::size_t count, const char* name ) noexcept {
			const split_t* end = hits + count;
			const split_t* hit = std::find_if(
			    hits, end, [ name ]( const split_t& split ) { return std::strcmp( split.m_name, name ) == 0; } );
			return hit == end ? nullptr : hit;
		}
	}

	// string_views: slices of the name, with no terminator and no copy.
	bool player_split( const char* name, player_split_t& player ) noexcept {
		constexpr std::string_view players[]{ "Blue", "Orange" };
		player = { };
		const std::string_view text{ name ? name : "" };
		for( std::size_t index = 0; index < 2; ++index ) {
			const std::string_view own    = players[ index ];
			const std::string_view other  = players[ 1 - index ];
			const bool             longer = text.size( ) > own.size( ) + 1;
			const bool             last   = longer && text.substr( text.size( ) - own.size( ) ) == own &&
			                  text[ text.size( ) - own.size( ) - 1 ] == ' ';
			const bool first = longer && text.substr( 0, own.size( ) ) == own && text[ own.size( ) ] == ' ';
			if( !last && !first )
				continue;

			const std::string_view checkpoint = last ? text.substr( 0, text.size( ) - own.size( ) - 1 )
			                                         : text.substr( own.size( ) + 1 );
			const std::string_view left       = last ? checkpoint : other;
			const std::string_view right      = last ? other : checkpoint;
			const int              partner = std::snprintf( player.m_partner, sizeof( player.m_partner ), "%.*s %.*s",
			                                                static_cast< int >( left.size( ) ), left.data( ),
			                                                static_cast< int >( right.size( ) ), right.data( ) );
			if( partner < 0 || static_cast< std::size_t >( partner ) >= sizeof( player.m_partner ) )
				return false;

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
			player_split_t player{ };
			const bool     half = player_split( hits[ index ].m_name, player );
			if( half && find_hit( hits + index + 1, count - index - 1, player.m_partner ) )
				continue;

			split_t& checkpoint  = checkpoints[ folded++ ];
			checkpoint           = hits[ index ];
			const split_t* other = half ? find_hit( hits, index, player.m_partner ) : nullptr;
			if( !other )
				continue;

			copy_text( checkpoint.m_name, player.m_checkpoint );
			const bool known   = checkpoint.m_ticks != no_time && other->m_ticks != no_time;
			checkpoint.m_ticks = known ? std::max( checkpoint.m_ticks, other->m_ticks ) : no_time;
		}

		return folded;
	}

	bool paired_split( const player_split_t& player, const split_t* hits, std::size_t count, const char* const* names,
	                   std::size_t name_count ) noexcept {
		return ( hits && find_hit( hits, count, player.m_partner ) ) ||
		       std::any_of( names, names + ( names ? name_count : 0 ), [ &player ]( const char* name ) {
			       return name && std::strcmp( name, player.m_partner ) == 0;
		       } );
	}

	std::int32_t player_segment_start( const split_t* hits, std::size_t count, std::size_t index,
	                                   const char* const* names, std::size_t name_count ) noexcept {
		std::int32_t start{ };
		for( std::size_t at = 0; hits && at < index && at < count; ++at ) {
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
		std::size_t  written{ };
		std::int32_t previous{ };
		const auto   add = [ & ]( const split_t& split, bool kept ) {
            const std::int32_t segment = split.m_ticks - previous;
            previous                   = split.m_ticks;
            if( !kept || segment < 0 || !split.m_name[ 0 ] || written >= capacity )
                return;

            segments[ written ]           = split;
            segments[ written++ ].m_ticks = segment;
		};

		std::array< split_t, max_store_splits > checkpoints{ };
		const std::size_t folded = fold_checkpoints( hits, std::min( count, max_store_splits ), checkpoints.data( ),
		                                             checkpoints.size( ) );
		for( std::size_t index = 0; index < folded; ++index )
			add( checkpoints[ index ], true );
		add( finish, true );

		for( std::size_t index = 0; hits && index < count; ++index ) {
			player_split_t player{ };
			previous = player_segment_start( hits, count, index );
			add( hits[ index ], player_split( hits[ index ].m_name, player ) && paired_split( player, hits, count ) );
		}

		return written;
	}
}
