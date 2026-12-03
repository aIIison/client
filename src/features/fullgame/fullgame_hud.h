#pragma once

#include "events.h"
#include "fullgame.h"
#include "hud/hud.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>

// the fullgame HUD element: the category, the run's time and the last
// split with its delta to the PB, its possible time save and a short gold
// highlight, and the category's sum of best (#613), in its own document
// (ui/screens/fullgame/fullgame.rml) and data model ("fullgame"),
// registered with the HUD so the layouts show and place it like the others
// (#336): shown in the fullgame layout, hidden in the challenge mode and
// practice ones by default, and held hidden while the timer is off. Its
// options show or hide the sum of best, the time save and the highlight.
// Pushes a value only when it changed; nothing allocates per frame.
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

		// once per frame, from the frame event; frame_time, in seconds, runs
		// the gold highlight.
		void update( float frame_time = 0.0f );

		// what the element shows, for tests and tools.
		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* split_text( ) const noexcept {
			return m_split;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		// the last split's possible time save; "" without a split.
		const char* save_text( ) const noexcept {
			return m_save;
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
		void push( const char* name );

		// the element's options from the registry: what its parts show.
		static void on_options( void* context, const char* id, const hud::option_values_t& values );

		Ui*               m_ui{ };
		Events*           m_events{ };
		hud::HudRegistry* m_registry{ };
		const Timer*      m_timer{ };
		ui_model_t        m_model{ invalid_model };
		std::int32_t      m_held{ -1 };  // the element held hidden while the timer is off; -1: tell the registry on the next frame

		// what was pushed last.
		const category_t* m_last_category{ };
		std::int32_t      m_last_ticks{ -1 };
		std::size_t       m_last_splits{ static_cast< std::size_t >( -1 ) };

		char m_category[ 64 ]{ };
		char m_time[ 16 ]{ "0.00" };
		char m_split[ 64 ]{ };
		char m_delta[ 16 ]{ };
		bool m_delta_ahead{ };
		bool m_delta_behind{ };
		char m_save[ 16 ]{ };
		bool m_gold{ };
		char m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };

		// the options: the sum of best and the time save shown, and whether
		// a gold lights the row up.
		bool m_show_sum_of_best{ true };
		bool m_show_save{ true };
		bool m_gold_flash{ true };

		// the gold highlight, on the frame times added up since install.
		bool   m_flash{ };
		double m_flash_until{ };
		double m_clock{ };
	};
}
