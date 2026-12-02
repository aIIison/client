#pragma once

#include "events.h"
#include "ui.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr::hud {
	class HudRegistry;
}

// the playback controls over any demo the game plays back: play/pause, seek,
// speed, frame step, back to the start and stop, as a bar at the bottom of
// the screen. Each control is one of the engine's own demo commands
// (demo_togglepause, demo_gototick <tick> [relative] [pause], demo_timescale,
// stopdemo), run through the client. The position is counted from the
// game's tick while it plays, which is the demo's own tick, so it holds
// when a seek back plays the demo again from its start (#426); the
// controls stay up through that. The length comes from the demo's header when
// the demo was played through the client. While a demo plays the inputs
// element is hidden: playback doesn't hand the runner's buttons to the game
// state (they come from the server's user commands, which a demo doesn't
// run). Everything on the game thread.
namespace p2sr::boards {
	// the speeds the controls step through.
	inline constexpr float        playback_speeds[]{ 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };
	inline constexpr std::int32_t normal_speed{ 2 };
	inline constexpr std::int32_t speed_count{ static_cast< std::int32_t >( sizeof( playback_speeds ) / sizeof( playback_speeds[ 0 ] ) ) };

	// how far one seek step jumps, in ticks (5 seconds).
	inline constexpr std::int32_t seek_step_ticks{ 5 * 60 };

	// a seek back plays the demo again from its start (#426): for this many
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

	class PlaybackControls {
	public:
		static constexpr const char* screen_id  = "playback";
		static constexpr const char* model_name = "playback";
		static constexpr const char* document   = "screens/playback/playback.rml";

		struct sources_t {
			Ui*               m_ui;
			Events*           m_events;
			hud::HudRegistry* m_hud;  // may be null: the inputs element isn't touched
			// a console command line (EngineBridge::run_command).
			bool ( *m_command )( void* context, const char* command );
			void* m_context;
			// the demo doesn't count as started yet (demos::DemoStart, #545):
			// the controls wait for it. null: a demo counts from its first frame.
			bool ( *m_starting )( void* context ){ };
			// the playing demo's own tick, so the position the controls open at
			// is the demo's (a demo started aligned is a few ticks in). null:
			// they open at 0.
			std::int32_t ( *m_demo_tick )( void* context ){ };
		};

		// one step of the seek bar, as RML binds it.
		struct segment_t {
			std::int32_t m_index;
			bool         m_played;
		};

		PlaybackControls( ) = default;
		~PlaybackControls( );
		PlaybackControls( const PlaybackControls& )            = delete;
		PlaybackControls& operator=( const PlaybackControls& ) = delete;

		bool install( const sources_t& sources );
		void remove( );

		// off: the controls don't show, and close at the next frame.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the demo the client is about to play: its title and its length
		// from the header. a demo started any other way shows "Demo" and no
		// length.
		void set_demo( const char* path, const char* title );

		bool showing( ) const noexcept {
			return m_showing;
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
		bool has_length( ) const noexcept {
			return m_has_length;
		}

		// the controls; false before the engine takes commands.
		bool toggle_pause( );
		bool seek( std::int32_t ticks );
		bool seek_to( std::int32_t tick );
		bool seek_segment( std::int32_t segment );
		bool step( );
		bool restart( );
		bool set_speed( std::int32_t speed );
		bool stop( );

		// keyboard: Space pause, Left/Right seek, Up/Down speed, F frame
		// step, R back to the start, Escape stop.
		void key( std::int32_t key );

		// p2sr_playback <control>: the same controls from the console, for
		// the game tests. false for an unknown control.
		bool command( const char* control, const char* value );

	private:
		bool run( const char* command );
		void show( const game_state_t& state );
		void hide( );
		void update( std::int32_t tick );
		void show_position( std::int32_t position );
		void seeking( std::int32_t target );
		void publish( );

		static void on_frame( void* context, const frame_event_t& event );

		std::atomic_bool m_enabled{ true };

		sources_t  m_sources{ };
		ui_model_t m_model{ invalid_model };
		bool       m_installed{ };
		bool       m_showing{ };

		// the position: the game's tick at the demo's start, and an absolute
		// seek that waits for the tick to move before it re-bases.
		std::int32_t m_base_tick{ };
		std::int32_t m_last_tick{ };
		std::int32_t m_seek_target{ -1 };
		std::int32_t m_seek_frames{ };  // frames left in which a stop is a seek going back
		std::int32_t m_total{ };        // ticks; 0 unknown
		std::int32_t m_next_total{ };
		char         m_next_title[ 160 ]{ };

		// bound values.
		bool                                   m_paused{ };
		std::int32_t                           m_speed{ normal_speed };
		std::int32_t                           m_position{ };
		bool                                   m_has_length{ };
		char                                   m_title[ 160 ]{ };
		char                                   m_elapsed[ 16 ]{ };
		char                                   m_length[ 16 ]{ };
		char                                   m_speed_text[ 16 ]{ };
		std::array< segment_t, seek_segments > m_segments{ };
		std::size_t                            m_segment_count{ seek_segments };
	};
}
