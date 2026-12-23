#include "feature_settings.h"

#include "find_or_add.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "settings_layout.h"
#include "settings_model.h"
#include "text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::settings {
	namespace {
		// a row's section and label in the settings list: each switch leads
		// the section of the settings it belongs to (the client adds these
		// before the features add theirs). every row a player switches has
		// one; the rest are left out (FeatureSettings::listed), and so are
		// fixes and menu takeovers that only correct the game, with nothing
		// to lose by having them on: they stay on, and p2sr_status
		// lists them (fix_viewmodel and send_heavy_entities
		// among them). keep_steam_logon and frametime_uncap have rows all
		// the same, as the speedrun moderators asked. modpacks too:
		// the Modpacks page switches each modpack, so the row has nothing to
		// add. nor do the tools that do nothing until the player uses them:
		// savestates, bookmarks, noclip, timescale, segment loops,
		// custom EHM, the trigger editor and the recorded partner start from
		// a bind or a button, so a switch adds nothing. they stay at their
		// default, Run mode keeps the practice ones off, and their bind or
		// button says why. a row's description is the player's; without one it is
		// the feature table's help as a sentence, which reads well enough
		// for the rows that don't name engine internals.
		struct row_label_t {
			feature_t   m_feature;
			const char* m_section;
			const char* m_label;
			const char* m_description{ };
		};

		constexpr row_label_t row_labels[]{
		    { feature_t::cm_timer, "Timer", "Challenge mode timer" },
		    { feature_t::stock_cm_timer, "Timer", "Game's challenge mode timer" },
		    { feature_t::auto_restart, "Challenge mode", "Restart behind PB pace" },
		    { feature_t::pb_ghost, "Challenge mode", "Ghost" },
		    { feature_t::coop_link, "Challenge mode", "Coop link" },
		    { feature_t::autosplitter, "Fullgame", "Fullgame autosplitter" },
		    { feature_t::load_removal, "Fullgame", "Load removal" },
		    { feature_t::ss_fullscreen_active, "Fullgame", "Solo Co-op: only your robot's view" },
		    { feature_t::triggers, "Triggers", "Split triggers",
		      "Split challenge mode chambers at custom points, from the trigger sets on the Triggers page." },
		    { feature_t::trigger_view, "Triggers", "Show triggers" },
		    { feature_t::hud, "HUD", "HUD" },
		    { feature_t::custom_crosshair, "Crosshair", "Custom crosshair",
		      "Draw your own crosshair in place of the game's dots, as the rows below set it." },
		    { feature_t::custom_quickhud, "Crosshair", "Custom portal indicator",
		      "Draw your own portal indicator in place of the game's brackets: a side for each portal, filled while it "
		      "is placed, as the rows below set it." },
		    { feature_t::crosshair_pixels, "Crosshair", "Crosshair size",
		      "How many pixels across the game's crosshair and a crosshair picture are drawn; 21 is the game's stock "
		      "size. 0 leaves the game's crosshair as it is." },
		    { feature_t::funnel_into_portals, "Movement", "Funnel into portals",
		      "Eases you into a portal you walk toward, as the game does. Practice mode and challenge mode runs can "
		      "switch it off; a fullgame run keeps it on." },
		    { feature_t::dialogue_mute, "Volume", "Mute dialogue",
		      "Silences GLaDOS, Wheatley, the announcer, Cave Johnson, the cores and the potato, and keeps other "
		      "sounds from ducking under them. Their lines still play on in silence: switching it off mid-line brings "
		      "back the rest of the line." },
		    { feature_t::no_weapon_sway, "Portal gun", "No weapon sway" },
		    { feature_t::no_viewmodel_shadow, "Portal gun", "No shadows on the portal gun" },
		    { feature_t::viewsnaps, "Viewsnaps", "Viewsnaps",
		      "Arms a map's viewsnaps with the Arm next snap key: one count up and one right lands the view on the "
		      "shot. Reset mouse puts your sensitivity back." },
		    { feature_t::auto_demos, "Demos", "Auto demos" },
		    { feature_t::leaderboards, "Leaderboards", "Leaderboards" },
		    { feature_t::prevent_ehm, "Fixes", "Prevent EHM",
		      "Makes entity handle misinterpretation (EHM) impossible, so it can't happen by accident." },
		    { feature_t::no_focus_sleep, "Fixes", "Don't sleep when unfocused",
		      "Keeps the game at full speed while another window has the focus, instead of slowing it down to save "
		      "power." },
		    { feature_t::keep_steam_logon, "Fixes", "Keep partners when Steam logon fails",
		      "Keeps a coop partner connected when Steam fails to confirm their logon or answers too late, instead of "
		      "dropping them with No Steam logon." },
		    { feature_t::frametime_uncap, "Fixes", "Real frame time above 1000 fps",
		      "Above 1000 fps, counts each frame as the time that really passed, so game time and physics don't run "
		      "ahead of real time." },
		    { feature_t::no_minor_angle_decay, "Fixes", "No minor angle decay",
		      "Keeps the view from slowly drifting off the pitch limit while you look straight up or down, as SAR's "
		      "minor angle decay patch does." },
		    { feature_t::no_small_angle_decay, "Fixes", "No small angle decay",
		      "Keeps the view from drifting while the mouse is still, as SAR's small angle decay patch does." },

		    { feature_t::frame_limiter, "Frame rate & latency", "Steadier frame limiter",
		      "Runs the game at your frame cap, timing each frame from when the last one was due, and waits on a "
		      "precise timer instead of keeping a CPU core busy. No extra frames run to catch up." },
		    { feature_t::low_latency, "Frame rate & latency", "Low latency",
		      "Starts each frame just in time when it would wait for the graphics card or display (no cap, or vsync), "
		      "so input shows sooner. Game time is unchanged. Steps aside for Reflex or Anti-Lag 2." },
		    { feature_t::frame_queue_depth, "Frame rate & latency", "Render queue depth",
		      "How many frames the renderer may work behind the game. 1, the default, is the game's own; 2 can be "
		      "smoother." },
		    { feature_t::shadow_cache, "Rendering", "Shadow receiver cache",
		      "Skips redrawing light shadows on surfaces that haven't changed, for a higher frame rate in lit rooms." },
		    { feature_t::multicore, "Rendering", "Keep multicore rendering",
		      "Keeps multicore rendering on where the game would turn it off." },
		    { feature_t::flashlight_flush, "Rendering", "Faster flashlight flush",
		      "Speeds up drawing lit surfaces in rooms with many lights." },
		    { feature_t::occlusion_skip, "Rendering", "Skip empty occlusion pass",
		      "Skips a hidden-object check on maps that have nothing to hide behind." },
		    { feature_t::vgui_shadow_skip, "Rendering", "No shadows from in-world screens",
		      "Leaves in-world screens out of shadow drawing in the coop hub, the only map where it matters." },
		    { feature_t::shadow_depth_reuse, "Rendering", "Reuse shadow depth maps",
		      "Reuses shadow work the game already did this frame instead of doing it again." },
		    { feature_t::shadow_depth_fps, "Rendering", "Shadow depth refresh rate",
		      "Also reuses shadows across frames, refreshed this many times a second. Lower is faster; 0 turns it off. "
		      "Runs allow 0 or 30 and up." },
		    { feature_t::partner_view_fps, "Rendering", "Partner view rate",
		      "How often per second your coop partner's view (the picture-in-picture, or the other half in split "
		      "screen) is drawn. Lower is faster; 0 draws it every frame. Runs allow 0 or 30 and up." },
		    { feature_t::newer_dxvk, "Rendering", "Newer DXVK",
		      "Renders through DXVK 3.0.2, the tested build that comes with the client, instead of the game's older "
		      "one. Takes effect at the next start; the game's own file stays as it is." },
		    { feature_t::raw_mouse_thread, "Input", "Mouse on its own thread",
		      "Reads the mouse on a thread of its own, so a 4000 or 8000 Hz mouse no longer lowers the frame rate. "
		      "Aiming, clicks and the wheel stay the same, on the same frames." },
		    { feature_t::xinput_throttle, "Input", "Fewer controller probes",
		      "Looks for newly plugged-in controllers once a second instead of on every frame." },
		    { feature_t::load_screen_delays, "Loading", "Skip loading screen delays",
		      "Skips the loading screen's fade-in and minimum time, so map changes and restarts are quicker." },
		    { feature_t::load_uncap, "Loading", "Uncapped frame rate during loads",
		      "Lifts the frame cap while a level loads, so it loads quicker, and puts your cap back after." },
		    { feature_t::load_delay, "Coop", "Load delay",
		      "Waits this many milliseconds at the end of every coop load, as SAR's sar_load_delay does. Coop runners "
		      "use it to choose where Bridge Testing's ball cycle is when they start. 0: no wait." },
		};

		// switches that stand for several rows: fixes that do one
		// job, with nothing to choose between them, share a row on the
		// Performance page instead of each getting one. the group's row
		// leads its members' section and is on while any member is; the
		// members keep their own settings (p2sr_feature, the saved file)
		// but the list shows only the group's row (grouped).
		struct group_row_t {
			const char* m_setting;
			const char* m_label;
			const char* m_description;
			feature_t   m_members[ 6 ];
			std::size_t m_count;
		};

		constexpr group_row_t group_rows[]{
		    { "performance_rendering",
		      "Faster rendering",
		      "Skips shadow and lighting work that wouldn't change the picture and keeps multicore rendering on, for a "
		      "higher frame rate in lit rooms.",
		      { feature_t::shadow_cache, feature_t::multicore, feature_t::flashlight_flush, feature_t::occlusion_skip,
		        feature_t::vgui_shadow_skip, feature_t::shadow_depth_reuse },
		      6 },
		    { "performance_loading",
		      "Faster loads",
		      "Skips the loading screen's fade-in and minimum time and lifts the frame cap while a level loads, so map "
		      "changes and restarts are quicker. Your cap comes back after.",
		      { feature_t::load_screen_delays, feature_t::load_uncap },
		      2 },
		};
		static_assert( std::size( group_rows ) <= FeatureSettings::max_groups, "raise max_groups" );

		const group_row_t* group_of( feature_t which ) noexcept {
			for( const group_row_t& group : group_rows ) {
				for( std::size_t member = 0; member < group.m_count; ++member ) {
					if( group.m_members[ member ] == which )
						return &group;
				}
			}

			return nullptr;
		}

		const row_label_t* row_of( feature_t which ) noexcept {
			for( const row_label_t& row : row_labels ) {
				if( row.m_feature == which )
					return &row;
			}

			return nullptr;
		}

		// a row's tag: its first exception as "CM: 60", and how many more
		// (" Â· +2").
		std::string places_tag( const std::vector< exception_t >& exceptions, const setting_info_t& info ) {
			std::string tag = place_label( exceptions.front( ).m_place, true ) + ": " +
			                  SettingsModel::value_text( info, exceptions.front( ).m_value );
			if( exceptions.size( ) > 1 )
				tag += " \xC2\xB7 +" + std::to_string( exceptions.size( ) - 1 );

			return tag;
		}

		bool performance_row( feature_t which ) noexcept {
			return feature_info( which ).m_group == feature_group_t::performance;
		}

		// a row that can have exceptions by place, and be held by a bind
		// when it is on/off: every listed row but those read at the start only,
		// and the load delay, a coop session's own value that nothing keeps.
		bool conditional_row( feature_t which ) noexcept {
			return !start_only( which ) && which != feature_t::load_delay;
		}

		// rows that say how much is kept on disk: a stand-in value, lower than
		// the player's, would delete demos.
		bool keeps_files( const char* setting ) noexcept {
			return std::strcmp( setting, "demos_keep" ) == 0 ||
			       std::strcmp( setting, "leaderboard_demo_cache_mb" ) == 0;
		}

		// a row that only acts while another is on: its setting, the row it
		// follows and what the first says while the second is off.
		struct dependent_t {
			const char* m_setting;
			const char* m_parent;
			const char* m_note;
		};

		constexpr dependent_t dependents[]{
		    { game_options::CvarRows::brightness_setting, game_options::CvarRows::fullbright_setting,
		      "Turn Fullbright on to set its brightness" },
		};

		// the funnel row in a fullgame run, which keeps the game's.
		constexpr const char funnel_note[]{
		    "A fullgame run keeps the funnel on. Challenge mode runs and Practice mode can switch it off." };

		constexpr const char pending_note[]{ "Not approved for runs yet: while it's on, the run badge says so" };

		// the settings that belong to a feature without being its on/off
		// row: its tool row (session_rows.h) and its tuning. A
		// practice_only feature's are locked in Run mode, as its row is.
		struct owned_setting_t {
			const char* m_setting;
			feature_t   m_feature;
		};

		constexpr owned_setting_t owned_settings[]{
		    { "tool_noclip", feature_t::noclip },
		    { "tool_timescale", feature_t::timescale },
		    { "practice_timescale", feature_t::timescale },
		    { "savestate_slot", feature_t::savestates },
		    { "bookmark_slot", feature_t::teleports },
		    { "guest_bookmarks", feature_t::teleports },
		    { "tool_segment_loop", feature_t::segment_loops },
		    { "tool_loop_bookmarks", feature_t::segment_loops },
		    { "split_loop_start", feature_t::segment_loops },
		    { "split_loop_end", feature_t::segment_loops },
		    { "ehm_slot", feature_t::custom_ehm },
		    { "ehm_serial", feature_t::custom_ehm },
		    { "trigger_view_every_trigger", feature_t::trigger_view },
		    { "tool_recorded_partner", feature_t::recorded_partner },
		    { "recorded_partner_robot", feature_t::recorded_partner },
		    { "recorded_partner_timing", feature_t::recorded_partner },
		};

		// once under a Settings section with practice-only rows, in Run mode.
		constexpr const char practice_note[]{
		    "These work in Practice mode. In Run mode they keep their values and can't be changed." };

		// what the config keeps a pointer to for as long as it lives: the
		// setting names ("feature_<row>") and the descriptions (the row's own,
		// or its help as a sentence). static, so they outlive any Config.
		char setting_names[ feature_count ][ 48 ]{ };
		char descriptions[ feature_count ][ 256 ]{ };

		void fill_texts( std::size_t index, const char* description ) noexcept {
			std::snprintf( setting_names[ index ], sizeof( setting_names[ index ] ), "feature_%s",
			               feature_table[ index ].m_name );
			if( description ) {
				copy_text( descriptions[ index ], description );
				return;
			}

			std::snprintf( descriptions[ index ], sizeof( descriptions[ index ] ), "%s.",
			               feature_table[ index ].m_help );
			descriptions[ index ][ 0 ] =
			    static_cast< char >( std::toupper( static_cast< unsigned char >( descriptions[ index ][ 0 ] ) ) );
		}

		// a reason's length without a closing "unavailable" ("optional
		// shadow-depth reuse unavailable"): the note says it once, in front.
		std::size_t without_unavailable( const char* reason ) noexcept {
			constexpr const char  word[]{ " unavailable" };
			constexpr std::size_t length = sizeof( word ) - 1;
			const std::size_t     size   = std::strlen( reason );

			return size > length && std::strcmp( reason + size - length, word ) == 0 ? size - length : size;
		}

		// "name: text", "name unavailable: text" or "name text": the text
		// after the name.
		const char* after_prefix( const char* line, const char* name ) noexcept {
			const std::size_t length = std::strlen( name );
			if( std::strncmp( line, name, length ) != 0 || ( line[ length ] != ':' && line[ length ] != ' ' ) )
				return nullptr;

			constexpr const char unavailable[]{ " unavailable:" };
			const char*          rest = line + length;
			if( std::strncmp( rest, unavailable, sizeof( unavailable ) - 1 ) == 0 )
				rest += sizeof( unavailable ) - 1;

			while( *rest == ':' || *rest == ' ' )
				++rest;

			return rest;
		}
	}

	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count )
			return nullptr;

		for( const std::string& error : errors ) {
			if( const char* rest = after_prefix( error.c_str( ), feature_table[ index ].m_name ) )
				return rest;
		}

		// a whole group that didn't install says so once.
		if( feature_table[ index ].m_group == feature_group_t::performance ) {
			for( const std::string& error : errors ) {
				if( const char* rest = after_prefix( error.c_str( ), "performance fixes" ) )
					return rest;
			}
		}

		return nullptr;
	}

	int effective_value( feature_t which, int value, const exception_t* place, hold_t hold ) noexcept {
		const auto index = static_cast< std::size_t >( which );
		if( index >= feature_count )
			return value;

		const feature_info_t& row = feature_table[ index ];
		if( hold == hold_t::on )
			return row.m_maximum;
		if( hold == hold_t::off )
			return 0;
		if( place )
			return static_cast< int >( std::lround( place->m_value ) );

		return value;
	}

	void FeatureSettings::use_session( SessionRows* session ) noexcept {
		m_session = session;
		if( m_session )
			m_session->set_arbiter(
			    []( void* context, setting_id_t setting ) {
				    static_cast< FeatureSettings* >( context )->apply_session( setting );
			    },
			    this );
	}

	// a session row's value changed: a plain row's stand-in is worked out with
	// its hold and its exceptions, a feature's row is read as it is.
	void FeatureSettings::apply_session( setting_id_t setting ) {
		if( m_installed && plain_row( setting ) )
			apply_plain( setting );
		else
			m_session->restore( setting );
	}

	FeatureSettings::~FeatureSettings( ) {
		remove( );
	}

	bool FeatureSettings::listed( feature_t which ) noexcept {
		return row_of( which ) != nullptr;
	}

	bool FeatureSettings::grouped( const char* setting ) noexcept {
		constexpr const char prefix[]{ "feature_" };
		if( !setting || std::strncmp( setting, prefix, sizeof( prefix ) - 1 ) != 0 )
			return false;

		for( const group_row_t& group : group_rows ) {
			for( std::size_t member = 0; member < group.m_count; ++member ) {
				if( std::strcmp( setting + sizeof( prefix ) - 1, feature_info( group.m_members[ member ] ).m_name ) ==
				    0 )
					return true;
			}
		}

		return false;
	}

	bool FeatureSettings::held_row( const char* setting ) noexcept {
		return setting && std::strcmp( setting, game_options::CvarRows::slow_walk_setting ) == 0;
	}

	bool FeatureSettings::kept_option( const char* setting ) noexcept {
		for( const game_options::kept_option_t& option : game_options::kept_options ) {
			if( setting && std::strcmp( setting, option.m_option->m_setting ) == 0 )
				return true;
		}

		return false;
	}

	std::size_t FeatureSettings::group_index( setting_id_t setting ) const noexcept {
		for( std::size_t slot = 0; setting != invalid_setting && slot < std::size( group_rows ); ++slot ) {
			if( m_groups[ slot ] == setting )
				return slot;
		}

		return max_groups;
	}

	bool FeatureSettings::install( Config& config, const sources_t& sources ) {
		if( m_installed )
			return true;

		m_config  = &config;
		m_sources = sources;
		config.set_file_order( &file_place, nullptr );
		m_ids.fill( invalid_setting );
		m_holds.fill( hold_t::none );
		m_plain_holds.clear( );
		m_performance = invalid_setting;
		m_groups.fill( invalid_setting );
		m_places.clear( );
		m_old_places     = invalid_setting;
		m_old_conditions = invalid_setting;
		bool ok          = true;

		for( const row_label_t& label : row_labels ) {
			const auto            index = static_cast< std::size_t >( label.m_feature );
			const feature_info_t& row   = feature_table[ index ];

			// the switch for every performance row leads their section.
			if( performance_row( label.m_feature ) && m_performance == invalid_setting &&
			    m_sources.m_set_performance ) {
				m_performance =
				    add_switch_row( performance_setting, label.m_section, "All performance fixes",
				                    "Switches every performance fix on this page off, or back on, at once. Newer "
				                    "DXVK and the rows under Fixes keep their own switches." );
				ok = ok && m_performance != invalid_setting;
			}

			// a group's row leads its members, in their section.
			if( const group_row_t* group = group_of( label.m_feature );
			    group && group->m_members[ 0 ] == label.m_feature ) {
				const setting_id_t setting = add_switch_row( group->m_setting, label.m_section, group->m_label,
				                                             group->m_description );
				m_groups[ static_cast< std::size_t >( group - group_rows ) ] = setting;
				ok                                                           = ok && setting != invalid_setting;
			}

			fill_texts( index, label.m_description );
			const bool     toggle = row.m_maximum <= 1;
			setting_info_t info{ setting_names[ index ],
			                     "client",
			                     label.m_section,
			                     label.m_label,
			                     descriptions[ index ],
			                     toggle ? setting_type_t::toggle : setting_type_t::integer,
			                     static_cast< double >( row.m_default ),
			                     static_cast< double >( row_minimum( label.m_feature ) ),
			                     toggle ? 0.0 : static_cast< double >( row.m_maximum ),
			                     nullptr };

			// a client started again finds its settings still there.
			m_ids[ index ] = find_or_add( config, info );
			if( m_ids[ index ] == invalid_setting ) {
				ok = false;
				continue;
			}

			read_places( m_ids[ index ] );

			// the saved value, which the config applied as the setting was
			// added, or its exception's where the player is.
			// a session row starts at its default, whatever an older file saved.
			if( m_session )
				m_session->start( );

			apply( index, true );
		}

		// the other rows' exceptions, then an older file's left to move.
		for( setting_id_t setting = 0; setting < config.count( ); ++setting )
			read_places( setting );

		// always registered: what a mod that isn't loaded had there waits,
		// across starts, until the mod is back. empty, they're in no file.
		m_old_places     = add_old_values( places_setting, "By place" );
		m_old_conditions = add_old_values( conditions_setting, "Only in" );

		ok          = config.add_listener( &on_change, this ) && ok;
		m_installed = true;
		follow_performance( );
		follow_groups( );
		migrate_places( );

		return ok;
	}

	// a switch over several rows: on by default.
	setting_id_t FeatureSettings::add_switch_row( const char* name, const char* section, const char* label,
	                                              const char* description ) {
		return find_or_add( *m_config, { name, "client", section, label, description, setting_type_t::toggle, 1.0, 0.0,
		                                 0.0, nullptr } );
	}

	// an older file's text setting.
	setting_id_t FeatureSettings::add_old_values( const char* name, const char* label ) {
		setting_info_t info{
		    name, "client", "Settings", label,  "Moved into each row's values by place.", setting_type_t::text,
		    0.0,  0.0,      0.0,        nullptr };
		info.m_store = setting_store_t::state;

		return find_or_add( *m_config, info );
	}

	void FeatureSettings::remove( ) {
		if( !m_installed )
			return;

		m_config->remove_listener( &on_change, this );
		m_config->set_file_order( nullptr, nullptr );
		if( m_session )
			m_session->set_arbiter( nullptr, nullptr );

		m_installed = false;
	}

	feature_t FeatureSettings::feature_of( setting_id_t setting ) const noexcept {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( m_ids[ index ] == setting && setting != invalid_setting )
				return static_cast< feature_t >( index );
		}

		return feature_t::count;
	}

	int FeatureSettings::value( std::size_t index ) const noexcept {
		return feature_table[ index ].m_maximum <= 1 ? ( m_config->toggle( m_ids[ index ] ) ? 1 : 0 )
		                                             : m_config->integer( m_ids[ index ] );
	}

	int FeatureSettings::effective( std::size_t index ) const noexcept {
		return effective_value( static_cast< feature_t >( index ), value( index ), holding_of( setting_names[ index ] ),
		                        m_holds[ index ] );
	}

	void FeatureSettings::apply( std::size_t index, bool chosen ) {
		m_applied[ index ] = effective( index );
		if( m_sources.m_apply )
			m_sources.m_apply( m_sources.m_context, static_cast< feature_t >( index ), m_applied[ index ], chosen );
	}

	void FeatureSettings::reapply( std::size_t index ) {
		if( m_ids[ index ] != invalid_setting && effective( index ) != m_applied[ index ] )
			apply( index, false );
	}

	void FeatureSettings::read_places( setting_id_t setting ) {
		const setting_info_t* info = m_config->info( setting );
		if( !info )
			return;

		// a row that can't have them drops any an older file kept.
		const feature_t which = feature_of( setting );
		if( which != feature_t::count && !conditional_row( which ) ) {
			m_config->set_variants( setting, nullptr, 0 );
			return;
		}

		std::vector< exception_t > exceptions;
		setting_variant_t          variant{ };

		for( std::size_t index = 0; info->m_type != setting_type_t::text && info->m_type != setting_type_t::choice &&
		                            m_config->variant( setting, index, variant );
		     ++index ) {
			exception_t exception{ parse_place( variant.m_place ), variant.m_value };
			if( !exception.m_place.empty( ) && exceptions.size( ) < max_exceptions )
				exceptions.push_back( std::move( exception ) );
		}

		if( !exceptions.empty( ) || find_places( m_places, info->m_name ) )
			m_places = with_places( m_places, info->m_name, exceptions );
	}

	void FeatureSettings::migrate_places( ) {
		// each row there is now leaves the old texts; a mod's that isn't
		// loaded waits. a row that has exceptions already keeps them.
		bool changed{ };
		if( m_old_places != invalid_setting && m_config->text( m_old_places )[ 0 ] ) {
			std::vector< row_places_t > left;
			for( const row_places_t& row : parse_places( m_config->text( m_old_places ) ) ) {
				const setting_id_t setting = m_config->find( row.m_setting.c_str( ) );
				if( setting == invalid_setting )
					left.push_back( row );
				else if( places( setting ).empty( ) )
					set_places( setting, row.m_exceptions );
			}

			changed = m_config->set_text( m_old_places, places_text( left ).c_str( ) );
		}

		std::string left = m_old_conditions != invalid_setting ? m_config->text( m_old_conditions ) : "";
		for( setting_id_t setting = 0; !left.empty( ) && setting < m_config->count( ); ++setting ) {
			const setting_info_t* info      = m_config->info( setting );
			const condition_t     condition = info ? find_condition( left.c_str( ), info->m_name ) : only_in::anywhere;
			if( condition == only_in::anywhere || !placeable( setting ) )
				continue;

			add_only_in( setting, condition );
			left    = with_condition( left.c_str( ), info->m_name, only_in::anywhere );
			changed = true;
		}

		if( !changed )
			return;

		if( m_old_conditions != invalid_setting )
			m_config->set_text( m_old_conditions, left.c_str( ) );
	}

	bool FeatureSettings::plain_row( setting_id_t setting ) const {
		const setting_info_t* info = m_config->info( setting );
		if( !info || setting == m_performance || group_index( setting ) != max_groups ||
		    feature_of( setting ) != feature_t::count ||
		    ( !SettingsModel::listed( *info ) && !held_row( info->m_name ) && !kept_option( info->m_name ) ) ||
		    keeps_files( info->m_name ) )
			return false;

		return info->m_type == setting_type_t::toggle || info->m_type == setting_type_t::integer ||
		       info->m_type == setting_type_t::decimal;
	}

	hold_t FeatureSettings::plain_hold( setting_id_t setting ) const noexcept {
		for( const plain_hold_t& held : m_plain_holds ) {
			if( held.m_setting == setting )
				return held.m_hold;
		}

		return hold_t::none;
	}

	bool FeatureSettings::gameplay_row( const char* setting ) noexcept {
		return setting && ( std::strcmp( setting, game_options::CvarRows::slow_walk_setting ) == 0 ||
		                    std::strcmp( setting, game_options::CvarRows::slow_speed_setting ) == 0 );
	}

	const here_t& FeatureSettings::here_of( const char* setting ) const noexcept {
		if( m_section_held && m_locked_section ) {
			const setting_info_t* info = m_config->info( m_config->find( setting ) );
			if( info && info->m_section && std::strcmp( info->m_section, m_locked_section ) == 0 )
				return m_section_here;
		}

		return gameplay_row( setting ) ? m_gameplay_here : m_here;
	}

	const exception_t* FeatureSettings::holding_of( const char* setting ) const {
		const row_places_t* row = find_places( m_places, setting );
		return row ? holding( row->m_exceptions, here_of( setting ) ) : nullptr;
	}

	void FeatureSettings::apply_plain( setting_id_t setting ) {
		if( !plain_row( setting ) )
			return;

		const setting_info_t& info = *m_config->info( setting );
		const hold_t          hold = plain_hold( setting );
		if( hold != hold_t::none )
			m_config->set_override( setting, hold == hold_t::on ? 1.0 : 0.0 );
		else if( const exception_t* place = holding_of( info.m_name ) )
			m_config->set_override( setting, place->m_value );
		else if( !m_session || !m_session->restore( setting ) )
			m_config->clear_override( setting );
	}

	void FeatureSettings::apply_plain_rows( ) {
		for( std::size_t index = 0; index < m_config->count( ); ++index )
			apply_plain( static_cast< setting_id_t >( index ) );
	}

	void FeatureSettings::rows_added( ) {
		if( m_session )
			m_session->start( );
		if( !m_installed )
			return;

		for( setting_id_t setting = 0; setting < m_config->count( ); ++setting )
			read_places( setting );

		apply_plain_rows( );
		migrate_places( );
	}

	std::vector< FeatureSettings::place_change_t > FeatureSettings::places_now( ) const {
		// the rows with exceptions only; m_places doesn't change while the
		// caller moves the place, so the pointers stay valid.
		std::vector< place_change_t > places;
		for( const row_places_t& row : m_places ) {
			const setting_id_t setting = m_config->find( row.m_setting.c_str( ) );
			if( placeable( setting ) )
				places.push_back( { setting, holding_here( setting ) } );
		}

		return places;
	}

	void FeatureSettings::changed_places( std::vector< place_change_t >& changes ) const {
		changes.erase( std::remove_if( changes.begin( ), changes.end( ),
		                               [ this ]( place_change_t& change ) { return !place_moved( change ); } ),
		               changes.end( ) );
	}

	// whether another exception holds for the row now, which the change then names.
	bool FeatureSettings::place_moved( place_change_t& change ) const {
		const exception_t* before = change.m_place;
		change.m_place            = holding_here( change.m_setting );

		return change.m_place != before;
	}

	void FeatureSettings::reapply_rows( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( m_ids[ index ] != invalid_setting )
				reapply( index );
		}

		apply_plain_rows( );
	}

	std::vector< FeatureSettings::place_change_t > FeatureSettings::set_context( condition_t possible, const char* map,
	                                                                             bool gameplay_free ) {
		std::vector< place_change_t > changes;
		if( !m_installed )
			return changes;

		const char* loaded = map ? map : "";
		const auto  same   = [ loaded, possible ]( const here_t& here ) {
            return here.m_possible == possible && here.m_map == loaded;
		};

		const bool gameplay = gameplay_free && !same( m_gameplay_here );
		if( same( m_here ) && !gameplay )
			return changes;

		changes = places_now( );
		m_here  = { possible, loaded };
		if( gameplay )
			m_gameplay_here = m_here;

		reapply_rows( );
		changed_places( changes );

		return changes;
	}

	void FeatureSettings::hold_section_places( ) {
		if( !m_installed || !m_locked_section || m_section_held )
			return;

		m_section_here = m_here;
		m_section_held = true;
	}

	std::vector< FeatureSettings::place_change_t > FeatureSettings::release_section_places( ) {
		std::vector< place_change_t > changes;
		if( !m_section_held )
			return changes;

		changes        = places_now( );
		m_section_held = false;
		reapply_rows( );
		changed_places( changes );

		return changes;
	}

	double FeatureSettings::acting( setting_id_t setting ) const {
		const setting_info_t* info = m_installed ? m_config->info( setting ) : nullptr;
		if( !info )
			return 0.0;

		const feature_t which = feature_of( setting );
		if( which != feature_t::count )
			return effective( static_cast< std::size_t >( which ) );

		switch( info->m_type ) {
		case setting_type_t::toggle:
			return m_config->toggle( setting ) ? 1.0 : 0.0;

		case setting_type_t::integer:
			return m_config->integer( setting );

		case setting_type_t::decimal:
			return m_config->decimal( setting );

		default:
			return 0.0;
		}
	}

	bool FeatureSettings::placeable( setting_id_t setting ) const {
		if( !m_installed || setting == invalid_setting )
			return false;

		const feature_t which = feature_of( setting );
		return which != feature_t::count ? conditional_row( which ) : plain_row( setting );
	}

	std::vector< exception_t > FeatureSettings::places( setting_id_t setting ) const {
		const setting_info_t* info = placeable( setting ) ? m_config->info( setting ) : nullptr;
		const row_places_t*   row  = info ? find_places( m_places, info->m_name ) : nullptr;

		return row ? row->m_exceptions : std::vector< exception_t >{ };
	}

	bool FeatureSettings::set_places( setting_id_t setting, const std::vector< exception_t >& exceptions ) {
		if( !placeable( setting ) || section_lock( setting ) || exceptions.size( ) > max_exceptions )
			return false;

		// each value as the row keeps it: in its range, whole for a whole
		// number, 0 or 1 for a switch.
		const setting_info_t&      info = *m_config->info( setting );
		std::vector< exception_t > kept;

		for( exception_t exception : exceptions ) {
			if( exception.m_place.empty( ) )
				continue;
			if( info.m_type == setting_type_t::toggle )
				exception.m_value = exception.m_value != 0.0 ? 1.0 : 0.0;
			else
				exception.m_value = std::clamp( exception.m_value, info.m_minimum, info.m_maximum );
			if( info.m_type == setting_type_t::integer )
				exception.m_value = std::round( exception.m_value );

			kept.push_back( std::move( exception ) );
		}

		// the setting's values by place, then what changed to the client.
		// the list is in place before the config tells its listeners (the
		// place editor reads it back); the own listener stays out.
		std::vector< std::string >       texts;
		std::vector< setting_variant_t > variants;

		for( const exception_t& exception : kept )
			texts.push_back( place_text( exception.m_place ) );

		for( std::size_t index = 0; index < kept.size( ); ++index )
			variants.push_back( { texts[ index ].c_str( ), kept[ index ].m_value, nullptr } );

		m_places          = with_places( m_places, info.m_name, kept );
		m_writing         = true;
		const bool stored = m_config->set_variants( setting, variants.data( ), variants.size( ) );
		m_writing         = false;

		if( !stored ) {
			read_places( setting );
			return false;
		}

		const feature_t which = feature_of( setting );
		if( which != feature_t::count )
			reapply( static_cast< std::size_t >( which ) );
		else
			apply_plain( setting );

		return true;
	}

	bool FeatureSettings::add_only_in( setting_id_t setting, condition_t condition ) {
		if( !placeable( setting ) )
			return false;

		// a value that is already the row's off adds nothing: the row is off
		// everywhere either way.
		const setting_info_t& info = *m_config->info( setting );
		const double          now  = m_config->saved( setting );
		const double          off  = info.m_type == setting_type_t::toggle ? 0.0 : info.m_default;
		condition &= only_in::every;

		if( condition == only_in::anywhere || now == off )
			return true;

		std::vector< exception_t > exceptions = places( setting );
		if( exceptions.size( ) >= max_exceptions )
			return false;

		exceptions.push_back( { { condition, {} }, now } );
		const bool stored = info.m_type == setting_type_t::toggle ? m_config->set_toggle( setting, false )
		                    : info.m_type == setting_type_t::integer
		                        ? m_config->set_integer( setting, static_cast< std::int32_t >( std::lround( off ) ) )
		                        : m_config->set_decimal( setting, static_cast< float >( off ) );

		return set_places( setting, exceptions ) && stored;
	}

	const exception_t* FeatureSettings::holding_here( setting_id_t setting ) const {
		const setting_info_t* info = placeable( setting ) ? m_config->info( setting ) : nullptr;
		return info ? holding_of( info->m_name ) : nullptr;
	}

	const char* FeatureSettings::section_lock( setting_id_t setting ) const noexcept {
		if( !m_installed || !m_locked_section || setting == invalid_setting )
			return nullptr;

		const setting_info_t* info = m_config->info( setting );
		return info && info->m_section && std::strcmp( info->m_section, m_locked_section ) == 0 ? m_locked_note
		                                                                                        : nullptr;
	}

	void FeatureSettings::heading_state( void* context, const char* section, char* note, std::size_t size ) {
		const auto& self = *static_cast< const FeatureSettings* >( context );
		if( self.m_locked_section && section && std::strcmp( section, self.m_locked_section ) == 0 ) {
			copy_text( note, size, self.m_locked_note );
			return;
		}

		// Run mode locks a Settings section's practice-only rows; the
		// Session settings panel says so once at its top instead.
		if( self.m_installed && self.run_mode( ) ) {
			const char*       sections[ max_practice_sections ]{ };
			const std::size_t count = self.practice_sections( sections, max_practice_sections );

			for( std::size_t index = 0; section && index < count; ++index ) {
				if( std::strcmp( sections[ index ], section ) == 0 )
					copy_text( note, size, practice_note );
			}
		}
	}

	bool place_item( const std::vector< exception_t >& exceptions, const setting_info_t& info, std::size_t index,
	                 char* label, std::size_t size ) {
		if( index >= exceptions.size( ) )
			return false;

		copy_text( label, size,
		           place_label( exceptions[ index ].m_place ) + ": " +
		               SettingsModel::value_text( info, exceptions[ index ].m_value ) );
		return true;
	}

	feature_t FeatureSettings::owner_of( const char* setting ) noexcept {
		for( const owned_setting_t& owned : owned_settings ) {
			if( setting && std::strcmp( owned.m_setting, setting ) == 0 )
				return owned.m_feature;
		}

		return feature_t::count;
	}

	bool FeatureSettings::run_mode( ) const {
		return !m_sources.m_mode || m_sources.m_mode( m_sources.m_context ) == run_mode_t::run;
	}

	bool FeatureSettings::practice_locked( setting_id_t setting ) const {
		const setting_info_t* info  = m_installed ? m_config->info( setting ) : nullptr;
		const feature_t       owner = info ? owner_of( info->m_name ) : feature_t::count;

		return owner != feature_t::count && feature_info( owner ).m_run_status == run_status_t::practice_only &&
		       run_mode( );
	}

	std::size_t FeatureSettings::practice_sections( const char** sections, std::size_t capacity ) const {
		std::size_t count{ };
		for( const owned_setting_t& owned : owned_settings ) {
			const setting_id_t    setting = m_installed ? m_config->find( owned.m_setting ) : invalid_setting;
			const setting_info_t* info    = setting != invalid_setting ? m_config->info( setting ) : nullptr;
			if( !info || feature_info( owned.m_feature ).m_run_status != run_status_t::practice_only )
				continue;
			if( panel_only( info->m_name ) )
				continue;

			const char* section = shown_section( *info );
			bool        listed  = false;

			for( std::size_t index = 0; index < count && !listed; ++index )
				listed = std::strcmp( sections[ index ], section ) == 0;

			if( !listed && count < capacity )
				sections[ count++ ] = section;
		}

		return count;
	}

	const char* FeatureSettings::section_lock( feature_t which ) const noexcept {
		const auto index = static_cast< std::size_t >( which );
		return index < feature_count ? section_lock( m_ids[ index ] ) : nullptr;
	}

	bool FeatureSettings::hold( setting_id_t setting, hold_t hold ) {
		if( !( offers( setting ) & row_offer::hold_binds ) || section_lock( setting ) )
			return false;

		const feature_t which = feature_of( setting );
		if( which == feature_t::count ) {
			m_plain_holds.erase(
			    std::remove_if( m_plain_holds.begin( ), m_plain_holds.end( ),
			                    [ & ]( const plain_hold_t& held ) { return held.m_setting == setting; } ),
			    m_plain_holds.end( ) );
			if( hold != hold_t::none )
				m_plain_holds.push_back( { setting, hold } );

			apply_plain( setting );
			return true;
		}

		const auto index = static_cast< std::size_t >( which );
		m_holds[ index ] = hold;
		reapply( index );

		return true;
	}

	void FeatureSettings::release_holds( ) {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			if( m_holds[ index ] == hold_t::none )
				continue;

			m_holds[ index ] = hold_t::none;
			reapply( index );
		}

		if( !m_plain_holds.empty( ) ) {
			m_plain_holds.clear( );
			apply_plain_rows( );
		}
	}

	std::uint32_t FeatureSettings::offers( setting_id_t setting ) const {
		if( !m_installed )
			return 0;

		const feature_t which = feature_of( setting );
		if( which != feature_t::count ) {
			if( !conditional_row( which ) )
				return 0;

			const bool toggle = feature_info( which ).m_maximum <= 1;
			return row_offer::places |
			       ( toggle ? row_offer::toggle_bind | row_offer::hold_binds : row_offer::value_bind );
		}

		// the switch for all performance rows has no value of its own to limit.
		if( ( setting == m_performance && setting != invalid_setting ) || group_index( setting ) != max_groups )
			return row_offer::toggle_bind;
		if( !plain_row( setting ) )
			return 0;

		const setting_type_t type   = m_config->info( setting )->m_type;
		const bool           number = type == setting_type_t::integer || type == setting_type_t::decimal;

		return row_offer::places | ( type == setting_type_t::toggle ? row_offer::toggle_bind | row_offer::hold_binds
		                             : number                       ? row_offer::value_bind
		                                                            : 0u );
	}

	std::uint32_t FeatureSettings::row_menu( void* context, setting_id_t setting, char* tag, std::size_t size ) {
		const auto&                      self       = *static_cast< const FeatureSettings* >( context );
		const std::vector< exception_t > exceptions = self.places( setting );
		copy_text( tag, size,
		           exceptions.empty( ) ? std::string{ } : places_tag( exceptions, *self.m_config->info( setting ) ) );

		return self.offers( setting );
	}

	bool FeatureSettings::follow_performance( ) {
		if( m_performance == invalid_setting )
			return false;

		bool on{ };
		for( std::size_t index = 0; index < feature_count; ++index )
			on = on || ( performance_row( static_cast< feature_t >( index ) ) && m_ids[ index ] != invalid_setting &&
			             value( index ) > row_minimum( static_cast< feature_t >( index ) ) );

		m_writing          = true;
		const bool written = m_config->toggle( m_performance ) != on && m_config->set_toggle( m_performance, on );
		m_writing          = false;

		return written;
	}

	bool FeatureSettings::follow_groups( ) {
		bool written{ };
		for( std::size_t slot = 0; slot < std::size( group_rows ); ++slot ) {
			if( m_groups[ slot ] == invalid_setting )
				continue;

			bool on{ };
			for( std::size_t member = 0; member < group_rows[ slot ].m_count; ++member ) {
				const auto index = static_cast< std::size_t >( group_rows[ slot ].m_members[ member ] );
				on               = on || ( m_ids[ index ] != invalid_setting &&
                             value( index ) > row_minimum( group_rows[ slot ].m_members[ member ] ) );
			}

			m_writing = true;
			written = ( m_config->toggle( m_groups[ slot ] ) != on && m_config->set_toggle( m_groups[ slot ], on ) ) ||
			          written;
			m_writing = false;
		}

		return written;
	}

	bool FeatureSettings::set( feature_t which, int value ) {
		const auto index = static_cast< std::size_t >( which );
		if( !m_installed || index >= feature_count || m_ids[ index ] == invalid_setting )
			return false;

		// off is the row's minimum (row_minimum); a session row is this
		// session's, never saved (session_rows.h).
		const int  stored  = std::max< int >( value, row_minimum( which ) );
		const bool session = m_session && m_session->session( m_ids[ index ] );
		m_writing          = true;

		const bool ok = session                                 ? m_session->set( m_ids[ index ], stored )
		                : feature_table[ index ].m_maximum <= 1 ? m_config->set_toggle( m_ids[ index ], stored != 0 )
		                                                        : m_config->set_integer( m_ids[ index ], stored );
		m_writing     = false;
		follow_performance( );
		follow_groups( );

		// the client took the value as it is; where the row's exception or a
		// hold says otherwise, it gets the effective one.
		m_applied[ index ] = value;
		reapply( index );

		return ok;
	}

	void FeatureSettings::on_change( void* context, setting_id_t setting ) {
		auto& self = *static_cast< FeatureSettings* >( context );
		if( self.m_writing )
			return;

		// the switch for all of them does what p2sr_performance does: each
		// row comes back through set( ). when nothing could change, the
		// switch goes back to what the rows say.
		if( setting == self.m_performance ) {
			self.m_sources.m_set_performance( self.m_sources.m_context, self.m_config->toggle( setting ) );
			self.follow_performance( );

			return;
		}

		// a group's row switches every member, as the player's edit of
		// each would; the switch for all of them follows.
		if( const std::size_t slot = self.group_index( setting ); slot != max_groups ) {
			const bool on = self.m_config->toggle( setting );
			for( std::size_t member = 0; member < group_rows[ slot ].m_count; ++member ) {
				const auto index = static_cast< std::size_t >( group_rows[ slot ].m_members[ member ] );
				if( self.m_ids[ index ] == invalid_setting )
					continue;

				self.m_writing = true;
				self.m_config->set_toggle( self.m_ids[ index ], on );
				self.m_writing = false;
				self.apply( index, true );
			}

			self.follow_performance( );
			self.follow_groups( );

			return;
		}

		const feature_t which = self.feature_of( setting );
		if( which == feature_t::count )
			return;

		self.apply( static_cast< std::size_t >( which ), true );
		if( performance_row( which ) )
			self.follow_performance( );

		self.follow_groups( );
	}

	bool FeatureSettings::row_state( void* context, setting_id_t setting, char* note, std::size_t size ) {
		const auto& self = *static_cast< const FeatureSettings* >( context );
		if( setting == self.m_performance && setting != invalid_setting )
			return self.performance_state( note, size );
		if( const std::size_t slot = self.group_index( setting ); slot != max_groups )
			return self.group_state( slot, note, size );

		const feature_t which = self.feature_of( setting );
		return which == feature_t::count ? self.plain_state( setting, note, size )
		                                 : self.feature_state( which, setting, note, size );
	}

	// the switch for all of them works while any of them does.
	bool FeatureSettings::performance_state( char* note, std::size_t size ) const {
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( performance_row( which ) && m_ids[ index ] != invalid_setting &&
			    ( !m_sources.m_available || m_sources.m_available( m_sources.m_context, which ) ) )
				return false;
		}

		return note_unavailable( feature_t::frame_limiter, note, size );
	}

	// a group's row works while any member does, and waits for the
	// verifiers while any member does.
	bool FeatureSettings::group_state( std::size_t slot, char* note, std::size_t size ) const {
		const group_row_t& group = group_rows[ slot ];
		bool               works{ };
		bool               pending{ };

		for( std::size_t member = 0; member < group.m_count; ++member ) {
			const feature_t which = group.m_members[ member ];
			works   = works || !m_sources.m_available || m_sources.m_available( m_sources.m_context, which );
			pending = pending || feature_info( which ).m_run_status == run_status_t::pending_approval;
		}

		if( !works )
			return note_unavailable( group.m_members[ 0 ], note, size );
		if( pending )
			copy_text( note, size, pending_note );

		return false;
	}

	// a row that isn't a feature's.
	bool FeatureSettings::plain_state( setting_id_t setting, char* note, std::size_t size ) const {
		// a practice-only tool's own row or tuning: locked in Run
		// mode, keeping its value; its section or panel says why once.
		if( section_lock( setting ) || practice_locked( setting ) )
			return true;

		const setting_info_t* info = m_config->info( setting );
		if( const char* lock = info && m_sources.m_locked ? m_sources.m_locked( m_sources.m_context, info->m_name )
		                                                  : nullptr ) {
			copy_text( note, size, lock );
			return true;
		}

		if( info && note_need( owner_of( info->m_name ), note, size ) )
			return false;

		// a row that follows another says so while that one is off.
		for( const dependent_t& dependent : dependents ) {
			const setting_id_t parent = m_config->find( dependent.m_parent );
			if( info && std::strcmp( info->m_name, dependent.m_setting ) == 0 && parent != invalid_setting &&
			    !m_config->toggle( parent ) ) {
				copy_text( note, size, dependent.m_note );
				return true;
			}
		}

		note_elsewhere( setting, note, size );
		return false;
	}

	bool FeatureSettings::feature_state( feature_t which, setting_id_t setting, char* note, std::size_t size ) const {
		if( m_sources.m_available && !m_sources.m_available( m_sources.m_context, which ) )
			return note_unavailable( which, note, size );

		const run_status_t status = feature_info( which ).m_run_status;
		const run_mode_t   mode   = m_sources.m_mode ? m_sources.m_mode( m_sources.m_context ) : run_mode_t::run;
		const bool run_allowed    = m_sources.m_run_allowed && m_sources.m_run_allowed( m_sources.m_context, which );

		if( status == run_status_t::practice_only && mode == run_mode_t::run && !run_allowed ) {
			// locked; the Session settings panel says why once. The
			// funnel is a run option, so its row says it itself.
			if( which == feature_t::funnel_into_portals )
				copy_text( note, size, funnel_note );

			return true;
		}

		// a locked section: the row keeps the value it has and only
		// fades; the note is once under the heading (heading_state).
		if( section_lock( setting ) )
			return true;
		if( note_need( which, note, size ) )
			return false;

		// a row that doesn't act here says so first: its value isn't used.
		if( note_elsewhere( setting, note, size ) )
			return false;

		// a rate the rules allow only from a minimum on: below it the
		// row is off in Run mode, and the note says so there.
		const int minimum = feature_info( which ).m_run_minimum;
		if( minimum > 0 && mode == run_mode_t::run ) {
			std::snprintf( note, size, "Runs allow 0 or %d and up: in Run mode 1 to %d count as off", minimum,
			               minimum - 1 );
			return false;
		}

		if( status == run_status_t::pending_approval )
			copy_text( note, size, pending_note );

		return false;
	}

	bool FeatureSettings::note_unavailable( feature_t which, char* note, std::size_t size ) const {
		const char* reason = m_sources.m_reason ? m_sources.m_reason( m_sources.m_context, which ) : nullptr;
		if( !reason || !reason[ 0 ] )
			reason = "it couldn't start in this game session";

		std::snprintf( note, size, "Unavailable: %.*s", static_cast< int >( without_unavailable( reason ) ), reason );
		return true;
	}

	// where an exception holds, the row says what it is there.
	bool FeatureSettings::note_elsewhere( setting_id_t setting, char* note, std::size_t size ) const {
		const exception_t*    place = holding_here( setting );
		const setting_info_t* info  = m_config->info( setting );
		if( !place || !info )
			return false;

		copy_text( note, size,
		           place_label( place->m_place ) + " here: " + SettingsModel::value_text( *info, place->m_value ) );
		return true;
	}

	// what a feature that works still needs.
	bool FeatureSettings::note_need( feature_t owner, char* note, std::size_t size ) const {
		const char* need =
		    owner != feature_t::count && m_sources.m_need ? m_sources.m_need( m_sources.m_context, owner ) : nullptr;
		if( !need || !need[ 0 ] )
			return false;

		copy_text( note, size, need );
		return true;
	}
}
