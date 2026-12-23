#include "sample_settings.h"

#include "challenge_mode/cm_finish_board.h"
#include "console/console.h"
#include "game_options/cvar_rows.h"
#include "latency_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"

#include <iterator>

namespace p2sr::sandbox {
	namespace {
		setting_info_t toggle( const char* name, const char* owner, const char* section, const char* label,
		                       const char* description, bool on ) {
			return { name,           owner, section, label,  description, setting_type_t::toggle,
			         on ? 1.0 : 0.0, 0.0,   0.0,     nullptr };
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
		constexpr setting_choice_t zones[]{ { "first", "First split" }, { "next", "Next split" } };
		constexpr setting_choice_t points[]{ { "own", "Your point" },
		                                     { "7.42 Blue portal", "7.42 Blue portal" },
		                                     { "12.10 Exit door opens", "12.10 Exit door opens" } };
		constexpr setting_choice_t robots[]{ { "blue", "Atlas (blue)" }, { "orange", "P-body (orange)" } };
		constexpr setting_choice_t styles[]{ { "classic", "Classic" },
		                                     { "classic_dot", "Classic with a centre dot" },
		                                     { "t", "T" },
		                                     { "t_dot", "T with a centre dot" },
		                                     { "dot", "Dot" },
		                                     { "picture:ring", "ring (picture)" } };
		constexpr setting_choice_t indicators[]{ { "brackets", "Brackets" },
		                                         { "bars", "Bars" },
		                                         { "squares", "Squares" },
		                                         { "hidden", "Hidden" },
		                                         { "pictures:pads", "pads (pictures)" } };
		constexpr setting_choice_t scalings[]{ { "smooth", "Smooth" }, { "point", "Point (crisp)" } };
		constexpr setting_choice_t blocks[]{ { "all", "All" }, { "list", "The list" }, { "none", "None" } };

		setting_info_t choice( const char* name, const char* section, const char* label, const char* description,
		                       const char* value, const setting_choice_t* choices, std::size_t count ) {
			return { name, "client", section, label, description, setting_type_t::choice,
			         0.0,  0.0,      0.0,     value, choices,     count };
		}

		setting_info_t text( const char* name, const char* section, const char* label, const char* description,
		                     const char* value ) {
			return { name, "client", section, label, description, setting_type_t::text, 0.0, 0.0, 0.0, value };
		}
	}

	namespace {
		void add_run_settings( Config& config ) {
			const setting_info_t samples[]{
			    choice(
			        "timer_compare", "Timer", "Compare against",
			        "What the timer's splits and final time are measured against: your PB, your best segments added "
			        "up, the world record, or a run you chose on a chamber's board.",
			        "pb", comparisons, std::size( comparisons ) ),
			    number( "auto_restart_margin", "Challenge mode", "Auto-restart margin",
			            "With auto-restart on, restart once you are this many seconds behind your PB.",
			            setting_type_t::decimal, 0.5, 0.0, 60.0 ),

			    // the fullgame timer's rows.
			    choice( "fullgame_category", "Fullgame", "Category", "The category runs are timed and kept under.",
			            "sp", categories, std::size( categories ) ),
			    toggle( "fullgame_chapter_splits", "client", "Fullgame", "Split per chapter",
			            "Splits once per chapter instead of on every map change.", false ),
			    toggle( "fullgame_experimental", "client", "Fullgame", "Experimental categories",
			            "Adds Single Player SLA and its chapters to the categories. Menuing is timed there, and the "
			            "client's own menu makes those times differ from the stock game's.",
			            false ),

			    // how runs start.
			    choice(
			        "fullgame_start", "Fullgame", "Single player start",
			        "How Single Player and chapter 1 runs start: a new game, or the Container Ride or Vault save with "
			        "the time the rules give it.",
			        "new_game", starts, std::size( starts ) ),
			    toggle(

			        // what the chapter runs start with.
			        "fullgame_chapter_betsrighter", "client", "Fullgame", "Chapter runs start with betsrighter",
			        "Chapters 2 to 9 start as a full game run carries on: the player takes no damage. A board variable "
			        "on speedrun.com.",
			        true ),
			    toggle( "fullgame_chapter_fly", "client", "Fullgame", "Chapter 9 starts with crouch fly",
			            "Chapter 9 starts with the funnel crouch fly carried over from Repulsion Polarity. A board "
			            "variable on speedrun.com.",
			            true ),

			    // the pause menu adds it (pause_screen.h).
			    // the pause menu adds it (pause_screen.h).
			    toggle(
			        "confirm_mode_switch", "client", "Interface", "Confirm mode switches",
			        "Switching from Run to Practice while a run is going asks first. Off switches at once. Leaving a "
			        "run (Restart, Exit, Quit) always asks.",
			        true ),

			    // the practice slots.
			    number( "bookmark_slot", "Practice", "Bookmark slot",
			            "The bookmark, 1 to 9, that Save bookmark and Load bookmark use.", setting_type_t::integer, 1.0,
			            1.0, 9.0 ),
			    number( "savestate_slot", "Practice", "Savestate slot",
			            "The savestate, 1 to 9, that Save savestate and Load savestate use.", setting_type_t::integer,
			            1.0, 1.0, 9.0 ),
			};

			// in this order, as the features add them.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		void add_practice_settings( Config& config ) {
			const setting_info_t samples[]{
			    // the tools' rows, as Practice and RecordedPartner add them.
			    toggle( "tool_noclip", "client", "Practice", "Noclip",
			            "Flies through walls and floors while on. The same as the Noclip bind.", false ),
			    toggle( "tool_timescale", "client", "Practice", "Timescale",
			            "Plays at the Practice timescale while on. The same as the Timescale bind.", false ),

			    // the timescale and its speed.
			    number( "practice_timescale", "Practice", "Practice timescale",
			            "The game's speed while the Timescale bind has it switched on.", setting_type_t::decimal, 0.5,
			            0.1, 10.0 ),
			    number( "instant_restart_lead", "Practice", "Time before the start",
			            "How many seconds before you can go an instant restart puts you.", setting_type_t::decimal, 3.0,
			            1.0, 15.0 ),

			    // the two loops.
			    toggle( "tool_segment_loop", "client", "Practice", "Loop between splits",
			            "Plays the segment from the Loop start split to the Loop end split over and over while on. The "
			            "same as the Loop between splits bind.",
			            false ),
			    toggle(
			        "tool_loop_bookmarks", "client", "Practice", "Loop between bookmarks",
			        "Plays the segment from bookmark 1 to bookmark 2 on this map over and over while on. The same as "
			        "the Loop between bookmarks bind.",
			        false ),

			    // coop.
			    toggle(
			        "coop_remote_view", "client", "Coop", "Always show partner's view",
			        "Keeps your coop partner's view open the whole time, as if you held the Remote view key; that key "
			        "still works as usual.",
			        false ),
			    toggle( "tool_recorded_partner", "client", "Practice", "Recorded partner",
			            "Replays a board run's partner as the other robot while on. Switching it on starts this coop "
			            "chamber again with it.",
			            false ),
			    toggle(
			        "guest_bookmarks", "client", "Practice", "Guest bookmarks",
			        "In Practice mode, lets your coop guest load its bookmarks, which moves its player in your game. "
			        "Off refuses them.",
			        true ),
			    toggle( "guest_savestates", "client", "Practice", "Guest savestates",
			            "In Practice mode, lets your coop guest save and load savestates in your game. A load takes "
			            "both of you back. Off refuses them.",
			            true ),

			    // what the split loop plays between.
			    choice( "split_loop_start", "Practice", "Loop start split",
			            "The split zone Loop between splits starts in, from this map's splits.", "first", zones,
			            std::size( zones ) ),
			    choice( "split_loop_end", "Practice", "Loop end split",
			            "The split zone that ends a pass of Loop between splits.", "next", zones, std::size( zones ) ),

			    // the EHM tools.
			    number( "ehm_slot", "Practice", "EHM entity slot",
			            "The entity slot, 0 to 8191, whose serial Set slot serial changes.", setting_type_t::integer,
			            0.0, 0.0, 8191.0 ),
			    number(
			        "ehm_serial", "Practice", "EHM serial",
			        "The serial, 0 to 32767, Set slot serial gives the slot the next time its entity is removed. 16384 "
			        "is the one that causes EHM.",
			        setting_type_t::integer, 16384.0, 0.0, 32767.0 ),
			    choice(
			        "recorded_partner_robot", "Practice", "You play",
			        "Your robot with a recorded partner; the partner plays the other one. Changing it while a partner "
			        "is on starts this coop chamber again as the other robot.",
			        "orange", robots, std::size( robots ) ),

			    // the recorded partner's timing row, from the feature itself.
			    recorded_partner::timing_setting_info( ),

			    // the takeover's.
			    choice( "takeover_point", "Practice", "Take over at",
			            "Where in the run you get the controls. With Your point, the run plays from its start until "
			            "you press the Take over key.",
			            "own", points, std::size( points ) ),
			    number( "takeover_lead_in", "Practice", "Lead-in",
			            "How many seconds of the run you see before the point.", setting_type_t::decimal, 2.0, 0.5,
			            5.0 ),

			    // the triggers' rows.
			    toggle(
			        "trigger_view_every_trigger", "client", "Triggers", "Show every map trigger",
			        "Show triggers also draws every other trigger of the map, in grey, not only the ones your splits "
			        "are tied to (Practice mode).",
			        false ),
			    toggle( "triggers_base_updates", "client", "Triggers", "Update the community trigger sets",
			            "Once a day, download newer split triggers from p2sr/portal2-mtriggers; your own sets in "
			            "triggers/user are never changed.",
			            true ),
			};

			// in this order.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		// the Crosshair section as crosshair.cpp adds it.
		void add_crosshair_settings( Config& config ) {
			const setting_info_t samples[]{
			    // the style and its measures.
			    choice(
			        "crosshair_style", "Crosshair", "Crosshair style",
			        "Four arms round a gap, with or without a centre dot; the same without the top arm; a dot; or a "
			        "PNG picture from the crosshairs folder (Open folder shows it).",
			        "classic", styles, std::size( styles ) ),
			    number( "crosshair_size", "Crosshair", "Arm length",
			            "How long each arm of the crosshair is, in pixels; fractions such as 2.5 are drawn smoothly.",
			            setting_type_t::decimal, 6.0, 0.0, 64.0 ),
			    number( "crosshair_gap", "Crosshair", "Gap", "How far the arms keep from the centre, in pixels.",
			            setting_type_t::decimal, 3.0, 0.0, 64.0 ),
			    number( "crosshair_line_thickness", "Crosshair", "Thickness",
			            "How thick the arms and the dot are, in pixels.", setting_type_t::decimal, 2.0, 0.5, 16.0 ),
			    number(
			        "crosshair_outline", "Crosshair", "Outline",
			        "A black border round the crosshair this many pixels wide, so it shows on any wall; 0 for none. A "
			        "picture gets it too.",
			        setting_type_t::decimal, 1.0, 0.0, 4.0 ),

			    // how the sizes scale and draw.
			    toggle(
			        "crosshair_resolution_scale", "client", "Crosshair", "Scale with resolution",
			        "Off: every size here is exact screen pixels. On: every size is in 1080p pixels, scaled with the "
			        "window's height, so it looks the same at any resolution.",
			        false ),
			    choice(
			        "crosshair_scaling", "Crosshair", "Scaling",
			        "Smooth draws fractions of a pixel with soft edges and scales pictures smoothly. Point keeps every "
			        "edge on a whole pixel and scales pictures pixel by pixel.",
			        "smooth", scalings, std::size( scalings ) ),

			    // the colours.
			    text( "crosshair_colour", "Crosshair", "Colour",
			          "The crosshair's colour as #RRGGBB, or #RRGGBBAA with its opacity: #00FF0080 is half-seen green. "
			          "It "
			          "tints a picture; white keeps the picture's own colours.",
			          "#00FF00" ),
			    text( "quickhud_blue", "Crosshair", "Blue portal colour",
			          "The blue portal's side of the indicator, as #RRGGBB or #RRGGBBAA.", "#40A0FF" ),
			    text( "quickhud_orange", "Crosshair", "Orange portal colour",
			          "The orange portal's side of the indicator, as #RRGGBB or #RRGGBBAA.", "#FFA020" ),

			    // the portal indicator.
			    choice(
			        "quickhud_style", "Crosshair", "Portal indicator style",
			        "Brackets like the game's, bars or squares, filled while the portal is placed; a picture set from "
			        "the crosshairs folder; or Hidden, which hides the game's too.",
			        "brackets", indicators, std::size( indicators ) ),
			};

			// in this order.
			for( const setting_info_t& sample : samples )
				config.add( sample );
		}

		// Demos, Leaderboards, Menu, Console, Import, Updates and the HUD.
		void add_client_settings( Config& config ) {
			const setting_info_t samples[]{
			    // demos.
			    number(
			        "demos_keep", "Demos", "Demos to keep",
			        "How many demos that aren't personal bests are kept; a full game or chapter run's demos count as "
			        "one. 0 keeps them all.",
			        setting_type_t::integer, 100.0, 0.0, 100000.0 ),
			    choice(
			        "demo_commands_block", "Demos", "Block demo commands",
			        "Stops commands a demo carries from changing your setup as it plays: the ones on the list, or all. "
			        "Its input commands, and the ones coop timing needs, still run.",
			        "all", blocks, std::size( blocks ) ),
			    text(
			        "demo_commands_blocked", "Demos", "Blocked demo commands",
			        "Command names, or the start of names (m_ is every mouse setting), separated by commas. Used when "
			        "Block demo commands is set to the list.",
			        "m_,sensitivity,fov" ),

			    // leaderboards.
			    toggle( "leaderboard_old_fallback", "client", "Leaderboards", "Use the old boards when offline",
			            "When the boards can't be reached, read single player times and demos from board.portal2.sr "
			            "instead.",
			            true ),
			    number( "leaderboard_demo_cache_mb", "Leaderboards", "Demo cache size (MB)",
			            "How much disk downloaded board demos may use; the least recently watched go first.",
			            setting_type_t::integer, 1024.0, 32.0, 65536.0 ),

			    // the menu.
			    toggle( "menu_cycle_pictures", "client", "Menu", "Cycle chamber pictures",
			            "The main menu's background drifts slowly through the chamber pictures; off keeps one still "
			            "picture.",
			            true ),

			    // the console's rows.
			    // the core adds it before the Console feature adds its rows.
			    console::details_setting_info( ),
			    number( "console_height", "Console", "Console height",
			            "How far down the screen the console reaches, in percent; the game stays in view below it.",
			            setting_type_t::integer, 40.0, 20.0, 90.0 ),
			    number( "console_notify_lines", "Console", "Lines at the top left",
			            "How many recent console lines show at the top left of the screen; 0 shows none.",
			            setting_type_t::integer, 0.0, 0.0, 32.0 ),
			    number( "console_notify_time", "Console", "Seconds at the top left",
			            "How long a console line stays at the top left of the screen, in seconds.",
			            setting_type_t::integer, 8.0, 1.0, 60.0 ),

			    // the imports' rows (core/client/client_import.cpp): the SAR setup's, then LiveSplit's.
			    // the imports' rows (core/client/client_import.cpp): the SAR setup's, then LiveSplit's.
			    toggle( "tool_sar_import", "client", "Import", "Import SAR setup",
			            "Bring over your binds, settings, split triggers and per-map settings from SAR or srconfigs.",
			            false ),
			    toggle(
			        "livesplit_import", "client", "Import", "Import LiveSplit splits",
			        "Bring over your PB, golds and every attempt with its resets from LiveSplit's splits files (.lss).",
			        false ),

			    // updates.
			    toggle( "update_check", "client", "Updates", "Check for updates",
			            "At every start, ask whether a newer P2SR Client is out and say so.", true ),
			    toggle(
			        "update_prereleases", "client", "Updates", "Include pre-releases",
			        "Test versions that come out before a full release count as updates too. Turn it off to wait for "
			        "full releases.",
			        true ),
			    toggle(
			        "update_install", "client", "Updates", "Install updates automatically",
			        "Download a newer version in the background and install it the next time you start the game. When "
			        "it is off, you're only told a new version is out.",
			        true ),

			    // a HUD element's settings.
			    // a HUD element's settings as HudRegistry adds them: its placement
			    // belongs to the HUD layout editor, so no row lists them.
			    toggle( "hud_timer_visible", "client", "HUD", "Timer", "Shows this element over gameplay.", true ),
			    number( "hud_timer_x", "HUD", "Timer position (across)", "Placed in the HUD layout editor.",
			            setting_type_t::decimal, 0.02, -1.0, 1.0 ),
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

			// a map's route row, as add_route_rows makes it (Crazy Box has three routes).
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
		// binds on the Controls page, so only a mod's key is here.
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
		bool sample_tools[ 5 ]{ true, false, false, false, false };

		bool tool_on( void* context ) {
			return *static_cast< bool* >( context );
		}

		void switch_tool( void* context, std::int32_t ) {
			*static_cast< bool* >( context ) = !*static_cast< bool* >( context );
		}

		// the buttons' tools act in the game only.
		void do_nothing( void*, std::int32_t ) {
		}

		bool press_nothing( void* ) {
			return true;
		}

		void apply_nothing( void*, feature_t, int, bool ) {
		}

		bool feature_available( void*, feature_t which ) {
			return sample_all_available || ( which != feature_t::auto_demos && which != feature_t::shadow_depth_fps );
		}

		const char* feature_reason( void*, feature_t which ) {
			return which == feature_t::auto_demos ? "the demo recorder's hook wasn't found on this build"
			                                      : "optional shadow-depth reuse unavailable";
		}

		const char* feature_need( void*, feature_t which ) {
			return sample_no_savestates && which == feature_t::savestates
			           ? "Needs instant savestates: restart with them from the button on this heading"
			           : nullptr;
		}

		bool allowed_in_run( void*, feature_t which ) {
			return which == feature_t::funnel_into_portals && sample_challenge_mode;
		}

		const char* locked_reason( void*, const char* setting ) {
			return !sample_challenge_mode && std::strcmp( setting, recorded_partner::row_setting ) == 0
			           ? recorded_partner::needs_challenge_mode
			           : nullptr;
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
			                         "How fast you move forward, back and sideways while the Slow walk key is held; "
			                         "175 is the game's normal speed.",
			                         setting_type_t::integer, game_options::slow_walk_default, 0.0,
			                         game_options::slow_walk_normal, nullptr },
			         setting_info_t{ game_options::CvarRows::fullbright_setting, "client",
			                         game_options::CvarRows::fullbright_section, "Fullbright",
			                         "Lights every surface a little, so dark rooms are easier to see.",
			                         setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
			         setting_info_t{ game_options::CvarRows::brightness_setting, "client",
			                         game_options::CvarRows::fullbright_section, "Fullbright brightness",
			                         "How much light Fullbright adds to every surface.", setting_type_t::decimal,
			                         game_options::fullbright_default, 0.0, 1.0, nullptr },
			     } )
				config.add( row );
		}
	}

	void set_sample_practice( bool practice ) {
		sample_practice = practice;
	}

	void add_sample_tool_rows( settings::SettingsScreen& screen, bool no_savestates ) {
		const char* const names[ 5 ]{ "tool_noclip", "tool_timescale", "tool_segment_loop", "tool_recorded_partner",
		                              "tool_loop_bookmarks" };

		for( std::size_t index = 0; index < 5; ++index ) {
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

		// a start without instant savestates: their heading's restart brings them.
		if( no_savestates )
			screen.set_heading_button( settings::savestate_section, "Restart with instant savestates", &press_nothing,
			                           nullptr );

		// the other headings and rows with buttons.
		screen.set_heading_button( settings::segment_section, "Restart segment", &press_nothing, nullptr );
		screen.set_heading_button( settings::takeover_section, "Start", &press_nothing, nullptr );
		screen.set_row_tool( { "bookmark_slot",
		                       nullptr,
		                       &do_nothing,
		                       nullptr,
		                       { "save", "export" },
		                       { "Save bookmark", "Load bookmark" } } );
		screen.set_row_tool( { "ehm_serial", nullptr, &do_nothing, nullptr, { "check" }, { "Set slot serial" } } );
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
