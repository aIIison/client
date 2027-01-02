#pragma once

#include "stamp_format.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	class EngineBridge;
}

// the client's messages a demo didn't take: they wait in the order they came, each with the moment it is of, and go in
// as soon as a demo takes them. one that can't wait or can't be written is counted, and the demo says so.
namespace p2sr::demos {
	// what a message is about. each kind waits in a room of its own, so many of one never push out another.
	enum class stream_t : std::uint8_t {
		libraries,  // the loaded-plugin record
		changes,    // the client's state, its settings and the console's variables
		run,        // which run a demo is of, and its save
		timer,
		input,    // the keys, and the buttons' commands
		actions,  // the other commands, the custom actions and the client's own changes
		files,    // the game files' checksums
		mods,
		timing,  // the game's speed, its frames and its pauses
		scripts,
		entity_inputs,
		gameplay,  // portals, crouch fly, finishes and entity serials
		states,    // what the client is really doing
		count
	};

	inline constexpr std::size_t stream_count{ static_cast< std::size_t >( stream_t::count ) };

	class HeldStamps {
	public:
		// the most messages of one stream that wait.
		static constexpr std::size_t max_held{ 256 };

		void hold( stream_t stream, const stamp::MessageWriter& message, const stamp::moment_t& moment,
		           stamp::file_part_t part = stamp::file_part_t::later );

		// count messages of the stream are gone, for this reason ("too long"); 0 when nobody knows how many.
		void lose( stream_t stream, const char* reason, std::uint32_t count, const stamp::moment_t& moment );

		// everything that waits goes in, then what was lost. false when the demo took less: the rest still waits.
		bool deliver( EngineBridge& game );

		// what waited from before the file goes after this.
		void append( HeldStamps&& earlier );

		// other's go in between, each where it belongs by when it was held.
		void merge( const HeldStamps& other );

		// what was lost, in words, and forgets it: "12 input messages (<moment> to <moment>)". empty for nothing.
		std::string take_lost( );

		// the stream's messages are stale: the demo says anew what they were about.
		void forget( stream_t stream );

		bool holds( const stamp::MessageWriter& message ) const noexcept;

		bool lost( ) const noexcept {
			return !m_lost.empty( );
		}

		bool empty( ) const noexcept {
			return m_held.empty( ) && m_lost.empty( );
		}

	private:
		struct held_t {
			std::uint64_t        m_order;  // counts every message that is held, of all of them
			stream_t             m_stream;
			stamp::moment_t      m_moment;
			stamp::file_part_t   m_part;
			stamp::MessageWriter m_message;
		};

		// at the end, if its stream has room; else it is lost.
		void add( const held_t& held );

		// one per stream and reason.
		struct lost_t {
			stream_t        m_stream;
			const char*     m_reason;
			std::uint32_t   m_count;
			stamp::moment_t m_first;
			stamp::moment_t m_last;
		};

		std::vector< held_t >                   m_held;
		std::array< std::size_t, stream_count > m_counts{ };
		std::vector< lost_t >                   m_lost;
	};
}
