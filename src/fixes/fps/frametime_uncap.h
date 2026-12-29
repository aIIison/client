#pragma once

#include "address.h"
#include "engine/host.h"
#include "events.h"
#include "feature.h"
#include "hook.h"
#include "opcodes.h"

#include <cstdint>
#include <vector>

namespace p2sr {

	// a short jump from that load to where the frame time is stored, so that only the ceiling stays.
	inline constexpr std::uint8_t frametime_floor_skip[]{ x86::jmp_rel8, sdk::frametime_store_distance( ) };

	// whether this frame skips the frame time floor: with the row on, except while a load runs. there the engine's
	// floor stays, so a load's uncapped frames each count as a full millisecond, as they always did.
	inline bool uncaps_frametime( bool enabled, bool loading ) noexcept {
		return enabled && !loading;
	}

	// frametime_uncap: keeps game time equal to real time above 1000 fps (docs/re/frametime.md). Host_AccumulateTime
	// counts every frame as at least 1 ms, so physics speeds up there: while a level runs, a short jump goes over that
	// floor. the 100 ms ceiling stays. game thread only.
	class FrametimeUncap : public Feature< FrametimeUncap > {
	public:
		FrametimeUncap( );
		~FrametimeUncap( ) override;

		// finds the clamp; patches nothing until a frame asks.
		void install( ) override;

		// puts the engine's floor back.
		void remove( ) override;

		void set_enabled( bool on ) override;

		// the floor is skipped now.
		bool uncapped( ) const noexcept {
			return m_patch.installed( );
		}

		// the seconds the engine measured for this frame, and what it counted them as within its floor and ceiling.
		// false when they aren't known.
		bool frame_times( float& passed, float& counted ) const noexcept;

		// between two engine frames: skips the floor while a level runs, puts it back while a load does.
		void on_frame( const frame_event_t& event );

	private:
		// the floor's load, its own bytes, and the jump that goes over it.
		Address                     m_site;
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_skip;

		// the engine's frame time before its limits and after them; null when not known.
		const float* m_passed{ };
		const float* m_counted{ };

		BytePatch m_patch;
	};

}
