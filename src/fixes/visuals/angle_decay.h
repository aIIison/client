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

	// the small angle decay rule (no_small_angle_decay): after the game's
	// ApplyMouse turned the view from before to after, an axis the mouse
	// didn't move keeps its old angle. yaw always; pitch only while the
	// player stands upright (their up is the world's) or looks less than 45
	// degrees up or down, and only past min_pitch (15 on Windows, as SAR has it;
	// 0 elsewhere). Pure, for the tests.
	inline void hold_unmoved_angles( const float ( &before )[ 3 ], float ( &after )[ 3 ], float mouse_x, float mouse_y,
	                                 bool upright, float min_pitch ) noexcept {
		if( mouse_x == 0.0f && after[ 1 ] != before[ 1 ] )
			after[ 1 ] = before[ 1 ];

		if( mouse_y == 0.0f && after[ 0 ] != before[ 0 ] && ( upright || std::fabs( after[ 0 ] ) < 45.0f ) &&
		    std::fabs( after[ 0 ] ) > min_pitch )
			after[ 0 ] = before[ 0 ];
	}

	// the view p2sr_angle_decay_test holds still: at the pitch clamp.
	inline constexpr float angle_decay_test_pitch{ 89.0f };
	inline constexpr float angle_decay_test_yaw{ 30.0f };

	// the minor fix's arc cosine: in float, as the C library computes it,
	// in place of the game's x87 _CIacos. Called from a thunk.
	float P2SR_CDECL precise_acos( float cosine ) noexcept;

	// no_minor_angle_decay and no_small_angle_decay
	// (docs/re/angle_decay.md). The client's C_Paint_Input::ApplyMouse
	// rebuilds the view every frame from the player's up vector: the pitch
	// from an arc cosine, the yaw from a rotation about up. Each pass loses a
	// little, so a view held still, at the pitch clamp above all, drifts.
	// - minor: the arc cosine's call goes to a thunk that computes it in
	//   float through the C library (SAR's sar_patch_minor_angle_decay).
	// - small: ApplyMouse is detoured; an axis the mouse didn't move keeps
	//   its angle (hold_unmoved_angles, SAR's sar_patch_small_angle_decay).
	// On Linux the game computes the arc cosine that way itself, so there is
	// no minor fix there, only the small one.
	// SAR's major patch (a rotation matrix fixed up while cheats are on) is
	// banned and never built. Off, the game's bytes are back: nothing runs.
	// Everything on the game thread.
	class AngleDecay {
	public:
		AngleDecay( ) = default;
		~AngleDecay( );
		AngleDecay( const AngleDecay& )            = delete;
		AngleDecay& operator=( const AngleDecay& ) = delete;

		// finds ApplyMouse and, on an OS whose game needs the minor fix, its
		// arc cosine call, and builds the thunk; patches nothing until a
		// set_*_enabled. false when the signatures aren't on this OS or don't
		// match.
		// entities: the client's entity list, where the small rule finds the
		// player of ApplyMouse's split-screen slot.
		bool install( const portal2_modules_t& modules, sdk::IClientEntityList* entities );
		void remove( );

		void set_minor_enabled( bool enabled );
		void set_small_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_function != nullptr;
		}

		// the game has an arc cosine for the minor fix to replace.
		bool minor_available( ) const noexcept {
			return m_acos_call != nullptr;
		}

		bool minor_enabled( ) const noexcept {
			return m_acos_patch.installed( );
		}

		bool small_enabled( ) const noexcept {
			return m_apply_mouse.installed( );
		}

		// p2sr_angle_decay_test: the game's ApplyMouse, with whichever fixes
		// are on, run passes times with the mouse still on angles, as on a
		// view held still for that many frames. Only the given angles change.
		// false without a level or the input object.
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

		// a detour's trampoline outlives a remove( ) that another tool's
		// later patch keeps in place.
		static std::atomic< apply_mouse_fn_t > m_original;

		// the player stands upright: the up vector ApplyMouse turns about is
		// the world's. As SAR's small patch does, the player is entity slot + 1
		// (ApplyMouse's split-screen slot), not the active one.
		bool upright( int slot ) const noexcept;

		// writes the page the arc cosine's call goes to; false without one.
		bool build_thunk( );

		void*                   m_function{ };
		std::uint8_t*           m_acos_call{ };
		std::uint8_t            m_acos_original[ 5 ]{ };
		std::uint8_t*           m_thunk{ };
		std::size_t             m_thunk_size{ };
		local_player_fn_t       m_local_player{ };
		portal_local_fn_t       m_portal_local{ };
		sdk::IClientEntityList* m_entities{ };
		std::ptrdiff_t          m_up_offset{ };
		std::size_t             m_prologue{ };
		float                   m_min_pitch{ };
		void**                  m_input{ };
		std::size_t             m_apply_mouse_slot{ };
		CallSitePatch           m_acos_patch;
		Detour                  m_apply_mouse;
	};

}
