#pragma once

#include "component.h"
#include "demos/demo_values.h"
#include "events.h"
#include "ticks.h"
#include "ui.h"
#include "ui_bind.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr::hud {
	class HudRegistry;
}

// the playback controls over any demo the game plays, as a bar at the bottom of the screen; each is one of the engine's
// own demo commands. the bar or the whole demo UI can hide, and the keys still work. the length is the demo header's,
// known when the client played it. game thread only.
namespace p2sr::boards {
	// the speeds the controls step through.
	inline constexpr float        playback_speeds[]{ 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };
	inline constexpr std::int32_t normal_speed{ 2 };
	inline constexpr std::int32_t speed_count{
	    static_cast< std::int32_t >( sizeof( playback_speeds ) / sizeof( playback_speeds[ 0 ] ) ) };

	// how far one seek step jumps, in ticks (5 seconds).
	inline constexpr std::int32_t seek_step_ticks{ 5 * static_cast< std::int32_t >( ticks_per_second ) };

	// a seek back plays the demo again from its start: for this many
	// frames after a seek (loading ones not counted), playback stopping
	// keeps the controls up.
	inline constexpr std::int32_t seek_reload_frames{ 60 };

	// the seek bar's clickable steps.
	inline constexpr std::size_t seek_segments{ 40 };

	// demo_gototick's line: to an absolute tick or by a relative step,
	// paused after or not.
	void format_seek_command( std::int32_t ticks, bool relative, bool pause, char* buffer, std::size_t size ) noexcept;

	// "demo_timescale 0.5".
	void format_speed_command( std::int32_t speed, char* buffer, std::size_t size ) noexcept;

	// "0.25×", "1×".
	void format_speed( std::int32_t speed, char* buffer, std::size_t size ) noexcept;

	// where playback is: the game's tick since base, kept inside the demo.
	// total 0 is unknown and leaves only the lower bound.
	std::int32_t playback_position( std::int32_t tick, std::int32_t base, std::int32_t total ) noexcept;

	// a demo of the list the playing one is in (a fullgame run's),
	// for Previous, Next and the map selector.
	struct list_demo_t {
		char         m_map[ 64 ];  // its map as the player knows it
		std::int32_t m_ticks;      // what it adds to the run's time
		std::int32_t m_split;      // the run's split that ends in it; no_time for none
	};

	// one row of the map selector: a map, or one of its demos, under it,
	// when it has several.
	struct list_row_t {
		std::int32_t m_demo;     // the demo a click plays: a map's first, or this one
		bool         m_map;      // a map's row; else a demo's
		bool         m_current;  // the playing demo's row
		char         m_name[ 64 ];
		char         m_time[ 16 ];  // a map's split (empty when none ends in it), a demo's length
	};

	inline constexpr std::size_t max_list_demos{ 256 };
	inline constexpr std::size_t max_list_rows{ max_list_demos * 3 / 2 };

	// the map selector's rows: one per map in the list's order (a run of its demos on one map), with the last split
	// that ends in them; under a map with several demos, one row each, in order. current marks the playing demo. how
	// many rows were written.
	std::size_t list_rows( const list_demo_t* demos, std::size_t count, std::size_t current, list_row_t* rows,
	                       std::size_t capacity ) noexcept;

	class PlaybackControls : public SelfAdding< PlaybackControls, Component > {
	public:
		static constexpr const char* screen_id  = "playback";
		static constexpr const char* model_name = "playback";
		static constexpr const char* document   = "screens/playback/playback.rml";

		struct sources_t {
			Ui*               m_ui;
			Events*           m_events;
			hud::HudRegistry* m_hud;  // may be null: the HUD stays when the demo UI hides

			// a console command line (EngineBridge::run_command).
			bool ( *m_command )( void* context, const char* command );
			void* m_context;

			// the demo doesn't count as started yet (demos::DemoStart):
			// the controls wait for it. null: a demo counts from its first frame.
			bool ( *m_starting )( void* context ){ };

			// the playing demo's own tick, so the position the controls open at
			// is the demo's (a demo started aligned is a few ticks in). null:
			// they open at 0.
			std::int32_t ( *m_demo_tick )( void* context ){ };

			// the parity of the ticks a jump in the playing demo may land on
			// (demos::DemoStart::seek_parity): 0 even, 1 odd, -1 any.
			// null: any.
			std::int32_t ( *m_seek_parity )( void* context ){ };

			// a jump to tick is about to run (demos::DemoStart::jump), in a demo
			// with a parity: it plays one tick a frame until it runs on aligned.
			// null: nothing to tell.
			void ( *m_jumping )( void* context, std::int32_t tick ){ };

			// the coop partner's side of the playing run (Boards::other_side,
			// switch_side), asked for again when the revision moves. null: no demo
			// has one.
			bool ( *m_other_side )( void* context, const char* path, char* label, std::size_t label_size, char* note,
			                        std::size_t note_size ){ };
			bool ( *m_switch_side )( void* context, const char* path ){ };
			std::uint32_t ( *m_boards_revision )( void* context ){ };

			// how many demos played to their stop frame (EngineBridge::
			// demo_ends): one that did shows its whole length as it goes. null:
			// the bar stays where the demo's last frame left it.
			std::uint32_t ( *m_demo_ends )( void* context ){ };

			// the list the demo plays in (a fullgame run's), asked for
			// when a demo shows: up to capacity demos in order, current the one
			// that plays; 0 for none, and Previous, Next and the maps don't show.
			std::size_t ( *m_list )( void* context, list_demo_t* demos, std::size_t capacity, std::size_t& current ){ };

			// plays the list's demo index in place of the one that plays.
			bool ( *m_list_play )( void* context, std::size_t index ){ };
		};

		// one step of the seek bar, as RML binds it.
		struct segment_t {
			std::int32_t m_index;
			bool         m_played;
		};

		PlaybackControls( );
		~PlaybackControls( ) override;

		void install( ) override;
		bool install( const sources_t& sources );
		void remove( ) override;
		void first_frame( ) override;
		void follow( ) override;

		// plays a demo file (an absolute path) with the controls over it; title names it there.
		bool play( const char* path, const char* title );

		// the same run from the partner's side, on from the same moment.
		bool play_other_side( const char* path, const char* title );

		// what the recording player did in the demo that plays, when the client started it.
		player_state_t player( );

		// off: the controls don't show, and close at the next frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the demo the client is about to play: its title and its length
		// from the header. a demo started any other way shows "Demo" and no
		// length.
		void set_demo( const char* path, const char* title );

		// another demo of the same run starts instead of the playing one: once
		// it plays it goes on from tick, paused or not, at the same speed.
		void switch_demo( const char* path, const char* title, std::int32_t tick );

		bool showing( ) const noexcept {
			return m_showing;
		}

		// the playing demo is the last one the client was told of (set_demo).
		bool own_demo( ) const noexcept {
			return m_showing && !m_path.empty( );
		}

		// the player hid the demo UI.
		bool clean( ) const noexcept {
			return m_clean;
		}

		// the player hid only the playback bar.
		bool bar_hidden( ) const noexcept {
			return m_bar_hidden;
		}

		// the bar is out of sight, alone or with the whole demo UI: nothing
		// on screen takes a click.
		bool bar_out_of_sight( ) const noexcept {
			return m_clean || m_bar_hidden;
		}

		// "Leave the demo?" is open; it takes clicks whatever the bar does.
		bool asking( ) const noexcept {
			return m_asking;
		}

		bool paused( ) const noexcept {
			return m_paused;
		}

		std::int32_t speed( ) const noexcept {
			return m_speed;
		}

		std::int32_t position( ) const noexcept {
			return m_position;
		}

		std::int32_t length( ) const noexcept {
			return m_total;
		}

		// the seek bar and the length show.
		bool length_known( ) const noexcept {
			return m_has_length;
		}

		// the controls; false before the engine takes commands, and while
		// "Leave the demo?" asks: a key or a click that reaches a control
		// under it (Enter or Space on a focused bar button) waits too.
		bool toggle_pause( );
		bool seek( std::int32_t ticks );
		bool seek_to( std::int32_t tick );
		bool seek_segment( std::int32_t segment );
		bool step( );
		bool restart( );
		bool set_speed( std::int32_t speed );

		// stops the demo at once, answering an open question.
		bool stop( );
		bool switch_side( );

		// the list's demo before or after the playing one, or demo; the map
		// selector opens or closes (it closes when a demo is picked).
		bool previous_demo( );
		bool next_demo( );
		bool play_demo( std::int32_t demo );
		bool show_maps( bool shown );

		bool maps_shown( ) const noexcept {
			return m_maps_shown;
		}

		const list_row_t* rows( std::size_t& count ) const noexcept {
			count = m_row_count;
			return m_rows.data( );
		}

		// "Leave the demo?" opens, pausing the demo if it plays; cancel_leave
		// closes it and plays on if it paused it. false when it was already
		// so or no demo shows.
		bool ask_leave( );
		bool cancel_leave( );

		// the whole demo UI faded out, or back in.
		bool set_clean( bool clean );

		// only the playback bar faded out, or back in; the HUD stays. hiding
		// the whole demo UI hides the bar whatever this says.
		bool set_bar_hidden( bool hidden );

		// keyboard: Space pause, Left/Right seek, Up/Down speed, F frame step, R back to the start, H the demo UI, C
		// the bar, P and N the list's previous and next demo, M its maps, Escape asks "Leave the demo?" (or closes the
		// maps). while it asks, only Enter (leave) and Escape (keep watching) act.
		void key( std::int32_t key );

		// p2sr_playback <control>: the same controls from the console, for
		// the game tests; esc and enter are those keys. false for an unknown
		// control.
		bool command( const char* control, const char* value );

	private:
		// playback_client.cpp: what it asks of the client.
		sources_t   client_sources( ) const;
		std::size_t fullgame_run_demos( list_demo_t* list, std::size_t capacity, std::size_t& current ) const;
		bool        play_file( const char* path );

		bool bind_model( );
		void bind_events( model_binder_t& bind );

		// the bar's buttons that aren't a control by themselves.
		void seek_steps( std::int32_t steps );
		void change_speed( std::int32_t step );
		void toggle_maps( );
		void hide_all( );
		void hide_bar( );

		bool run( const char* command );

		// demo_togglepause, question or not.
		bool          flip_pause( );
		void          show( const game_state_t& state );
		void          hide( );
		void          update( std::int32_t tick );
		std::uint32_t demo_ends( ) const {
			return m_sources.m_demo_ends ? m_sources.m_demo_ends( m_sources.m_context ) : 0;
		}

		void show_position( std::int32_t position );
		void seeking( std::int32_t target );

		// the demo, at this tick of its own, hasn't reached the last seek's target.
		bool on_its_way( std::int32_t demo_tick ) const noexcept;

		// the tick the demo is at, or goes to: a pause takes effect some ticks after the position was last read.
		std::int32_t played_to( ) const;

		// an absolute seek to target, landing on an aligned tick in the
		// jump's direction (demos::aligned_tick).
		bool         jump( std::int32_t target, std::int32_t direction, bool pause );
		std::int32_t seek_parity( ) const;
		void         publish( );
		void         read_side( );
		void         take_demo( );
		void         read_list( );
		void         bar_changed( );

		void on_frame( const frame_event_t& event );

		// on_frame's steps: a seek or a side switch still under way; true
		// when the controls have nothing else to do on this frame.
		bool wait_for_seek( const game_state_t& state, bool playing, bool enabled );
		void go_on_from_switch( );

		std::atomic_bool m_enabled{ true };

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_showing{ };

		// the game's tick at the demo's start.
		std::int32_t m_base_tick{ };
		std::int32_t m_last_tick{ };

		// an absolute seek, which waits for the tick to move before it re-bases.
		std::int32_t m_seek_target{ -1 };
		std::int32_t m_seek_frames{ };  // frames left in which a stop is a seek going back
		std::int32_t m_total{ };        // ticks; 0 unknown

		// the demo set_demo named, until it plays.
		std::int32_t m_next_total{ };
		char         m_next_title[ 256 ]{ };
		std::string  m_next_path;

		// the playing demo's file; empty when the client didn't start it.
		std::string       m_path;
		demos::DemoValues m_values;  // what its player did

		std::uint32_t m_boards_revision{ };
		std::int32_t  m_switch_tick{ -1 };  // where the demo switched to goes on; -1: none
		bool          m_switch_loading{ };  // the demo before it stopped
		bool          m_resume{ };          // the question paused the demo: cancelling plays on
		bool          m_leaving{ };         // stop ran: the demo is on its way out
		std::uint32_t m_ends{ };            // the demo ends counted when the demo showed

		// bound values.
		bool                                   m_paused{ };
		bool                                   m_clean{ };
		bool                                   m_bar_hidden{ };
		bool                                   m_asking{ };  // "Leave the demo?" is open
		std::int32_t                           m_speed{ normal_speed };
		std::int32_t                           m_position{ };
		bool                                   m_has_length{ };
		char                                   m_title[ 256 ]{ };
		char                                   m_side[ 96 ]{ };  // "Orange: hero"; empty without another side
		char                                   m_side_note[ 64 ]{ };
		char                                   m_elapsed[ 16 ]{ };
		char                                   m_length[ 16 ]{ };
		char                                   m_speed_text[ 16 ]{ };
		std::array< segment_t, seek_segments > m_segments{ };
		std::size_t                            m_segment_count{ seek_segments };

		// the list the demo plays in: its demos, the one that plays, and the
		// map selector's rows.
		std::array< list_demo_t, max_list_demos > m_list{ };
		std::size_t                               m_list_count{ };
		std::size_t                               m_list_current{ };
		std::array< list_row_t, max_list_rows >   m_rows{ };
		std::size_t                               m_row_count{ };
		bool                                      m_has_list{ };
		bool                                      m_has_previous{ };
		bool                                      m_has_next{ };
		bool                                      m_maps_shown{ };
	};
}
