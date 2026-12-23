#pragma once

#include "run/attempts.h"
#include "boards/playback.h"
#include "config.h"
#include "coop/coop_link.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "store.h"
#include "run/timer.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "viewsnaps/viewsnap_hud.h"

#include <cstdint>
#include <string>
#include <vector>

// ui_sandbox --hud: the in-run HUD over a throwaway store holding a PB with
// three splits, a session of a few finished and reset attempts, a running
// timer and a game state that moves, so every element shows something; the
// jump key flashes for a one-command (scroll-wheel) jump every 1.5 s.
// tick( ) advances it one frame. --hud coop plays it as a coop host whose
// partner runs the client too, so each split shows the partner's delta.
// --hud long starts the same and, 240 frames in, jumps the run past ten
// minutes and starts a demo, so the timer's text and the status chips grow
// mid-run and every element has to stay at its anchor. --hud cm (the
// default), fullgame or practice runs in that mode, so the HUD shows that
// mode's layout: fullgame plays a single player run in its third map
// with the fullgame timer, practice switches to practice mode. --hud demo
// watches the run as a demo, with the playback controls; nobar hides
// only the bar half a second in, so the HUD goes back down; clean
// hides the demo UI half a second in, with a notice up, so only the game is
// left; leave asks "Leave the demo?" half a second in, and
// leave-clean asks it over the hidden demo UI; maps plays a fullgame run's
// demo with Previous, Next and the map selector open. --hud coop-long runs
// a coop chamber whose trigger set has long split names and splits the PB
// never reached. The performance overlay's latencies are sample
// readings: an input delay to the screen and a render time every 16 frames,
// as with Reflex; --hud present
// gives an input delay to the present alone, as without the client's
// Vulkan layer, and no render time.
namespace p2sr::sandbox {
	class SampleHud {
	public:
		SampleHud( Ui& ui, Config& config );
		~SampleHud( );
		SampleHud( const SampleHud& )            = delete;
		SampleHud& operator=( const SampleHud& ) = delete;

		// badge: the --badge state the status chip shows; coop: --hud coop;
		// grow: --hud long; compare: the --compare comparison (pb, best,
		// wr), empty keeps the setting's; layout: cm, fullgame or practice,
		// empty for cm.
		bool start( const std::string& badge, bool coop, bool grow, const std::string& compare,
		            const std::string& layout );
		void tick( );

		// --hud-editor [drag|top|hidden|nobar|options|picker|search|picker-edit|picker-edit-right|resize]: the HUD
		// layout editor over the sample run, a demo recording so the status element shows both its chips. drag
		// holds the speed element mid-drag, snapped to the screen's centre line with its guide, the info bar faded out;
		// top drops it at the top edge, selected, so the bar moves to the bottom; hidden hides the attempt element
		// first, so it has no frame; nobar hides the info bar (H), leaving its hint. after start( ); it opens a few
		// frames later. options selects the timer, or the element the last --hud-option set, so the options panel
		// shows. picker adds 120 elements from six made-up mods (test/hud_element.rml), two of them shown, and opens
		// the Add element picker; search also searches it for "speed"; picker-edit also selects the timer,
		// picker-edit-right an element in the right half, so its options show beside the picker. resize holds
		// the timer's resize handle, its bottom edge snapped to the middle line.
		bool edit( const std::string& state );

		// --hud-element with --hud: each document joins the HUD as a mod's
		// element does (sandbox_element_<n>, placed by its top-left corner,
		// no options of its own), so --hud-option and the editor reach it.
		// false for a document the UI refused.
		bool add_elements( const std::vector< std::string >& documents );

		// --hud-option: element, option and value, three words each, set in
		// every layout; the option "visible" (1 or 0) shows or hides
		// the element instead.
		// false for an element, option or value the HUD doesn't have.
		bool set_options( const std::vector< std::string >& words );

		// --timeline's `@hud <element>`: the centre of the element with that
		// id in the open layout editor, in pixels; false before it measured it.
		bool element_centre( const std::string& id, float& x, float& y );

	private:
		// start's steps.
		bool open_store( );
		void record_pbs( );
		void record_pb( const char* map, const char* category, std::int32_t ticks, const split_t* splits,
		                std::size_t count );
		bool install_timer( );
		void play_session( );
		void play_reset( std::int32_t start, std::size_t reached );
		void play_finish( std::int32_t start, std::int32_t ticks );
		bool link_partner( );
		bool install_hud( bool coop );
		void show_viewsnap( );
		void set_mode( const std::string& badge, const std::string& layout );
		void set_up_game( bool coop );

		// the run each layout shows.
		bool start_fullgame_run( );
		void play_map( const char* map, std::int32_t from, std::int32_t to );
		void start_chamber_run( const char* map, const std::string& compare );
		bool start_coop_splits( const std::string& compare, bool done );
		bool start_coop_long( );
		bool start_carousel_run( const std::string& compare, const std::string& layout );
		bool play_demo( );

		// tick's steps; the editor's are in sample_hud_editor.cpp.
		void move_player( );
		void drive_demo( );
		void show_bottom_elements( );
		void drive_editor( );
		void open_editor_picker( );
		void show_share_panel( );
		void select_options( );
		void resize_timer( );
		void drag_speed( );
		bool measured_as( const hud::editor_item_t& item, const std::string& id );

		// --hud-option and --hud-editor.
		void set_shown( std::size_t index, bool shown );
		bool set_option( std::size_t index, const std::string& name, const std::string& value );
		void hide_attempt( );
		bool add_sample_mods( );

		const char*    partner_setting( const char* name ) const;
		player_state_t demo_player( ) const;

		// the HUD's latency source (hud::latency_fn_t): sample readings.
		std::size_t sample_latency( bool delay, bool render, latency_reading_t* out, std::size_t max ) const noexcept;

		Ui&                      m_ui;
		Config&                  m_config;
		Events                   m_events;
		Store                    m_store;
		attempts::SessionStats   m_attempts;
		timer::Timer             m_timer;
		triggers::Matcher        m_matcher;  // --hud coop-long's trigger set
		coop::Link               m_link;
		std::string              m_partner_pb;  // the partner's p2sr_coop_pb
		hud::Hud                 m_hud;
		hud::HudEditor           m_editor;
		boards::PlaybackControls m_playback;
		fullgame::Timer          m_fullgame;
		fullgame::FullgameHud    m_fullgame_hud;
		viewsnaps::ViewsnapHud   m_viewsnap_hud;
		bool                     m_edit{ };
		bool                     m_grow{ };
		bool                     m_clean{ };         // --hud clean
		bool                     m_no_bar{ };        // --hud nobar
		bool                     m_leave{ };         // --hud leave or leave-clean
		bool                     m_maps{ };          // --hud maps
		bool                     m_demo{ };          // --hud demo, nobar, clean, leave or maps
		bool                     m_present{ };       // --hud present
		bool                     m_fullgame_run{ };  // --hud fullgame: the game's tick moves on
		std::string              m_edit_state;
		std::string              m_select{ "timer" };  // --hud-editor options: the element selected
		game_state_t             m_state{ };
		std::string              m_folder;
		std::uint64_t            m_frame{ };
	};
}
