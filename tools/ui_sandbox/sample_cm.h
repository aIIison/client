#pragma once

#include "boards/boards.h"
#include "cm/cm_screen.h"
#include "config.h"
#include "events.h"
#include "store.h"
#include "timer/timer.h"
#include "ui.h"

#include <string>

// ui_sandbox --cm: the challenge mode browser over a throwaway store (in a
// temp folder, deleted on exit) filled with the mockup's chapter 1, and fake
// boards with the mockup's WRs and ranks: made-up runners above and below
// the player's place, which the Board tab (B) shows, and the player's own
// board times and PB history. Play, Practice, Watch
// and Video say what the game would do; the toggles switch made-up feature
// rows.
namespace p2sr::sandbox {
	class SampleCm {
	public:
		explicit SampleCm( Ui& ui );
		~SampleCm( );
		SampleCm( const SampleCm& )            = delete;
		SampleCm& operator=( const SampleCm& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

	private:
		static bool          play( void* context, const char* map );
		static bool          practice( void* context, const char* map );
		static bool          watch( void* context, const char* map );
		static bool          board( void* context, const char* map, cm::board_entry_t& entry );
		static int           feature( void* context, feature_t which, bool& available );
		static bool          set_feature( void* context, feature_t which, int value );
		static void          panel( void* context, const char* map, boards::board_panel_t& panel );
		static bool          watch_run( void* context, const char* map, std::int32_t row );
		static bool          watch_video( void* context, const char* map, std::int32_t row );
		static bool          compare_run( void* context, const char* map, std::int32_t row );
		static std::uint32_t revision( void* context );
		static std::size_t   history( void* context, const char* map, cm::pb_record_t* records, std::size_t capacity );

		// the fake boards of the chambers above.
		void fill_boards( );

		Ui&              m_ui;
		Config           m_config;
		Store            m_store;
		Events           m_events;
		boards::Boards   m_boards;
		cm::CmScreen     m_screen;
		timer::Timer     m_timer;  // adds the Compare against setting the panel's dropdown shows
		feature_values_t m_values{ };
		std::string      m_folder;
	};
}
