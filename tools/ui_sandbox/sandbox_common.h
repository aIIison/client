#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "callback.h"
#include "client.h"
#include "config.h"
#include "hud/crosshair.h"
#include "events.h"
#include "world/world_draw.h"
#include "pointer_cursor.h"
#include "run/run_mode.h"
#include "sample_cm.h"
#include "sample_demos.h"
#include "sample_fullgame_menu.h"
#include "sample_hud.h"
#include "sample_menu.h"
#include "sample_modpacks.h"
#include "sample_custom_actions.h"
#include "sample_viewsnaps.h"
#include "sample_workshop.h"
#include "sample_sar_import.h"
#include "sample_mods.h"
#include "sample_partner.h"
#include "sample_practice.h"
#include "sample_game_options.h"
#include "sample_triggers.h"
#include "sample_cm_finish.h"
#include "sample_workshop_finish.h"
#include "sample_pause.h"
#include "sample_player.h"
#include "sample_loading.h"
#include "sample_coop_lobby.h"
#include "jump_check.h"
#include "settings/about_rows.h"
#include "update_check/update_check.h"
#include "settings/feature_settings.h"
#include "settings/menu_sounds.h"
#include "settings/open_settings.h"
#include "sample_chat.h"
#include "sample_console.h"
#include "settings/session_panel.h"
#include "settings/settings_screen.h"
#include "ticks.h"
#include "timeline.h"
#include "ui.h"

#include <d3d9.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// what both ui_sandbox mains share: the command line, the UI over fake data
// and the body of a frame. main_windows.cpp and main_linux.cpp only make the
// window and the D3D9 device and pump the window's messages.
#include "coop/invite_card.h"

namespace p2sr::sandbox {

	struct options_t {
		std::string m_document;
		std::string m_screenshot;
		std::string m_game;     // Linux: the Portal 2 folder, for its DXVK-native and SDL2
		std::string m_badge;    // --badge: the run badge --hud and --menu show
		std::string m_compare;  // --compare pb|best|wr: what --hud's splits compare against

		// --hud-element: documents shown as HUD elements over whatever else runs, at any path (a mod's, say); with
		// --hud they join the HUD as a mod's element does, sandbox_element_<n>. --stylesheet: added to every document;
		// --unstyle takes it off again after a few frames, before --screenshot, to check the documents come back.
		std::vector< std::string > m_hud_elements;
		std::string                m_stylesheet;
		bool                       m_unstyle{ };

		float        m_wait{ 0.5f };  // --wait: seconds before --screenshot
		std::int32_t m_width{ 1600 };
		std::int32_t m_height{ 900 };
		bool         m_hidden{ };
		bool         m_help{ };  // --help, -h
		std::string  m_unknown;  // the first flag the sandbox doesn't know (or that lacks its value)
		bool         m_hud{ };
		bool         m_invite{ };  // --invite: --menu and --pause show a friend's coop invite

		// --player STATE: --menu's player card: noname, unknown, offline or loading; else everything is known
		std::string m_player;

		// --checklist [done|nosar]: --menu with the runner checklist over it, everything done or without a SAR setup
		bool        m_checklist{ };
		std::string m_checklist_state;

		// --board-account STATE: the boards account's row of --settings demos (sample_settings.cpp has the states)
		std::string m_board_account{ "unlinked" };

		bool        m_pause_chambers{ };  // --pause chambers: the pause menu's Select chamber list
		std::string m_pause_state;        // --pause swap|swap-off|demo: Swap host offered or greyed, or over a demo
		int         m_chapter{ };         // --chapter n: --cm and --pause chambers show chapter n, 1 the first
		bool        m_hud_coop{ };        // --hud coop: a linked coop partner's deltas too
		bool        m_hud_long{ };        // --hud long: the run turns long and the recording chip appears mid-run
		std::string m_hud_layout;         // --hud cm|fullgame|practice: a run in that mode, so the HUD shows its layout

		// --hud-option <element> <option> <value> (repeatable): the element's
		// option set in the layout shown, a choice by its id; the
		// option "visible" (1 or 0) shows or hides the element.
		std::vector< std::string > m_hud_options;
		bool                       m_settings{ };

		// --settings [section]: that section of the list (e.g. Performance), or a page (video, mods...)
		std::string  m_settings_section;
		std::int32_t m_settings_subsection{ 1 };  // --settings <page> [n]: the page's nth sub-section

		// --scaling smooth|point: the crosshair preview's Scaling in --settings.
		std::string m_scaling;

		// --set NAME VALUE: a switch (0, 1) or a text or choice setting as --settings starts.
		std::vector< std::pair< std::string, std::string > > m_set;

		bool         m_in_map{ };          // --in-map: --settings over the paused game, the Crosshair section locked
		std::int32_t m_switch_page{ -2 };  // --switch <page>: --settings opens that page (-1 the list) right before --screenshot

		// --probe <screen> <action>: the UI probe on a screen a few frames
		// apart, one per option, each report printed (UiBackend::request_probe).
		std::vector< std::pair< std::string, std::string > > m_probes;
		bool                                                 m_menu{ };
		bool                                                 m_mods{ };
		std::string                                          m_mods_view;  // --mods <id>: that mod's settings

		// --sar-import [empty | nothing | expanded | off | search <text>]: Settings > Import with the import's review
		bool        m_sar_import{ };
		std::string m_sar_import_state;  // and how it shows (sample_sar_import.h)
		std::string m_sar_import_query;
		bool        m_custom_actions{ };
		std::string m_custom_actions_state;  // --custom-actions [list|editor|remap_key|remap|keys]
		bool        m_viewsnaps{ };
		std::string m_viewsnaps_state;  // --viewsnaps [state] (SampleViewsnaps::start)
		std::string m_by_place;         // --by-place [tag|editor|maps|new|filter]: --settings Console with values by place
		bool        m_cm{ };
		bool        m_cm_imported{ };  // --cm imported: the store holds only the first start's import
		bool        m_cm_long{ };      // --cm long: hour-long times
		bool        m_cm_loading{ };   // --cm loading: the times come late
		bool        m_cm_board{ };     // --cm board [map]: the chamber's Board tab
		bool        m_cm_play{ };      // --cm play: Play pressed in Run mode with problems; the pre-run check holds it
		bool        m_fullgame_menu{ };
		std::string m_stats;    // --cm stats|board [map] or --fullgame-menu stats [many]: the attempt stats
		std::string m_partner;  // --partner [needed|downloading|ready|missing]: the state of its demos
		bool        m_practice{ };

		// --practice partner [state]: Doors with a recorded partner's demo in that state
		std::string m_practice_partner;
		std::string m_practice_takeover;
		bool        m_demos{ };
		std::string m_workshop;  // --workshop [empty|offline|download]; "full" without a word

		// --gpu nvidia|amd [off|on|boost]: the GPU Video's latency rows pretend the game has; none
		// without
		std::string m_gpu;
		std::string m_gpu_value;  // and the shown row's value

		// --available: every feature row installed, none shown as Unavailable (pictures for the player guide)
		bool        m_all_available{ };
		bool        m_triggers{ };
		std::string m_triggers_screen;  // --triggers [page|revert|make|editor|share|import|removed|stop|left|collapsed|inputs]
		bool        m_pause{ };
		bool        m_preflight{ };         // --preflight: the pause menu with the pre-run check over it
		bool        m_session{ };           // --session: the Session settings panel
		bool        m_session_practice{ };  // --session practice: in Practice mode

		// --session [practice] [cm|partner|story|host|fullgame|viewsnaps|takeover]: where the player is
		std::string m_session_place;
		bool        m_hud_editor{ };

		// --hud-editor
		// [drag|top|hidden|every|nobar|options|options-end|picker|search|picker-edit|picker-edit-right|share|import|
		// resize|ask]
		std::string m_hud_editor_state;
		bool        m_dropdown{ };  // --dropdown: --settings opens its first choice row's dropdown
		std::string m_colour;       // --colour NAME: --settings opens that colour row's picker
		bool        m_loading{ };
		bool        m_loading_fullgame{ };  // --loading fullgame: a fullgame run's time on it
		bool        m_loading_hung{ };      // --loading hung: a coop load that stands still
		std::string m_loading_picture;      // --loading workshop: a workshop map's picture
		std::string m_boot;                 // --boot: the start-up stage its bar is at
		std::string m_switching;            // --switching: "runs" or "instant"
		bool        m_coop_lobby{ };
		std::string m_coop_lobby_screen;  // --coop-lobby [host|guest]
		bool        m_console{ };
		std::string m_console_state;  // --console [output|complete|search|select|drag|tall|short|hover]
		bool        m_chat{ };
		std::string m_chat_state;  // --chat [feed|box|select|fade|partner]
		bool        m_cm_finish{ };

		// --cm-finish
		// [pb|wr|friends|splits|splits-best|splits-wr|splits-run|splits-pick|
		// browse|slower|noboard|cheated|unguarded|guest|partner|practice|coop]
		std::string m_cm_finish_state;
		bool        m_workshop_finish{ };
		std::string m_workshop_finish_state;  // --workshop-finish [pb|first|slower|cheated|save|long|black|next|away]
		std::string m_mid;                    // --mid dropdown|toast|hover|close|section|keys: what changes just before --screenshot
		std::string m_toasts;                 // --toasts [one | long | stack]: toasts at the start (stack: three); --mid toast then adds one

		// --record <folder>: --frames pictures at --fps in one run, each frame a fixed step on from the last (the UI's
		// clock too), saved as <folder>/00000.bmp on, after --warmup frames that aren't saved; --timeline <file> plays
		// scripted input over them (timeline.h).
		std::string  m_record;
		std::string  m_timeline;
		std::int32_t m_record_frames{ 600 };
		std::int32_t m_record_fps{ 60 };
		std::int32_t m_warmup{ 30 };

		// --jumps: presses the screen's switches and prints what jumps (jump_check.h); the exit code is 1 for any.
		bool m_jumps{ };

		// each frame is a fixed step on from the last, whatever the clock says.
		bool steps( ) const {
			return m_jumps || !m_record.empty( );
		}

		bool         m_frame_times{ };  // --frame-times: with --record, each frame's cost (events, update and draw) in ms
		std::string  m_mid_section;     // --mid section NAME: the Settings section it opens
		std::string  m_mid_keys;        // --mid keys down,down,delete: the keys it presses
		std::string  m_mid_menu;        // --mid menu NAME [X]: the setting whose row it right-clicks (at X, in pixels)
		std::string  m_mid_row;         // --mid row NAME: the Session settings row it scrolls to and focuses
		std::int32_t m_mid_x{ };        // --mid hover X Y: where the mouse moves, in pixels
		std::int32_t m_mid_y{ };
	};

	// the command line; anything that isn't an option is the document.
	options_t parse( int count, char** arguments );

	// --help or an unknown flag: prints the usage (and the error) and gives the
	// exit code; call it right after parse, before any window exists.
	bool exit_for_usage( const options_t& options, int& exit_code );

	// --badge: the run badge in this mode from made-up inputs, one per state: legal (also for an empty or unknown
	// state), fixes, modpacks, mods, both, plugins and cheats. practice is the clean setup, and the samples start in
	// practice mode for it.
	run_mode::badge_t sample_badge( const std::string& state, run_mode_t mode );

	// the mode a --badge state starts in.
	inline run_mode_t sample_mode( const std::string& state ) {
		return state == "practice" || state == "instant-practice" ? run_mode_t::practice : run_mode_t::run;
	}

	// the UI on the sandbox's device, the fake data model 'sandbox' and the
	// screen the options ask for: a document, --hud, --settings, --menu or --mods.
	class Sandbox {
	public:
		explicit Sandbox( const options_t& options );
		Sandbox( const Sandbox& )            = delete;
		Sandbox& operator=( const Sandbox& ) = delete;

		// attach the UI to device, drawing into window (an HWND or an
		// SDL_Window*) unless --hidden, and open the screen. false when
		// RmlUi couldn't start.
		bool start( IDirect3DDevice9* device, void* window );

		// the window changed size: reset the device to its new back buffer.
		void resize( D3DPRESENT_PARAMETERS& parameters, std::int32_t width, std::int32_t height );

		// draw and present one frame. false once --screenshot is saved and
		// the sandbox should quit.
		bool frame( const D3DPRESENT_PARAMETERS& parameters );

		// --pause: draw a stand-in for the game's frame on the back buffer.
		void paint_game_frame( std::int32_t width, std::int32_t height );

		// print the HUD timing and the UI's warnings, detach the UI, and look whether it left something on the device.
		void stop( );

		// after stop: whether --jumps found one, or the UI kept something on the device.
		bool failed( ) const noexcept {
			return m_jump_check.jumps( ) != 0 || m_kept_device;
		}

		// --probe: the last probe's report, if a frame ran it.
		void print_probe( );

	private:
		// one row of the fake list 'sandbox.rows' (test/list.rml shows it).
		struct row_t {
			char         m_name[ 32 ];
			std::int32_t m_value;
			bool         m_on;
		};

		const options_t&  m_options;
		IDirect3DDevice9* m_device{ };

		// what the UI made on the device was still there after it let go.
		bool m_kept_device{ };

		// --dropdown: opens the first choice row's dropdown on the screen showing.
		void open_dropdown( );

		// -- sandbox_start.cpp --

		// the steps of start.
		bool attach_ui( IDirect3DDevice9* device, void* window );
		void bind_sample_model( );
		void start_screen( );

		// one per screen the options can ask for.
		void start_hud( );
		void start_player( );
		void start_menu( );
		void start_mods( );
		void start_cm( );
		void start_custom_actions( );
		void start_viewsnaps( );
		void start_triggers( );
		void start_session( );
		void start_pause( );
		void start_loading( );
		void start_settings( );
		void start_document( );

		// the parts of --settings.
		void add_heading_buttons( );
		void add_row_buttons( );
		void add_import_rows( );
		bool add_settings_pages( );
		void install_settings_pages( );
		void start_crosshair_preview( );

		// the feature rows' states and their menus.
		void use_feature_rows( );
		void use_row_menu( );

		// --by-place: a few rows with values by place, and the state asked for.
		void show_by_place( );

		// the Session settings panel's callbacks.
		bool open_trigger_editor( );
		bool open_viewsnap_editor( );
		bool session_run_mode( ) const;
		void switch_session_practice( );
		void session_place( settings::session_where_t& where ) const;

		// the headings' buttons and the imports' rows.
		void press_edit_layout( std::int32_t );
		void press_import_times( std::int32_t );
		void press_open_folder( std::int32_t );
		bool press_offer( );  // the Updates heading's button of a development build
		void press_sar_import( std::int32_t action );
		void press_livesplit_import( std::int32_t action );

		// the crosshair's preview: the window it is for, and where its picture goes.
		float window_height( ) const;
		void  set_crosshair_preview( const char* source, std::int32_t width );

		// the row menus' callbacks.
		std::uint32_t row_offers( setting_id_t row ) const;
		void          turn_favourite( setting_id_t row );
		bool          place_label( setting_id_t row, std::size_t index, char* label, std::size_t size ) const;
		void          edit_place( setting_id_t row, std::int32_t index );
		void          bind_row( setting_id_t setting, settings::bind_kind_t kind );

		// -- sandbox_common.cpp --

		// the rest of start.
		void add_extras( );
		void show_start_toasts( );

		// the parts of a frame.
		void apply_late_flags( );
		void tick_screens( const D3DPRESENT_PARAMETERS& parameters, double seconds );
		bool capture( double seconds );
		void press_keys( );

		// --record: the time of the frame being made, the UI's clock too.
		static inline double m_record_seconds{ };

		static double record_clock( ) noexcept {
			return m_record_seconds;
		}

		// --settings <name> [n]: a page with its nth sub-section, or a section
		// of the list; false when there is none by that name.
		bool show_settings( const std::string& name, std::int32_t subsection );

		// --mid: opens the dropdown, adds a toast, moves the mouse or presses keys, once.
		void start_mid( );

		// --record: this frame's timeline input before the UI's frame, and
		// after it the cursor and the picture; false after the last one.
		void record_input( );
		bool record_frame( const D3DPRESENT_PARAMETERS& parameters );

		// --timeline's `@<screen> <name>`: `@hud <element>` is the HUD
		// editor's element, any other screen UiBackend::clickable_centre's
		// element by its action, `action#n` the nth with it.
		static bool resolve_target( void* context, const std::string& screen, const std::string& name, float& x,
		                            float& y );

		// a client that never starts, with a game of its own: the samples put its components in.
		Client          m_client;
		tests::FakeGame m_game{ m_client.game( ), const_cast< game_state_t& >( m_client.game_state( ) ) };
		Ui&             m_ui{ m_client.ui( ) };

		// fake data: a ticking timer any document can bind as {{ sandbox.time }},
		// a frame count and a list.
		ui_model_t        m_model{ invalid_model };
		char              m_time[ 16 ]{ "0.00" };
		std::int32_t      m_frames{ };
		row_t             m_rows[ 3 ]{ { "Portal Gun", 1, true }, { "Smooth Jazz", 2, false }, { "Cube Momentum", 3, true } };
		const std::size_t m_row_count{ 3 };

		// --mid: when its change was made, for the picture's report.
		double m_mid_at{ -1.0 };

		// --hud: the in-run HUD over a sample run instead of a document.
		SampleHud     m_hud;
		double        m_hud_us{ };
		std::uint64_t m_hud_frames{ };

		// --settings: the settings screen over a fake config instead of a document.
		Config&                    m_config{ m_client.config( ) };
		settings::FeatureSettings& m_feature_settings{ m_client.get< settings::FeatureSettings >( ) };  // over made-up states
		settings::SessionRows      m_session_rows{ m_config };                                          // the Session settings panel's values
		settings::SettingsScreen&  m_settings{ m_client.get< settings::OpenSettings >( ).screen( ) };
		Events                     m_crosshair_events;  // the Crosshair feature over the sample rows
		WorldDraw                  m_crosshair_draw;
		crosshair::Crosshair       m_crosshair;
		settings::SessionPanel     m_session;
		bool                       m_session_switched{ };  // Switch to Practice was pressed

		// the menu sounds' settings: the sandbox logs each sound
		// the UI plays instead of playing it.
		settings::MenuSounds& m_menu_sounds{ m_client.get< settings::MenuSounds >( ) };

		// who plays: the main menu's player card, and the profile box in the other screens' top bars.
		SamplePlayer m_player;

		// what stands behind the screens (scripts/lib/menu_pictures.ps1 adds them to a build).
		GamePictures m_pictures;

		// --menu: the main menu over a sample store; F1 opens the settings screen.
		SampleMenu m_menu;

		// --mods: Mods & modpacks in Settings, over made-up ones.
		SampleModpacks m_modpacks;
		SampleMods     m_mods;

		// --cm: the challenge mode browser over the mockup's chapter 1.
		SampleCm m_cm;

		// --fullgame-menu: the Fullgame screen over a few sample runs.
		SampleFullgameMenu m_fullgame_menu;

		// --practice: the Practice screen at a remembered map.
		SamplePractice m_practice;

		// --partner: a full coop run with a recorded partner.
		SamplePartner m_partner;

		// --demos: the Demos screen over a dozen sample demos.
		SampleDemos m_demos;

		// --workshop: the Workshop page over made-up maps.
		SampleWorkshop m_workshop;

		// the game's options and Keys & mouse in Settings over a made-up game.
		SampleGameOptions   m_game_options;
		SampleCustomActions m_custom_actions;
		SampleViewsnaps     m_viewsnaps;
		SampleSarImport     m_sar_import;

		// --triggers: the Triggers page in Settings, or the trigger editor over a made-up chamber.
		SampleTriggers m_triggers;

		// --settings: the About rows, as the client's.
		settings::AboutRows         m_about;
		update_check::dev_install_t m_offer_step{ update_check::dev_install_t::idle };
		std::int32_t                m_imported{ };  // the chambers "Import…" is at

		// --pause: the pause menu over a challenge mode chamber.
		SamplePause m_pause;

		// --loading: the loading screen over a load that moves on by itself.
		SampleLoading m_loading;

		// --coop-lobby: the coop lobby over a made-up Steam session.
		SampleCoopLobby m_coop_lobby;

		// --console: the client's console over made-up game output.
		SampleConsole m_console;

		// --chat: the client's chat feed and box.
		SampleChat m_chat;

		// --cm-finish: the run-finished panel over a finished chamber.
		SampleCmFinish m_cm_finish;

		// --workshop-finish: the panel at a workshop map's end.
		SampleWorkshopFinish m_workshop_finish;

		// --record and --timeline.
		Timeline                         m_timeline;
		JumpCheck                        m_jump_check;
		PointerCursor                    m_cursor;
		std::vector< os::input_event_t > m_timeline_events;
		bool                             m_cursor_shown{ };

		std::size_t  m_probed{ };        // --probe: the probes asked for so far
		std::int32_t m_switch_frame{ };  // --switch: the frame it switched in, 0 before

		std::chrono::steady_clock::time_point m_start;
		double                                m_last_frame{ };  // seconds since m_start
	};

	// a friend's coop invite on the card: Ally invites, Accept says
	// what the game would do.
	void sample_invite( coop_lobby::InviteCard& card );

	// -- what the samples share --

	// how many ticks these seconds are.
	inline std::int32_t ticks( double seconds ) {
		return static_cast< std::int32_t >( std::lround( seconds / static_cast< double >( default_interval_per_tick ) ) );
	}

	// a map of a run: loaded, started at from and left at to. the state's map and tick follow it.
	void play_map( Events& events, game_state_t& state, std::uint64_t& frame, const char* map, std::int32_t from,
	               std::int32_t to );

	// a toast that says what the game would do now, with the name in it; true, as a button's action answers.
	bool say( Ui& ui, const char* format, const char* name );

	// a closed screen comes back after about a second at 60 fps.
	inline constexpr int reopen_frames{ 60 };

	// what the game was told since the last call, as a toast and in the output, for a --timeline check of which keys acted:
	// nothing runs it here.
	void show_commands( Client& client, tests::FakeGame& game );

	// counts the frames a screen has been closed; true when it opens again now.
	inline bool reopens( bool showing, int& closed_frames ) {
		closed_frames = showing ? 0 : closed_frames + 1;
		return closed_frames >= reopen_frames;
	}

	// the size of a workshop map's made-up picture.
	inline constexpr std::int32_t sample_picture_width{ 320 };
	inline constexpr std::int32_t sample_picture_height{ 180 };
}
