#pragma once

#include "client/entity_list.h"
#include "client/input.h"
#include "feature.h"
#include "hook.h"
#include "linux_build.h"
#include "typed_hook.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	namespace sdk {
		class CCommand;
	}

	// the rule of no_small_angle_decay: ApplyMouse turned the view from before to after, and an axis the mouse didn't
	// move gets its old angle back. the pitch only past min_pitch (15 on Windows, as SAR has it, 0 on Linux), and only
	// for a player who stands upright or looks less than 45 degrees up or down.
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

	// how far up or down the pitch has to be for the small fix.
	inline constexpr float small_angle_decay_min_pitch{ os::linux_build ? 0.0f : 15.0f };

	// the view p2sr_angle_decay_test holds still: at the pitch clamp.
	inline constexpr float angle_decay_test_pitch{ 89.0f };
	inline constexpr float angle_decay_test_yaw{ 30.0f };

	// the minor fix's arc cosine: in float, as the C library computes it, instead of the game's x87
	// _CIacos.
	float precise_acos( float cosine ) noexcept;

	// what the two rows change in ApplyMouse (docs/re/angle_decay.md), which rebuilds the view every frame and loses a
	// little, so a view held still drifts. SAR's major patch is banned and never built. game thread only.
	class AngleDecay {
		using apply_mouse_hook_t = Hook< void( sdk::C_Paint_Input*, int, float*, void*, float, float ) >;

	public:
		AngleDecay( ) = default;
		~AngleDecay( );
		AngleDecay( const AngleDecay& )            = delete;
		AngleDecay& operator=( const AngleDecay& ) = delete;

		// finds ApplyMouse and, on Windows, its arc cosine call, but patches nothing until a set_*_enabled. entities is
		// where the small rule finds the player. false when something isn't found.
		bool install( sdk::IClientEntityList* entities );

		// the same with both found already. a game without the arc cosine has no call.
		bool install( const apply_mouse_hook_t::address_t& apply_mouse, const marked_code_t& acos_call );
		void remove( );

		void set_minor_enabled( bool enabled );
		void set_small_enabled( bool enabled );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_function );
		}

		// whether the game has an arc cosine for the minor fix to replace.
		bool minor_available( ) const noexcept {
			return m_acos_call != nullptr;
		}

		bool minor_enabled( ) const noexcept {
			return m_acos_patch.installed( );
		}

		bool small_enabled( ) const noexcept {
			return m_ApplyMouse.installed( );
		}

		// the states of the two rows: wanted while the row is on, idle its word while it isn't.
		void report_minor( Report& report, bool wanted, const char* idle ) const;
		void report_small( Report& report, bool wanted, const char* idle ) const;

		// p2sr_angle_decay_test: runs the game's ApplyMouse passes times on angles with the mouse still, as
		// on a view held still for that many frames. only those angles change. false without a level or the
		// input object.
		bool hold_still( int passes, float mouse_y, float ( &angles )[ 3 ] ) const;

	private:
		static void ApplyMouse( sdk::C_Paint_Input* input, int slot, float* angles, void* command, float mouse_x,
		                        float mouse_y );

		static AngleDecay* m_instance;

		static inline apply_mouse_hook_t m_ApplyMouse;

		// whether the player's up vector is the world's. as in SAR's small patch, the player is entity slot
		// + 1, from ApplyMouse's split-screen slot, not the active one.
		bool upright( int slot ) const noexcept;

		// writes the code the arc cosine's call goes to. false when it can't.
		bool build_thunk( );

		apply_mouse_hook_t::address_t m_function;

		// the minor fix: the call it replaces, and the page of code it goes to.
		std::uint8_t* m_acos_call{ };
		std::uint8_t  m_acos_original[ 5 ]{ };
		std::uint8_t* m_thunk{ };
		std::size_t   m_thunk_size{ };
		CallSitePatch m_acos_patch;

		// another tool changed the same place after us.
		bool m_minor_lost{ };
		bool m_small_lost{ };

		sdk::IClientEntityList* m_entities{ };
		sdk::CInput* const*     m_input{ };  // for the test
	};

	// no_small_angle_decay: an axis the mouse didn't move keeps its angle. it owns what both rows change.
	class SmallAngleDecay : public Feature< SmallAngleDecay > {
	public:
		SmallAngleDecay( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;
		void report( Report& report ) const override;

		AngleDecay& view( ) noexcept {
			return m_view;
		}

	private:
		// p2sr_angle_decay_test <passes> [pitch] [mouse y].
		static void test_command( const sdk::CCommand& command );

		AngleDecay m_view;
	};

	// no_minor_angle_decay: the pitch's arc cosine is computed in float.
	class MinorAngleDecay : public Feature< MinorAngleDecay > {
	public:
		MinorAngleDecay( );

		void install( ) override;
		void set_enabled( bool on ) override;
		void report( Report& report ) const override;
	};

}
