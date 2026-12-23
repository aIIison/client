#pragma once

#include "kept_memory.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {
	class IBaseClientDLL;
	class IEngineSound;
	class IFileSystem;
	class IInputSystem;
}

// instant savestates (#619, docs/re/savestates.md): a savestate is a copy of
// the game's memory in RAM, taken and put back between two frames, so a load
// takes milliseconds and shows no loading screen. what is copied:
// - the arena (arena.h), the heap every engine allocation goes to from the
//   moment tier0 is mapped (allocator_hook.h);
// - the writable sections of the game's modules (game_modules);
// - the memory the engine reserves itself, above all the hunk
//   (address_space.h).
// each savestate goes to page-file backed memory of its own. what the game
// refers to outside that memory (MP3 decoders, videos, Steam callbacks, open
// files, Direct3D objects) is kept consistent by the guards (guards.h), which
// also let a savestate outlive a reload of its map (a death or a restart in
// challenge mode); a different map drops them. adapted from
// ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see arena.h).
namespace p2sr::savestates {

	// the slots a savestate can be kept in.
	inline constexpr std::size_t slot_limit{ 9 };

	// the arena's address space, and the least it falls back to.
	inline constexpr std::size_t arena_reserve{ std::size_t{ 1024 } << 20 };

	// from the client's start, before the engine is loaded: watch the
	// modules as they load and hook each one before it runs (tier0's
	// allocator, the guards), and ntdll's address space and file calls.
	// false, with why in error, when the OS has none of it or tier0 is
	// loaded already; nothing is hooked then.
	bool install_early( char* error, std::size_t size );

	// what install_early left in this process, for p2sr_status (#1019).
	// m_attempted: it ran past its first check, so hooks may be in;
	// without it none of its hooks (ntdll's memory and file calls, the
	// thread waits, the module guards, the allocator) was installed.
	struct early_state_t {
		bool        m_attempted;
		bool        m_allocator;   // tier0's allocator goes to the arena
		bool        m_table_read;  // tier0's table was checked below
		std::size_t m_checked;     // its slots checked
		std::size_t m_foreign;     // of those, the ones pointing outside tier0
	};

	early_state_t early_state( );

	// the engine's objects a savestate stops, clears or asks (all from the
	// engine bridge's interfaces); null ones are left alone.
	struct engine_t {
		sdk::IFileSystem*    m_file_system;   // its async reads are finished and paused
		sdk::IBaseClientDLL* m_client;        // its mouse starts afresh after a load
		sdk::IEngineSound*   m_engine_sound;  // every sound stopped before a load
		sdk::IInputSystem*   m_input_system;  // its keys let go after a load without m_held_input

		// the player's held input, which a load leaves as it is (#1402,
		// engine/held_input.h); none: the keys go up after a load instead.
		const kept_span_t* m_held_input;
		std::size_t        m_held_input_count;
	};

	// once the engine runs, on the game thread: the rest of what a savestate
	// needs. false, with why in error, when instant savestates can't work
	// in this game session.
	bool attach( const engine_t& engine, char* error, std::size_t size );

	// install_early and attach both worked.
	bool available( ) noexcept;

	// a load keeps engine_t::m_held_input as it is (#1402); false: it lets
	// go of the input system's keys instead.
	bool keeps_held_input( ) noexcept;

	// why not; empty when available.
	const char* unavailable_reason( ) noexcept;

	struct outcome_t {
		double      m_ms;            // the whole operation
		std::size_t m_bytes;         // the savestate's store
		char        m_error[ 192 ];  // why it failed; empty on success
	};

	// both on the game thread, at the start of a frame, with the engine's
	// worker threads idle (the bridge forces its threading off first). map:
	// the map the savestate belongs to; a restore checks it.
	bool save( std::size_t slot, const char* map, outcome_t& outcome );

	// kept: memory of this load alone that stays as it is, such as an online
	// guest's connection (#1624); null for none.
	bool restore( std::size_t slot, const char* map, const kept_span_t* kept, outcome_t& outcome );

	// slot holds a savestate of map.
	bool saved( std::size_t slot, const char* map ) noexcept;
	void drop( std::size_t slot );
	void drop_all( );

	// the level goes: the savestates stay only if the guards can keep what
	// they refer to. map_loaded: the savestates of other maps go.
	void level_shutdown( );
	void map_loaded( const char* map );

}
