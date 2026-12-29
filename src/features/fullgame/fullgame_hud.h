#pragma once

#include "events.h"
#include "fullgame.h"
#include "hud/hud.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>

// the fullgame HUD element: the category with its PB, the run's time with its delta to the PB, the last split with a
// short gold highlight, and the category's sum of best. it is registered with the HUD, so the layouts show and place
// it like the others. pushes a value only when it changed; nothing allocates per frame.
namespace p2sr::fullgame {
	class FullgameHud {
	public:
		static constexpr const char* element_id{ "fullgame" };
		static constexpr const char* model_name{ "fullgame" };
		static constexpr const char* document{ "screens/fullgame/fullgame.rml" };

		FullgameHud( ) = default;
		~FullgameHud( );
		FullgameHud( const FullgameHud& )            = delete;
		FullgameHud& operator=( const FullgameHud& ) = delete;

		bool install( Ui& ui, Events& events, hud::HudRegistry& registry, const Timer& timer );
		void remove( );

		// once per frame, from the frame event; frame_time, in seconds, runs the gold highlight. during demo
		// playback it shows only a watched fullgame run (Timer::watch): a lone demo has no run.
		void update( float frame_time = 0.0f, bool playback = false );

		// what the element shows, for tests and tools.
		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* split_text( ) const noexcept {
			return m_split;
		}

		const char* split_time_text( ) const noexcept {
			return m_split_time;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		// empty while the category has none.
		const char* pb_text( ) const noexcept {
			return m_pb;
		}

		const char* sum_of_best_text( ) const noexcept {
			return m_sum_of_best;
		}

		// the last split set a gold, and its row is lit up right now.
		bool gold( ) const noexcept {
			return m_gold;
		}

		bool flash( ) const noexcept {
			return m_flash;
		}

	private:
		void on_frame( const frame_event_t& event );

		// the element's options from the registry: what its parts show.
		void on_options( const char* id, const hud::option_values_t& values );

		// the last split, its delta and the sum of best.
		void show_splits( const Timer& timer );
		void show_pb( const Timer& timer );
		void push( const char* name );

		Ui*               m_ui{ };
		Events*           m_events{ };
		hud::HudRegistry* m_registry{ };
		const Timer*      m_timer{ };
		ui_model_t        m_model{ invalid_model };

		// the element held hidden while there is no run to time; -1: tell the registry on the next frame.
		std::int32_t m_held{ -1 };

		// no split count was pushed yet.
		static constexpr std::size_t no_splits{ static_cast< std::size_t >( -1 ) };

		// what was pushed last.
		const category_t* m_last_category{ };
		std::int32_t      m_last_ticks{ -1 };
		std::size_t       m_last_splits{ no_splits };
		std::int32_t      m_last_pb{ no_time };

		// what the element shows.
		char                  m_category[ 64 ]{ };
		char                  m_time[ 16 ]{ "0.00" };
		display::time_parts_t m_time_parts{ };  // m_time as the document shows it
		char                  m_pb[ 16 ]{ };
		char                  m_split[ 64 ]{ };
		char                  m_split_time[ 16 ]{ };
		char                  m_delta[ 16 ]{ };
		bool                  m_delta_ahead{ };
		bool                  m_delta_behind{ };
		bool                  m_gold{ };
		char                  m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };

		// the options: the sum of best shown, and whether a gold lights the row up.
		bool m_show_sum_of_best{ true };
		bool m_gold_flash{ true };

		// the gold highlight, on the frame times added up since install.
		bool   m_flash{ };
		double m_flash_until{ };
		double m_clock{ };
	};
}
