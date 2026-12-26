#pragma once

#include "challenge_mode/cm_finish.h"
#include "events.h"
#include "map_names.h"
#include "menus/held_pause.h"
#include "ui.h"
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

	// the map after this one, in the list it was started from.
	struct next_map_t {
		bool m_here{ };         // it is on this PC, so it can start
		char m_note[ 192 ]{ };  // why it can't start; "" when it can, or without a next map
	};

	void build_finish( const result_t& result, finish_view_t& view );

	// what the panel asks of the client, the game's pause behind it included. any may be null; false (or null) shows a
	// notice instead.
	struct finish_actions_t : pause_actions_t {
		bool ( *m_restart )( void* context );
		bool ( *m_leave )( void* context );

		// the map after this one, and starting it.
		void ( *m_read_next )( void* context, next_map_t& next );
		bool ( *m_next )( void* context );

		map_names_t m_names{ };
	};

	class FinishScreen {
	public:
		static constexpr const char* screen_id  = "workshop_finish";
		static constexpr const char* model_name = "workshop_finish";
		static constexpr const char* document   = "screens/workshop_finish/workshop_finish.rml";

		FinishScreen( ) = default;
		~FinishScreen( );
		FinishScreen( const FinishScreen& )            = delete;
		FinishScreen& operator=( const FinishScreen& ) = delete;

		// false when the UI refused its document or its data.
		bool install( Ui* ui, Events* events, const finish_actions_t& actions );
		void remove( );

		// shows a finished attempt; one that is open already changes to it. false when the UI can't show it.
		bool open( const result_t& result );

		// whether there is a next map has changed.
		void next_changed( );

		// Keep playing: the map goes on, unless there is only a black picture left.
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// it has the game paused behind it: nothing else (the pause menu) opens over it.
		bool holding( ) const noexcept {
			return m_pause.holding( );
		}

		const finish_view_t& view( ) const noexcept {
			return m_view;
		}

		// R and Enter restart, N: next map, B: back, Esc: keep playing.
		void key( std::int32_t key );
		void restart( );
		void next( );
		void back( );

	private:
		bool bind_model( );
		void hide( );
		void read_next( );
		void notice( const char* text );
		void on_frame( const frame_event_t& event );

		Ui*              m_ui{ };
		Events*          m_events{ };
		finish_actions_t m_actions{ };
		ui_model_t       m_model{ invalid_model };
		bool             m_installed{ };
		bool             m_open{ };
		HeldPause        m_pause;
		finish_view_t    m_view{ };
	};
}
