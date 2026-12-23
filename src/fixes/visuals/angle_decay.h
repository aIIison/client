#pragma once

#include "abi.h"
#include "detour.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the rule of no_small_angle_decay: ApplyMouse turned the view from before to after, and an axis the
	// mouse didn't move gets its old angle back. the yaw always. the pitch only past min_pitch (15 on
	// Windows, as SAR has it, 0 on Linux), and only for a player who stands upright (their up is the
	// world's) or looks less than 45 degrees up or down.
	inline void hold_unmoved_angles( const float ( &before )[ 3 ], float ( &after )[ 3 ], float mouse_x, float mouse_y,
	                                 bool upright, float min_pitch ) noexcept {
		// the yaw.
		if( mouse_x == 0.0f && after[ 1 ] != before[ 1 ] )
			after[ 1 ] = before[ 1 ];

		// the pitch.
		if( mouse_y != 0.0f || after[ 0 ] == before[ 0 ] )
			return;

		const float steepness = std::fabs( after[ 0 ] );
		if( ( upright || steepness < 45.0f ) && steepness > min_pitch )
			after[ 0 ] = before[ 0 ];
	}

	// the view p2sr_angle_decay_test holds still: at the pitch clamp.
	inline constexpr float angle_decay_test_pitch{ 89.0f };
	inline constexpr float angle_decay_test_yaw{ 30.0f };

	// the minor fix's arc cosine: in float, as the C library computes it, instead of the game's x87
	// _CIacos.
	float P2SR_CDECL precise_acos( float cosine ) noexcept;

	// no_minor_angle_decay and no_small_angle_decay (docs/re/angle_decay.md). ApplyMouse rebuilds the view
	// every frame, and each pass loses a little, so a view held still drifts, above all at the pitch clamp.
	// minor computes the pitch's arc cosine in float, as the game on Linux does itself. small keeps the
	// angle of an axis the mouse didn't move. SAR's major patch is banned and never built. off, the game's
	// bytes are back. game thread only.
	class AngleDecay {
	public:
		AngleDecay( ) = default;
		~AngleDecay( );
		AngleDecay( const AngleDecay& )            = delete;
		AngleDecay& operator=( const AngleDecay& ) = delete;

		// finds ApplyMouse and, on Windows, its arc cosine call, but patches nothing until a set_*_enabled.
		// entities is where the small rule finds the player. false when the signatures aren't on this OS or
		// don't match.
		bool install( const portal2_modules_t& modules, sdk::IClientEntityList* entities );
		void remove( );

		void set_minor_enabled( bool enabled );
		void set_small_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_function != nullptr;
		}

		// whether the game has an arc cosine for the minor fix to replace.
		bool minor_available( ) const noexcept {
			return m_acos_call != nullptr;
		}

		bool minor_enabled( ) const noexcept {
			return m_acos_patch.installed( );
		}

		bool small_enabled( ) const noexcept {
			return m_apply_mouse.installed( );
		}

		// p2sr_angle_decay_test: runs the game's ApplyMouse passes times on angles with the mouse still, as
		// on a view held still for that many frames. only those angles change. false without a level or the
		// input object.
		bool hold_still( int passes, float mouse_y, float ( &angles )[ 3 ] ) const;

	private:
		// ApplyMouse( slot, view angles, user command, mouse x, mouse y ).
		using apply_mouse_fn_t = void( P2SR_THISCALL* )( void* input, int slot, float* angles, void* command,
		                                                 float mouse_x, float mouse_y );

		// C_BasePlayer::GetLocalPlayer( split-screen slot, -1 the active one ).
		using local_player_fn_t = void*(P2SR_CDECL*)( int slot );

		// the player's portal-local data, which holds its up vector.
		using portal_local_fn_t = std::uint8_t*(P2SR_THISCALL*)( void* player );

		static void P2SR_THISCALL_HOOK ApplyMouse( void* input P2SR_EDX, int slot, float* angles, void* command,
		                                           float mouse_x, float mouse_y );

		static AngleDecay* m_instance;

		// static: when another tool patched over ours, remove( ) leaves the detour in, and it still needs
		// the original.
		static std::atomic< apply_mouse_fn_t > m_original;

		// whether the player's up vector is the world's. as in SAR's small patch, the player is entity slot
		// + 1, from ApplyMouse's split-screen slot, not the active one.
		bool upright( int slot ) const noexcept;

		// writes the code the arc cosine's call goes to. false when it can't.
		bool build_thunk( );

		// ApplyMouse, and the small fix's detour of it.
		void*       m_function{ };
		std::size_t m_prologue{ };
		Detour      m_apply_mouse;

		// the minor fix: the call it replaces, and the page of code it goes to.
		std::uint8_t* m_acos_call{ };
		std::uint8_t  m_acos_original[ 5 ]{ };
		std::uint8_t* m_thunk{ };
		std::size_t   m_thunk_size{ };
		CallSitePatch m_acos_patch;

		// what the small fix's rule needs to know of the player.
		local_player_fn_t       m_local_player{ };
		portal_local_fn_t       m_portal_local{ };
		sdk::IClientEntityList* m_entities{ };
		std::ptrdiff_t          m_up_offset{ };
		float                   m_min_pitch{ };

		// the test's input object, and ApplyMouse's slot in its vtable.
		void**      m_input{ };
		std::size_t m_apply_mouse_slot{ };
	};

}
