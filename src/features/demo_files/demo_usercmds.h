#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the user commands a Portal 2 demo recorded: every field of each
// dem_usercmd frame, for the HUD's buttons while a demo plays and for
// a partner played back from its own demo. The format is in
// docs/re/demo_playback.md, "A demo's user commands": the fields in order,
// each after a bit that says whether it is there, lowest bit first. Each
// command is written against an empty one, so a field that isn't there is 0.
namespace p2sr::demos {
	struct usercmd_t {
		std::int32_t  m_number;
		std::int32_t  m_tick;
		vector_t      m_angles;  // pitch, yaw, roll
		float         m_forward;
		float         m_side;
		float         m_up;
		std::uint32_t m_buttons;  // the game state's button_* bits
		std::uint8_t  m_impulse;
		std::uint16_t m_weapon;          // an entity index, 11 bits
		std::uint8_t  m_weapon_subtype;  // 6 bits
		std::int16_t  m_mouse_x;
		std::int16_t  m_mouse_y;
		// Portal 2's own fields after the mouse (docs/re/demo_playback.md):
		// the entity it uses and the prop_portal it uses it through, 0 for
		// none. what the two at these CUserCmd offsets hold isn't traced.
		std::int16_t  m_used;
		std::int16_t  m_used_through;
		std::uint16_t m_unknown_42;
		std::uint8_t  m_unknown_44;
	};

	// one command's body; false when it ends inside a field (out then holds
	// the fields before it).
	bool decode_usercmd( const std::uint8_t* bytes, std::size_t size, usercmd_t& out ) noexcept;

	// a command and the demo tick and split-screen slot it was recorded on.
	struct demo_usercmd_t {
		std::int32_t m_tick;
		std::uint8_t m_slot;
		usercmd_t    m_command;
	};

	// every command of a demo at tick 0 or later, in file order. false for a
	// file that isn't a Portal 2 demo, ends inside a frame or holds a command
	// cut short; commands then holds what was read before the error.
	bool read_usercmds( const std::uint8_t* bytes, std::size_t size, std::vector< demo_usercmd_t >& commands );

	// the same from a file (UTF-8 path). Reads the whole file: once per demo,
	// never per frame.
	bool read_usercmds_file( const std::string& path, std::vector< demo_usercmd_t >& commands );

	// the last command of a slot recorded on or before a demo tick; null
	// before the first. commands is in file order, so ticks don't go down.
	const demo_usercmd_t* usercmd_at( const std::vector< demo_usercmd_t >& commands, std::int32_t tick,
	                                  std::uint8_t slot = 0 ) noexcept;
}
