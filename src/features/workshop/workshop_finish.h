#pragma once

#include "challenge_mode/cm_finish.h"
#include "events.h"
#include "menus/held_pause.h"
#include "menus/screen.h"
#include "workshop_maps.h"
#include "workshop_run.h"

#include <cstdint>

// the panel at a workshop map's end, over the paused map: the time against the PB, and what to do next. game thread
// only; closed, no frame reaches it.
namespace p2sr::workshop {
	// the panel, as RML binds it.
	struct finish_view_t : cm::finish_result_t {
		char m_name[ max_map_name ];
		bool m_can_go_on;         // there is still a picture to go on with, so the panel can be closed
		bool m_has_next;          // there is a next map on this PC
		char m_next_note[ 192 ];  // why Next map can't act when the list goes on; else ""
	};

	void build_finish( const result_t& result, finish_view_t& view );

	class FinishScreen : public Screen< FinishScreen > {
	public:
		static constexpr const char* screen_id = "workshop_finish";

		FinishScreen( );
		~FinishScreen( ) override;

		void remove( ) override;

		// shows a finished attempt; one that is open already changes to it. false when the UI can't show it.
		bool open( const result_t& result );

		// whether there is a next map has changed.
		void next_changed( );

		// closes it and the map goes on, unless there is only a black picture left.
		void keep_playing( );

		// it has the game paused behind it: nothing else (the pause menu) opens over it.
		bool holding( ) const noexcept {
			return m_pause.holding( );
		}

		// R and Enter restart, N: next map, B: back, Esc: keep playing.
		void key( std::int32_t key );
		void restart( );
		void next( );
		void back( );

	private:
		void bind_values( model_binder_t& bind ) override;
		void prepare( bool again ) override;
		void frame( const frame_event_t& event ) override;
		void closing( ) override;
		void notice( const char* text );

		// the map after this one, in the list it was started from.
		void read_next( );
		void ask_partner( const map_t& map );
		bool play_next( );

		bool leave_map( );

		// the map that runs was started from the Workshop page.
		bool from_page( ) const;

		HeldPause     m_pause;
		finish_view_t m_view{ };
	};
}
