#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "remembered_cvar.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr::game_options {
	// the options the game forgets (cl_fov, fps_max and the others of kept_options), which the client keeps for it: the
	// live values go into its config, and come back once the fixes are in.
	class KeptOptions : public SelfAdding< KeptOptions, Component > {
	public:
		KeptOptions( );

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		void remember( );

		// a Video page row set variable: kept at once, not only at the next level start.
		void option_changed( const char* variable, float value );

	private:
		void on_level_start( const level_start_event_t& );

		// owned_only: at a level start, only the ones the client owns.
		void restore( bool owned_only );

		bool        keeps( const kept_option_t& option ) const;
		bool        held( const RememberedCvar& option ) const;
		std::size_t kept_option_of( setting_id_t setting ) const noexcept;

		// a kept option's value by place goes to its cvar as it starts or stops standing in for the player's, once a load
		// is over (send_placed_options, listening only until then).
		void place_option( setting_id_t setting );
		void keep_players_value( std::size_t index );
		void send_placed_options( const frame_event_t& event );

		// in kept_options' order.
		std::array< RememberedCvar, kept_option_count > m_options;

		// which of them a value by place holds now, and which still go to the game: a few frames after a load, once
		// load_uncap gave the FPS cap back (its command runs after any queued before it).
		std::array< bool, kept_option_count > m_placed_options{ };
		std::array< bool, kept_option_count > m_placed_pending{ };
		static constexpr std::uint32_t        placed_settle_frames{ 4 };
		std::uint32_t                         m_placed_frames{ };
		static constexpr std::uint32_t        placed_wait_frames{ 600 };
		std::uint32_t                         m_placed_waited{ };
	};
}
