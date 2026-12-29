#include "script_inputs.h"

#include "text.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace p2sr::demos {
	namespace {
		// a whole path would say where the player keeps the file.
		std::string script_name( const char* name ) {
			const std::string text     = forward_slashes( name );
			const bool        absolute = starts_with( text, "/" ) || text.find( ':' ) != std::string::npos;

			return absolute ? text.substr( text.find_last_of( "/:" ) + 1 ) : text;
		}
	}

	void ScriptInputs::stop( ) {
		m_hashing.stop( );
		m_machines.clear( );
		m_inputs.clear( );
		m_hashes.clear( );
		m_written = 0;
		m_waiting = 0;
	}

	// -- the machines --

	void ScriptInputs::add_machine( const void* machine, const char* owner ) {
		// another one at the same address: the old one's end was missed.
		remove_machine( machine );

		m_machines.push_back( { machine, std::string{ owner } + " " + std::to_string( ++m_machine_count ) } );
	}

	void ScriptInputs::remove_machine( const void* machine ) {
		for( std::size_t index = m_inputs.size( ); index-- > 0; ) {
			if( m_inputs[ index ].m_machine != machine )
				continue;

			m_inputs.erase( m_inputs.begin( ) + static_cast< std::ptrdiff_t >( index ) );
			m_written -= index < m_written ? 1 : 0;
		}

		m_machines.erase( std::remove_if( m_machines.begin( ), m_machines.end( ),
		                                  [ & ]( const machine_t& other ) { return other.m_address == machine; } ),
		                  m_machines.end( ) );
	}

	void ScriptInputs::level_started( ) noexcept {
		for( machine_t& machine : m_machines )
			machine.m_in_level = true;
	}

	ScriptInputs::machine_t& ScriptInputs::known_machine( const void* address ) {
		for( machine_t& known : m_machines ) {
			if( known.m_address == address )
				return known;
		}

		// made before the client listened.
		add_machine( address, "unknown" );

		return m_machines.back( );
	}

	// -- the texts --

	void ScriptInputs::add( const void* machine, const char* name, const char* text, const stamp::moment_t& moment ) {
		// what the worker is through with makes room.
		take_hashes( );

		machine_t& from = known_machine( machine );

		if( from.m_given++ >= max_inputs ) {
			++from.m_dropped;
			return;
		}

		// what is known at once.
		const std::size_t size = std::strlen( text );
		input_t           input{ machine, ++m_last_id, { }, moment };

		input.m_script.m_machine = from.m_name;
		input.m_script.m_number  = from.m_given;
		input.m_script.m_phase   = from.m_in_level ? "in the level" : "loading";
		input.m_script.m_name    = script_name( name );
		input.m_script.m_size    = static_cast< std::uint32_t >( size );
		input.m_script.m_problem = "";

		if( size == 0 )
			input.m_script.m_problem = "an empty text";
		else if( size > max_bytes )
			input.m_script.m_problem = "NOT HASHED, larger than 8 MB";
		else if( m_waiting + size > max_bytes || !m_hashing.running( ) )
			input.m_script.m_problem = "NOT HASHED, too many texts at once";

		input.m_hashed = input.m_script.m_problem[ 0 ] != '\0';

		// its hash comes from the worker, on a copy: the game may change the text.
		if( !input.m_hashed ) {
			m_waiting += size;
			m_hashing.post( [ this, id = input.m_id, copy = std::string( text, size ) ] { hash( id, copy ); } );
		}

		m_inputs.push_back( std::move( input ) );
	}

	void ScriptInputs::hash( std::uint32_t id, const std::string& text ) {
		Blake3 hash;
		hash.update( text.data( ), text.size( ) );
		const blake3_digest_t digest = hash.finish( );

		const std::lock_guard lock{ m_mutex };
		m_hashes.push_back( { id, digest, text.size( ) } );
	}

	void ScriptInputs::take_hashes( ) {
		std::vector< hashed_t > hashes;

		{
			const std::lock_guard lock{ m_mutex };
			hashes.swap( m_hashes );
		}

		for( const hashed_t& hashed : hashes ) {
			m_waiting -= hashed.m_size;

			const auto found = std::find_if( m_inputs.begin( ), m_inputs.end( ),
			                                 [ & ]( const input_t& input ) { return input.m_id == hashed.m_id; } );

			// its machine is gone.
			if( found == m_inputs.end( ) )
				continue;

			found->m_script.m_hash = hashed.m_hash;
			found->m_hashed        = true;
		}
	}

	// -- a demo file --

	void ScriptInputs::rewind( ) noexcept {
		m_written = 0;

		for( machine_t& machine : m_machines )
			machine.m_told = 0;
	}

	bool ScriptInputs::next( stamp::script_t& script, stamp::moment_t& moment ) {
		take_hashes( );

		if( m_written == m_inputs.size( ) || !m_inputs[ m_written ].m_hashed )
			return false;

		script = m_inputs[ m_written ].m_script;
		moment = m_inputs[ m_written ].m_moment;
		++m_written;

		return true;
	}

	bool ScriptInputs::take( const void* machine, stamp::script_t& script, stamp::moment_t& moment ) {
		take_hashes( );

		for( std::size_t index = m_written; index < m_inputs.size( ); ++index ) {
			if( m_inputs[ index ].m_machine != machine )
				continue;

			script = m_inputs[ index ].m_script;
			moment = m_inputs[ index ].m_moment;
			m_inputs.erase( m_inputs.begin( ) + static_cast< std::ptrdiff_t >( index ) );

			return true;
		}

		return false;
	}

	std::uint32_t ScriptInputs::take_dropped( const void* machine ) noexcept {
		std::uint32_t dropped{ };

		for( machine_t& known : m_machines ) {
			if( !machine || known.m_address == machine )
				dropped += known.m_dropped - std::exchange( known.m_told, known.m_dropped );
		}

		return dropped;
	}
}
