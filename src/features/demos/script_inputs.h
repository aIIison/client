#pragma once

#include "game_stamps.h"
#include "job_queue.h"
#include "stamp_format.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// the texts the game gave its script machines to compile, for the demos. each machine's are kept in their order for as long
// as it is there, so a demo that starts later has them too. a worker hashes them.
namespace p2sr::demos {
	class ScriptInputs {
	public:
		// of one machine. a map's longest script is a few hundred kilobytes, and a chamber has under a hundred.
		static constexpr std::size_t max_inputs{ 1024 };

		// a longer text isn't hashed, nor is one that would make the ones that wait for the worker more than this.
		static constexpr std::size_t max_bytes{ 8 * 1024 * 1024 };

		void start( ) {
			m_hashing.start( );
		}

		// forgets every machine too.
		void stop( );

		// a machine is there, or gone with all it had.
		void add_machine( const void* machine, const char* owner );
		void remove_machine( const void* machine );

		// the player is in the level that the machines are for.
		void level_started( ) noexcept;

		// a text, on its way to the compiler. one the machine had before, under the same name, isn't kept again.
		void add( const void* machine, const char* name, const char* text, const stamp::moment_t& moment );

		// waits until every text is hashed.
		void flush( ) {
			m_hashing.flush( );
		}

		// a demo file starts: it has none of them.
		void rewind( ) noexcept;

		// the next one the file doesn't have. false when there is none, or it isn't hashed yet.
		bool next( stamp::script_t& script, stamp::moment_t& moment );

		// takes one that the file doesn't have out of a machine that is about to go. false when there is none.
		bool take( const void* machine, stamp::script_t& script, stamp::moment_t& moment );

		// how many of the machines' texts weren't kept, since the last time or since the file started.
		std::uint32_t take_dropped( ) noexcept;

	private:
		struct machine_t {
			const void*   m_address;
			std::string   m_name;         // "server 3"
			bool          m_in_level{ };  // its level has started
			std::uint32_t m_given{ };
			std::uint32_t m_kept{ };  // of them: a repeated one isn't
			std::uint32_t m_dropped{ };
			std::uint32_t m_told{ };  // of the dropped ones, in this file
		};

		struct input_t {
			const void*     m_machine;
			std::uint32_t   m_id;
			stamp::script_t m_script;
			stamp::moment_t m_moment;
			bool            m_hashed{ };  // nothing more comes of it
		};

		struct hashed_t {
			std::uint32_t   m_id;
			blake3_digest_t m_hash;
			std::size_t     m_size;
		};

		machine_t& known_machine( const void* address );
		void       hash( std::uint32_t id, const std::string& text );
		void       take_hashes( );
		void       drop_repeated( std::size_t index );

		std::vector< machine_t > m_machines;
		std::vector< input_t >   m_inputs;
		std::size_t              m_written{ };  // of the inputs, in this file
		std::uint32_t            m_machine_count{ };
		std::uint32_t            m_last_id{ };
		std::size_t              m_waiting{ };  // the bytes the worker has yet to hash

		// the worker's results.
		JobQueue                m_hashing;
		std::mutex              m_mutex;
		std::vector< hashed_t > m_hashes;
	};
}
