#include "game_options/portal_funnel.h"
#include "practice/practice_rows.h"
#include "sample_settings.h"

#include "board_submit/submit_rows.h"
#include "board_submit/submit_rules.h"
#include "challenge_mode/cm_finish_board.h"
#include "console/console.h"
#include "demos/demos.h"
#include "game_options/cvar_rows.h"
#include "latency_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "run/route_line.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"

#include <iterator>

namespace p2sr::sandbox {
	namespace {
		setting_info_t toggle( const char* name, const char* owner, const char* section, const char* label,
		                       const char* description, bool on ) {
			return { name, owner, section, label, description, setting_type_t::toggle,
			         on ? 1.0 : 0.0, 0.0, 0.0, nullptr };
		}

		setting_info_t number( const char* name, const char* section, const char* label, const char* description,
		                       setting_type_t type, double value, double minimum, double maximum ) {
			return { name, "client", section, label, description, type, value, minimum, maximum, nullptr };
		}

		// choices the settings screen shows as dropdowns.
		constexpr setting_choice_t comparisons[]{
		    { "pb", "Personal best" },
		    { "best", "Best segments" },
		    { "wr", "World record" },
		    { "run", "Board run" },
		};

		constexpr setting_choice_t categories[]{
		    { "sp", "Single Player" }, { "coop", "Coop" }, { "coop_amc", "Coop AMC" } };
		constexpr setting_choice_t starts[]{
		    { "new_game", "New game" }, { "container", "Container Ride save" }, { "vault", "Vault save" } };
		constexpr setting_choice_t robots[]{ { "blue", "Atlas (blue)" }, { "orange", "P-body (orange)" } };
		constexpr setting_choice_t styles[]{ { "portal2", "Portal 2" },
		                                     { "classic", "Classic" },
		                                     { "classic_dot", "Classic with a centre dot" },
		                                     { "t", "T" },
		                                     { "t_dot", "T with a centre dot" },
		                                     { "dot", "Dot" },
		                                     { "picture:ring", "ring (picture)" } };
		constexpr setting_choice_t indicators[]{ { "portal2", "Portal 2" },
		                                         { "brackets", "Brackets" },
		                                         { "bars", "Bars" },
		                                         { "squares", "Squares" },
		                                         { "pictures:pads", "pads (pictures)" } };
		constexpr setting_choice_t scalings[]{ { "smooth", "Smooth" }, { "point", "Point (crisp)" } };
		constexpr setting_choice_t blocks[]{ { "all", "All" }, { "list", "The list" }, { "none", "None" } };

		setting_info_t choice( const char* name, const char* section, const char* label, const char* description,
		                       const char* value, const setting_choice_t* choices, std::size_t count ) {
			return { name, "client", section, label, description, setting_type_t::choice,
			         0.0, 0.0, 0.0, value, choices, count };
		}

		setting_info_t text( const char* name, const char* section, const char* label, const char* description,
		                     const char* value ) {
			return { name, "client", section, label, description, setting_type_t::text, 0.0, 0.0, 0.0, value };
		}
	}

	namespace {
		void add_run_settings( Config& config ) {
			const setting_info_t samples[]{
			    choice( "timer_compare", "Timer", "Race against",
			            "What splits are measured against. Board run: the one picked there, else the world record.",
			            "pb", comparisons, std::size( comparisons ) ),
			    number( "auto_restart_margin", "Challenge mode", "Seconds behind your PB",
			            "The chamber restarts once you are this far behind.", setting_type_t::decimal, 0.5, 0.0, 60.0 ),

			    // the fullgame timer's rows.
			    choice( "fullgame_category", "Fullgame", "Category", "What your run is timed and saved as.", "sp",
			            categories, std::size( categories ) ),
			    toggle( "fullgame_chapter_splits", "client", "Fullgame", "Split per chapter",
			            "One split per chapter, not per map. Deltas need a PB split the same way.", false ),
			    toggle( "fullgame_experimental", "client", "Fullgame", "Experimental categories",
			            "Adds Single Player SLA. The client's menus change its times.", false ),

			    // how runs start.
			    choice( "fullgame_start", "Fullgame", "Single player", "How a full run and chapter 1 begin.",
			            "new_game", starts, std::size( starts ) ),
			    toggle(

			        // what the chapter runs start with.
			        "fullgame_chapter_betsrighter", "client", "Fullgame", "Chapters start with betsrighter",
			        "No damage in chapters 2 to 9, as in the middle of a full run. Off has its own PBs.", true ),
			    toggle( "fullgame_chapter_fly", "client", "Fullgame", "Chapter 9 starts with CFG",
			            "The crouch fly glitch, as a full run carries it over. Off has its own PBs.", true ),

			    // the pause menu adds it (pause_screen.h).
			    toggle( "confirm_mode_switch", "client", "Interface", "Ask before switching mode",
			            "In the pause menu, when you switch to Practice during a run.", true ),

			    // the practice slots.
			    number( "bookmark_slot", "Practice", "Bookmark slot", "The one your bookmark keys use.",
			            setting_type_t::integer, 1.0, 1.0, 9.0 ),
			    number( "savestate_slot", "Practice", "Savestate slot", "The one your savestate keys use.",
			            setting_type_t::integer, 1.0, 1.0, 9.0 ),
			};

			// in this order, as the features add them.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		void add_practice_settings( Config& config ) {
			const setting_info_t samples[]{
			    // the tools' rows, as Practice and RecordedPartner add them.
			    toggle( "tool_noclip", "client", "Practice", "Noclip", "Fly through walls and floors.", false ),
			    toggle( "tool_timescale", "client", "Practice", "Timescale", "Plays at the Practice timescale.",
			            false ),

			    // the timescale and its speed.
			    number( "practice_timescale", "Practice", "Practice timescale",
			            "The game's speed while Timescale is on.", setting_type_t::decimal, 0.5, 0.1, 10.0 ),
			    number( "instant_restart_lead", "Practice", "Wait after a restart",
			            "An instant restart puts you this many seconds before the door or elevator lets you go.",
			            setting_type_t::decimal, 3.0, 0.0, 15.0 ),

			    // coop.
			    toggle( "coop_remote_view", "client", "Coop", "Always show partner's view",
			            "Keeps the view open, as if you held the Remote view key.", false ),
			    toggle( "tool_recorded_partner", "client", "Practice", "Recorded partner",
			            "Replays a board run's partner. Switching it on starts the chamber again.", false ),
			    toggle( "guest_bookmarks", "client", "Practice", "Guest bookmarks",
			            "Your guest can load its bookmarks in your game.", true ),
			    toggle( "guest_savestates", "client", "Practice", "Guest savestates",
			            "Your guest can save and load savestates in your slots. A load takes both of you back.", true ),

			    // the rows with only a button.
			    toggle( settings::editors_row, "client", settings::tools_section, "Editors",
			            "Move split triggers and viewsnaps in the world.", false ),
			    toggle( "tool_board_import", "client", "Import times", "Leaderboards",
			            "Your PBs, their history and golds.", false ),

			    // the account on the boards, and submitting runs.
			    board_submit::account_setting_info( ),
			    board_submit::submit_setting_info( ),

			    // the EHM tools.
			    number( "ehm_slot", "Practice", "Entity slot", "The slot whose serial Set slot serial changes.",
			            setting_type_t::integer, 0.0, 0.0, 8191.0 ),
			    number( "ehm_serial", "Practice", "Serial",
			            "What the slot gets once its entity is removed. 16384 causes EHM.", setting_type_t::integer,
			            16384.0, 0.0, 32767.0 ),
			    choice( "recorded_partner_robot", "Practice", "You play",
			            "A board run's partner plays the other robot.", "orange", robots, std::size( robots ) ),

			    // the recorded partner's timing row, from the feature itself.
			    recorded_partner::timing_setting_info( ),

			    // the takeover's.
			    number( "takeover_point", "Practice", "Take over at",
			            "Seconds the world record plays before you do. At 0 you press Take over when you want.",
			            setting_type_t::decimal, 12.4, 0.0, 3600.0 ),
			    number( "takeover_lead_in", "Practice", "Lead-in",
			            "How many seconds of the run you see before the point.", setting_type_t::decimal, 1.0, 0.0,
			            5.0 ),

			    // the triggers' rows.
			    toggle( "trigger_view_every_trigger", "client", "Triggers", "Show every map trigger",
			            "Also draws the triggers your splits don't use, in grey.", false ),
			    toggle( "triggers_base_updates", "client", "Triggers", "Keep community sets up to date",
			            "Checks once a day. Your own are never changed.", true ),
			};

			// in this order.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		// the Crosshair section as crosshair.cpp adds it.
		void add_crosshair_settings( Config& config ) {
			const setting_info_t samples[]{
			    number( "hud_scale", "HUD", "HUD scale",
			            "The size of the whole HUD, on top of each element's own size.", setting_type_t::integer, 100.0,
			            50.0, 200.0 ),

			    // the style and its measures.
			    choice( "crosshair_style", "Crosshair", "Style",
			            "The game's own, a shape, or your own .png from the folder, up to 256 pixels a side.", "portal2", styles,
			            std::size( styles ) ),
			    number( "crosshair_size", "Crosshair", "Arm length", "In pixels.", setting_type_t::decimal, 6.0, 0.0,
			            64.0 ),
			    number( "crosshair_gap", "Crosshair", "Gap", "In pixels.", setting_type_t::decimal, 3.0, 0.0, 64.0 ),
			    number( "crosshair_line_thickness", "Crosshair", "Thickness", "In pixels.", setting_type_t::decimal,
			            2.0, 0.5, 16.0 ),
			    number( "crosshair_outline", "Crosshair", "Outline", "A black border, so it shows on any wall.",
			            setting_type_t::decimal, 1.0, 0.0, 4.0 ),

			    // how the sizes scale and draw.
			    toggle( "crosshair_resolution_scale", "client", "Crosshair", "Scale with resolution",
			            "For the crosshair and the portal indicator: their sizes are for 1080p and grow with the screen. Off: "
			            "exact pixels.",
			            false ),
			    choice( "crosshair_scaling", "Crosshair", "Scaling",
			            "Smooth softens the edges, Point keeps every edge on a whole pixel.", "smooth", scalings,
			            std::size( scalings ) ),

			    // the colours.
			    text( "crosshair_colour", "Crosshair", "Colour", "", "#00FF00" ),
			    text( "quickhud_blue", "Crosshair", "Blue portal colour", "", "#40A0FF" ),
			    text( "quickhud_orange", "Crosshair", "Orange portal colour", "", "#FFA020" ),

			    // the portal indicator.
			    choice( "quickhud_style", "Crosshair", "Style",
			            "For your own pictures, add a folder with blue_empty.png, blue_placed.png, orange_empty.png and "
			            "orange_placed.png.",
			            "portal2", indicators, std::size( indicators ) ),
			};

			// in this order.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		// Demos, Leaderboards, Menu, Console, Import, Updates and the HUD.
		void add_client_settings( Config& config ) {
			const setting_info_t samples[]{
			    // demos.
			    number( "demos_keep", "Demos", "Demos to keep",
			            "The oldest past this many are deleted, PBs never. 0 keeps all. A full run counts as one.",
			            setting_type_t::integer, 100.0, 0.0, 100000.0 ),
			    choice( "demo_commands_block", "Demos", "Block demo commands",
			            "Stops a demo's commands from changing your setup.", "all", blocks, std::size( blocks ) ),
			    text( "demo_commands_blocked", "Demos", "Blocked demo commands",
			          "Names or starts of names, with commas between.", "m_,sensitivity,fov" ),

			    // leaderboards.
			    text( "speedrun_name", "Leaderboards", "Your speedrun.com name",
			          "Shows your full game times and places on the main menu, "
			          "and marks your runs on the speedrun.com boards.",
			          "" ),
			    toggle( "leaderboard_old_fallback", "client", "Leaderboards", "Use the old boards when offline",
			            "For single player times and demos.", true ),
			    number( "leaderboard_demo_cache_mb", "Leaderboards", "Demo cache size (MB)",
			            "For downloaded demos. The ones watched longest ago go first.", setting_type_t::integer, 1024.0,
			            32.0, 65536.0 ),
			    number( "workshop_maps_gb", "Workshop", "Downloaded workshop maps (GB)",
			            "The ones not played for longest go first.", setting_type_t::integer, 5.0, 1.0, 100.0 ),

			    // the menu.
			    number( "startup_film_volume", "Menu", "Startup film volume",
			            "How loud the film at the start is, on top of the master volume.", setting_type_t::integer, 35.0, 0.0, 100.0 ),

			    // the core adds it before the Console feature adds its rows.
			    console::details_setting_info( ),
			    number( "console_height", "Console", "Console height", "How far down the screen it reaches.",
			            setting_type_t::integer, 40.0, 20.0, 90.0 ),
			    number( "console_notify_lines", "Console", "Lines at the top left",
			            "How many recent lines show while you play.", setting_type_t::integer, 0.0, 0.0, 32.0 ),
			    number( "console_notify_time", "Console", "Seconds they stay", "", setting_type_t::integer, 8.0, 1.0,
			            60.0 ),
			    toggle( "console_hide_known", "client", "Console", "Hide known game messages",
			            "Leaves out what the game prints all the time. Hidden lines don't come back.", true ),
			    toggle( "console_own_filters", "client", "Console", "Your own filters",
			            "Lines to hide or to keep, in a text file. SAR's work too.", false ),

			    // the chat's.
			    number( "chat_line_seconds", "Chat", "Seconds a chat line stays", "Before it fades.",
			            setting_type_t::integer, 12.0, 1.0, 60.0 ),

			    // the imports' rows (their *_client.cpp in features/): the runner checklist's, the SAR setup's, then
			    // LiveSplit's.
			    toggle( "tool_checklist", "client", "Import", "Runner checklist",
			            "SAR, LiveSplit, auto-submit, speedrun.com and your HUD, one after the other.", false ),
			    toggle( "tool_sar_import", "client", "Import", "SourceAutoRecord or srconfigs",
			            "Binds, settings and split triggers. You see everything before it is applied.", false ),
			    toggle( "livesplit_import", "client", "Import", "LiveSplit",
			            "PB, golds and every attempt, from a splits file.", false ),

			    // updates.
			    toggle( "update_check", "client", "Updates", "Check for updates", "Each time the client starts.",
			            true ),
			    toggle( "update_prereleases", "client", "Updates", "Test versions too",
			            "Releases that come out before a full one.", true ),
			    toggle( "update_install", "client", "Updates", "Install by itself",
			            "As the game starts. A slow download goes on while you play.", true ),
			};

			// in this order.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		// the viewsnaps' rows, as the feature adds them.
		void add_viewsnap_settings( Config& config ) {
			for( std::size_t index = 0; index < viewsnaps::row_count; ++index )
				config.add( viewsnaps::rows( )[ index ] );

			viewsnaps::base_updates_enabled( config );

			// a map's route row, as the feature adds it (Crazy Box has three routes).
			static constexpr setting_choice_t crazy_box_routes[]{ { "viewsnap_crazy_box=easy", "Easy" },
			                                                      { "viewsnap_crazy_box=hard", "Hard" },
			                                                      { "viewsnap_crazy_box=cm", "CM" } };
			config.add( { "viewsnap_route_sp_a3_crazy_box", "client", viewsnaps::section, "Crazy Box",
			              "Which of this map's viewsnap routes arms.", setting_type_t::choice, 0.0, 0.0, 0.0,
			              "viewsnap_crazy_box=easy", crazy_box_routes, std::size( crazy_box_routes ) } );
		}
	}

	void add_sample_settings( Config& config ) {
		config.add( cm::board_start_setting( ) );

		// the client's own settings besides the feature rows, as its features add them (labels, sections, types), so
		// Settings' pages look as in the game. key codes are the engine's: 29 is S. the client's own keys are game
		// binds on Keys & mouse, so only a mod's key is here.
		add_run_settings( config );
		add_practice_settings( config );
		add_crosshair_settings( config );
		add_client_settings( config );
		add_viewsnap_settings( config );
	}

	void add_sample_latency_rows( Config& config, const std::string& gpu, const std::string& value ) {
		// the config keeps pointers into the rows' lists: they live as long.
		// the rows outlive this call.
		static LatencyRows rows;
		latency_path_t     have = latency_path_t::client;

		if( gpu == "nvidia" )
			have = latency_path_t::reflex;

		if( gpu == "amd" )
			have = latency_path_t::anti_lag;

		if( !rows.add( config ) )
			return;

		rows.offer( have );

		// the value goes into whichever row this card shows.
		if( !value.empty( ) )
			config.set_text( config.find( have == latency_path_t::anti_lag ? LatencyRows::anti_lag_setting
			                                                               : LatencyRows::reflex_setting ),
			                 value.c_str( ) );
	}

	namespace {
		// the sandbox rows' mode is the Practice mode this stands for (--session practice).
		bool sample_practice = true;

		// --available: no row stands for a feature that couldn't install.
		bool sample_all_available = false;

		// a game started without instant savestates.
		bool sample_no_savestates = false;

		// the map is a challenge mode one: Run mode lets the funnel row act.
		bool sample_challenge_mode = true;

		// the tools' pretend state: noclip on, the others off; a click switches them.
		bool sample_tools[ 3 ]{ true, false, false };

		bool tool_on( void* context ) {
			return *static_cast< bool* >( context );
		}

		void switch_tool( void* context, std::int32_t ) {
			*static_cast< bool* >( context ) = !*static_cast< bool* >( context );
		}

		// the buttons' tools act in the game only.
		void do_nothing( void*, std::int32_t ) {
		}

		void apply_nothing( void*, feature_t, int, bool ) {
		}

		bool feature_available( void*, feature_t which ) {
			return sample_all_available || ( which != demos::Demos::which( ) && which != row_named( "shadow_depth_fps" ) );
		}

		const char* feature_reason( void*, feature_t which ) {
			return which == demos::Demos::which( ) ? "the demo recorder's hook wasn't found on this build"
			                                       : "optional shadow-depth reuse unavailable";
		}

		// as features/settings/feature_settings_client.cpp's row_need says it.
		const char* feature_need( void*, feature_t which ) {
			if( which == route_line::RouteLine::which( ) && !sample_challenge_mode )
				return "The route line needs challenge mode";

			return sample_no_savestates && which == practice::Savestates::which( )
			           ? "Needs Restart with instant savestates, at the top right"
			           : nullptr;
		}

		bool allowed_in_run( void*, feature_t which ) {
			return which == game_options::PortalFunnel::which( ) && sample_challenge_mode;
		}

		const char* locked_reason( void*, const char* setting ) {
			if( std::strcmp( setting, board_submit::submit_setting ) == 0 )
				return board_submit::approval_note;

			return !sample_challenge_mode && std::strcmp( setting, recorded_partner::row_setting ) == 0
			           ? recorded_partner::needs_challenge_mode
			           : nullptr;
		}

		// -- the boards account's row --

		// how it stands, and whether the player's name is known.
		struct sample_account_t {
			const char*                 m_name;
			board_submit::account_row_t m_row;
			const char*                 m_player;
		};

		using board_submit::link_state_t;

		constexpr sample_account_t sample_accounts[]{
		    { "unlinked", { link_state_t::unlinked, false }, "" },
		    { "sar", { link_state_t::unlinked, true }, "" },
		    { "waiting", { link_state_t::waiting, false }, "" },
		    { "checking", { link_state_t::checking, false }, "" },
		    { "linked", { link_state_t::linked, false }, "" },
		    { "named", { link_state_t::linked, false }, "Chell" },
		    { "unreached", { link_state_t::unreached, false }, "" },
		    { "refused", { link_state_t::refused, false }, "" },
		};

		const char* account_note( void* context ) {
			static char note[ 160 ];

			// the last characters of no key at all.
			const auto& sample = *static_cast< const sample_account_t* >( context );
			sample.m_row.note( sample.m_player, "\xE2\x80\xA6"
			                                    "0000",
			                   note, sizeof( note ) );

			return note;
		}

		bool account_second_button( void* context ) {
			const auto& sample = *static_cast< const sample_account_t* >( context );
			return sample.m_row.action( 1 ) != board_submit::link_action_t::none;
		}

		run_mode_t sample_rows_mode( void* context ) {
			return *static_cast< const bool* >( context ) ? run_mode_t::practice : run_mode_t::run;
		}

		// slow walk and fullbright, as game_options::CvarRows adds them.
		void add_cvar_rows( Config& config ) {
			// the movement rows, then fullbright's.
			for( const setting_info_t& row : {
			         setting_info_t{ game_options::CvarRows::slow_walk_setting, "client",
			                         game_options::CvarRows::movement_section, "Slow walk",
			                         "Walks at Slow walk speed while its key is held.", setting_type_t::toggle, 0.0,
			                         0.0, 0.0, nullptr },
			         setting_info_t{ game_options::CvarRows::slow_speed_setting, "client",
			                         game_options::CvarRows::movement_section, "Slow walk speed",
			                         "How fast you walk while the Slow walk key is down. 175 is the game's normal "
			                         "speed.",
			                         setting_type_t::integer, game_options::slow_walk_default, 0.0,
			                         walk_speed, nullptr },
			         setting_info_t{ game_options::CvarRows::fullbright_setting, "client",
			                         game_options::CvarRows::fullbright_section, "Fullbright",
			                         "Lights dark rooms a little. Allowed in runs.", setting_type_t::toggle, 0.0, 0.0,
			                         0.0, nullptr },
			         setting_info_t{ game_options::CvarRows::brightness_setting, "client",
			                         game_options::CvarRows::fullbright_section, "Fullbright brightness",
			                         "How much light it adds.", setting_type_t::decimal,
			                         game_options::fullbright_default, 0.0, 1.0, nullptr },
			     } )
				config.add( row );
		}
	}

	void set_sample_practice( bool practice ) {
		sample_practice = practice;
	}

	void add_sample_tool_rows( settings::SettingsScreen& screen ) {
		const char* const names[ 3 ]{ "tool_noclip", "tool_timescale", "tool_recorded_partner" };

		for( std::size_t index = 0; index < 3; ++index ) {
			// each tool shows its pretend state and a click switches it.
			settings::row_tool_t tool{ names[ index ] };
			tool.m_context = &sample_tools[ index ];
			tool.m_state   = &tool_on;
			tool.m_act     = &switch_tool;

			screen.set_row_tool( tool );
		}

		// the savestate slot's row saves and loads.
		screen.set_row_tool( { "savestate_slot",
		                       nullptr,
		                       &do_nothing,
		                       nullptr,
		                       { "save", "export" },
		                       { "Save savestate", "Load savestate" } } );

		screen.set_row_tool( { "bookmark_slot",
		                       nullptr,
		                       &do_nothing,
		                       nullptr,
		                       { "save", "export" },
		                       { "Save bookmark", "Load bookmark" } } );
		screen.set_row_tool( { "console_own_filters", nullptr, &do_nothing, nullptr, { }, { }, { "Open file" } } );
		screen.set_row_tool( { "ehm_serial", nullptr, &do_nothing, nullptr, { "check" }, { "Set slot serial" } } );
	}

	void add_sample_account_row( settings::SettingsScreen& screen, const std::string& state ) {
		for( const sample_account_t& sample : sample_accounts ) {
			if( state != sample.m_name )
				continue;

			settings::row_tool_t account{ board_submit::account_setting };
			account.m_context      = const_cast< sample_account_t* >( &sample );
			account.m_act          = &do_nothing;
			account.m_note         = &account_note;
			account.m_second_shown = &account_second_button;

			account.m_labels[ 0 ] = sample.m_row.label( 0 );
			account.m_labels[ 1 ] = account_second_button( account.m_context ) ? sample.m_row.label( 1 ) : "Paste key";
			screen.set_row_tool( account );
		}
	}

	void add_sample_feature_settings( Config& config, settings::FeatureSettings& rows, bool practice,
	                                  bool all_available, bool no_savestates, bool challenge_mode ) {
		sample_all_available  = all_available;
		sample_no_savestates  = no_savestates;
		sample_challenge_mode = challenge_mode;

		// slow walk and fullbright first, then the feature rows.
		add_cvar_rows( config );

		settings::FeatureSettings::sources_t sources{ };
		sources.m_apply       = &apply_nothing;
		sources.m_available   = &feature_available;
		sources.m_reason      = &feature_reason;
		sources.m_need        = &feature_need;
		sources.m_run_allowed = &allowed_in_run;
		sources.m_locked      = &locked_reason;

		// the rows' mode, which --session switches.
		sample_practice   = practice;
		sources.m_context = &sample_practice;
		sources.m_mode    = &sample_rows_mode;

		sources.m_set_performance = []( void*, bool ) {};
		rows.install( config, sources );
	}
}
