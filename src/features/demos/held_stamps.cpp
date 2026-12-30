#include "held_stamps.h"

#include "demo_stamps.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

// keeps the messages a demo didn't take, and what was lost of them.
namespace p2sr::demos {
	namespace {
		// what a demo calls them: "3 timer messages".
		constexpr const char* stream_names[]{ "library", "change", "run", "timer", "input", "action", "game file", "mod",
		                                      "timing", "script", "entity input", "gameplay", "state" };

		static_assert( std::size( stream_names ) == stream_count );

		bool put( StampSink& sink, const stamp::MessageWriter& message ) {
			return sink.write( message.data( ), message.size( ) );
		}

		std::uint64_t next_order( ) noexcept {
			static std::uint64_t order{ };
			return order++;
		}
	}

	void HeldStamps::hold( stream_t stream, const stamp::MessageWriter& message, const stamp::moment_t& moment,
	                       stamp::file_part_t part ) {
		std::size_t& count = m_counts[ static_cast< std::size_t >( stream ) ];

		if( count == max_held ) {
			lose( stream, "no room", 1, moment );
			return;
		}

		++count;
		m_held.push_back( { next_order( ), stream, moment, part, message } );
	}

	void HeldStamps::lose( stream_t stream, const char* reason, std::uint32_t count, const stamp::moment_t& moment ) {
		const auto same = std::find_if( m_lost.begin( ), m_lost.end( ), [ & ]( const lost_t& lost ) {
			return lost.m_stream == stream && std::strcmp( lost.m_reason, reason ) == 0;
		} );

		if( same == m_lost.end( ) ) {
			m_lost.push_back( { stream, reason, count, moment, moment } );
			return;
		}

		same->m_count += count;
		same->m_last = moment;
	}

	bool HeldStamps::deliver( StampSink& sink ) {
		std::size_t written = 0;

		// each after the moment it is of. the loaded-plugin record has none: before it, the demo lists nobody whose
		// message that could be.
		for( const held_t& held : m_held ) {
			const bool has_moment = held.m_stream != stream_t::libraries;

			if( has_moment && !put( sink, stamp::held( held.m_moment, held.m_part ) ) )
				break;

			if( !put( sink, held.m_message ) )
				break;

			--m_counts[ static_cast< std::size_t >( held.m_stream ) ];
			++written;
		}

		m_held.erase( m_held.begin( ), m_held.begin( ) + static_cast< std::ptrdiff_t >( written ) );

		if( !m_held.empty( ) )
			return false;

		// then what is missing.
		while( !m_lost.empty( ) ) {
			const lost_t& lost = m_lost.front( );
			const char*   name = stream_names[ static_cast< std::size_t >( lost.m_stream ) ];

			if( !put( sink, stamp::dropped( lost.m_count, name, lost.m_reason, lost.m_first, lost.m_last ) ) )
				return false;

			m_lost.erase( m_lost.begin( ) );
		}

		return true;
	}

	void HeldStamps::append( HeldStamps&& earlier ) {
		for( held_t& held : earlier.m_held ) {
			held.m_part = stamp::file_part_t::before;
			m_held.push_back( held );
		}

		m_lost.insert( m_lost.end( ), earlier.m_lost.begin( ), earlier.m_lost.end( ) );

		for( std::size_t stream = 0; stream < stream_count; ++stream )
			m_counts[ stream ] += earlier.m_counts[ stream ];

		earlier = { };
	}

	void HeldStamps::merge( const HeldStamps& other ) {
		const auto middle = static_cast< std::ptrdiff_t >( m_held.size( ) );
		const auto sooner = []( const held_t& one, const held_t& later ) { return one.m_order < later.m_order; };

		m_held.insert( m_held.end( ), other.m_held.begin( ), other.m_held.end( ) );
		std::inplace_merge( m_held.begin( ), m_held.begin( ) + middle, m_held.end( ), sooner );

		m_lost.insert( m_lost.end( ), other.m_lost.begin( ), other.m_lost.end( ) );

		for( std::size_t stream = 0; stream < stream_count; ++stream )
			m_counts[ stream ] += other.m_counts[ stream ];
	}

	std::string HeldStamps::take_lost( ) {
		std::string text;

		for( const lost_t& lost : std::exchange( m_lost, { } ) ) {
			const char* const name = stream_names[ static_cast< std::size_t >( lost.m_stream ) ];

			text += ( text.empty( ) ? "" : "; " ) + std::to_string( lost.m_count ) + " " + name + " messages (";
			text += stamp::moment_text( lost.m_first ) + " to " + stamp::moment_text( lost.m_last ) + ")";
		}

		return text;
	}

	void HeldStamps::forget( stream_t stream ) {
		const auto of_stream = [ stream ]( const auto& item ) { return item.m_stream == stream; };

		m_held.erase( std::remove_if( m_held.begin( ), m_held.end( ), of_stream ), m_held.end( ) );
		m_lost.erase( std::remove_if( m_lost.begin( ), m_lost.end( ), of_stream ), m_lost.end( ) );
		m_counts[ static_cast< std::size_t >( stream ) ] = 0;
	}

	bool HeldStamps::holds( const stamp::MessageWriter& message ) const noexcept {
		return std::any_of( m_held.begin( ), m_held.end( ), [ & ]( const held_t& held ) {
			return held.m_message.size( ) == message.size( ) &&
			       std::memcmp( held.m_message.data( ), message.data( ), message.size( ) ) == 0;
		} );
	}
}
