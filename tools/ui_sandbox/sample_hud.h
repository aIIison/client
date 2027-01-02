#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "boards/boards.h"
#include "boards/playback.h"
#include "client.h"
#include "components.h"
#include "coop/coop_link.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "run/attempts.h"
#include "run/timer.h"
#include "store.h"
#include "triggers/split_triggers.h"
#include "ui.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// ui_sandbox --hud: the in-run HUD over a throwaway store with a PB, a few attempts, a running timer and a game
// state that moves, so every element shows something. its states:
// clang-format off
// cm (the default), fullgame, practice: a run in that mode, with its layout.
// coop:        a coop host whose partner runs the client too, so each split shows the partner's delta.
// coop-long:   a coop chamber with long split names, and splits the PB never reached.
// long:        240 frames in, the run jumps past ten minutes and starts a demo, so the texts grow at their anchors.
// demo:        the run watched as a demo, with the playback controls.
// nobar:       only the bar is hidden half a second in, so the HUD goes back down.
// clean:       the demo UI is hidden half a second in, with a notice up.
// leave:       asks "Leave the demo?" half a second in; leave-clean: over the hidden demo UI.
// maps:        a fullgame run's demo with Previous, Next and the map selector open.
// takeover:    a run played up to its point, two seconds before it; takeover-cover: while it hurries there.
// subtitles:   a line half said; subtitles-long: one of more than a page; subtitles-two: two at once, one without times.
// present:     the input delay to the present alone, as without the client's Vulkan layer, and no render time.
// clang-format on
namespace p2sr::sandbox {
	// a demo's player is the sample's own.
	class SampledHud : public hud::Hud {
	public:
		explicit SampledHud( const game_state_t& state ) : m_state( state ) {
		}

	private:
		player_state_t demo_player( ) const override {
			return m_state.m_player;
		}

		const game_state_t& m_state;
	};

	class SampleHud {
	public:
		explicit SampleHud( Ui& ui );
		~SampleHud( );
		SampleHud( const SampleHud& )            = delete;
		SampleHud& operator=( const SampleHud& ) = delete;

		// badge: the --badge state the status chip shows; coop: --hud coop; grow: --hud long; compare: the --compare
		// comparison (pb, best, wr), empty keeps the setting's; layout: cm, fullgame or practice, empty for cm.
		bool start( const std::string& badge, bool coop, bool grow, const std::string& compare,
		            const std::string& layout );
		void tick( );

		// --hud-editor's states: the HUD layout editor over the sample run, with a demo recording. after start( ).
		// clang-format off
		// drag:              the speed element mid-drag, snapped to the screen's centre line, the info bar faded out.
		// top:               it is dropped at the top edge, so the bar moves to the bottom.
		// hidden:            the attempt element is hidden, so it has no frame.
		// nobar:             the info bar is hidden (H), leaving its hint.
		// options:           the timer, or the element the last --hud-option set, with its options panel.
		// picker:            120 elements from six made-up mods, two of them shown, and the Add element picker.
		// search:            the picker, searched for "speed".
		// picker-edit:       the picker with the timer selected.
		// picker-edit-right: the picker with an element in the right half selected.
		// resize:            the timer's resize handle held, its bottom edge snapped to the middle line.
		// clang-format on
		bool edit( const std::string& state );

		// --hud-element with --hud: each document joins the HUD as a mod's element does (sandbox_element_<n>, placed
		// by its top-left corner, no options of its own), so --hud-option and the editor reach it. false for a
		// document the UI refused.
		bool add_elements( const std::vector< std::string >& documents );

		// --hud-option: element, option and value, three words each, set in every layout; the option "visible" (1 or
		// 0) shows or hides the element instead. false for an element, option or value the HUD doesn't have.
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
		bool set_world_records( );
		void play_session( );
		void play_reset( std::int32_t start, std::size_t reached );
		void play_finish( std::int32_t start, std::int32_t ticks );
		bool link_partner( );
		bool install_hud( );
		void show_viewsnap( const std::string& state );
		void show_every_element( );
		void show_takeover( bool covered );
		void show_subtitles( const std::string& state );
		void set_mode( const std::string& badge, const std::string& layout );
		void set_up_game( bool coop );

		// the run each layout shows.
		bool start_fullgame_run( );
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

		const char* partner_setting( const char* name ) const;

		template < typename element_t >
		element_t& element( ) const {
			return static_cast< element_t& >( *m_components[ element_t::entry( ).m_place ] );
		}

		// a client that isn't started: the elements read its timers, its store and so on, which the sample fills.
		Client                  m_client;
		Events&                 m_events{ m_client.events( ) };
		Store&                  m_store{ m_client.store( ) };
		attempts::SessionStats& m_attempts{ m_client.get< attempts::SessionStats >( ) };
		timer::Timer&           m_timer{ m_client.get< timer::Timer >( ) };
		boards::Boards&         m_boards{ m_client.get< boards::Boards >( ) };
		fullgame::Timer&        m_fullgame{ m_client.get< fullgame::Timer >( ) };
		triggers::Matcher&      m_matcher{ m_client.get< triggers::SplitTriggers >( ).matcher( ) };  // --hud coop-long's trigger set
		coop::Link&             m_link{ m_client.get< coop::Link >( ) };
		std::string             m_partner_pb;  // the partner's p2sr_coop_pb

		Ui&             m_ui;
		game_state_t    m_state{ };
		tests::FakeGame m_game{ m_client.game( ), m_state };
		SampledHud      m_hud{ m_state };

		std::vector< std::unique_ptr< Component > > m_components{ make_components( ) };

		hud::HudEditor           m_editor;
		boards::PlaybackControls m_playback;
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
		std::string              m_folder;
		std::uint64_t            m_frame{ };
	};
}
