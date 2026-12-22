#include "hud.h"

#include "checkpoints.h"
#include "cm_maps.h"
#include "coop/coop_link.h"
#include "display_format.h"
#include "files.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::hud {
	namespace {
		// an older setting, registered only to read the file's value for it,
		// as state so Settings leaves it out; it goes back to its default
		// once moved, so it leaves the files.
		setting_id_t old_setting( Config& config, setting_info_t info ) {
			const setting_id_t existing = config.find( info.m_name );
			if( existing != invalid_setting )
				return existing;

			info.m_store = setting_store_t::state;
			return config.add( info );
		}

		// one of the client's elements, and the top-left corner it had by
		// default before elements were anchored: a config still holding
		// that corner gets the new default.
		struct built_in_t {
			hud_element_t m_element;
			layout_t      m_old{ };
		};

		// the client's elements: documents in ui/screens/hud, each anchored to
		// the corner or edge it sits at in the mockup, margin_x and margin_y
		// (hud.h) in from the screen's edges. A value that grows pushes the
		// element away from its anchor, never off the screen. The challenge
		// mode timer and the attempt element, both about one chamber, are
		// hidden in the fullgame layout.

		// how far the playback bar (playback.rml) reaches past that margin.
		constexpr float         playback_lift{ 0.165f };
		constexpr std::uint32_t chamber_only{ layout_bit( layout_id_t::fullgame ) };

		// each element's own options, which its document binds as
		// <id>_<option>; a toggle shows or hides a part of it.
		constexpr option_t on( const char* id, const char* label ) noexcept {
			return { id, label, option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr };
		}

		// the timer's decimal places: the choice's index plus one.
		constexpr setting_choice_t decimal_choices[]{ { "1", "1" }, { "2", "2" } };
		constexpr option_t         timer_options[]{
            on( "chamber", "Chamber name" ),
            on( "pace", "Pace" ),
            on( "comparison", "Comparison" ),
            { "splits", "Splits shown", option_type_t::number, static_cast< std::int32_t >( Hud::max_splits ), 0,
		              static_cast< std::int32_t >( Hud::max_splits ), 1, nullptr, 0, nullptr, nullptr },
            { "decimals", "Decimal places", option_type_t::choice, 1, 0, 0, 0, decimal_choices, 2, nullptr, nullptr },
            on( "sum_of_best", "Sum of best" ),
            on( "gold_flash", "Gold highlight" ),
        };
		constexpr option_t status_options[]{
		    on( "badge", "Run status" ),
		    on( "recording", "Recording demo" ),
		};
		constexpr option_t inputs_options[]{
		    on( "movement", "Movement keys" ),
		    on( "jump", "Jump" ),
		    on( "duck", "Duck" ),
		    on( "mouse", "Mouse buttons" ),
		    // the least time a press stays lit (#787; Settings > HUD before).
		    { "hold", "Shortest press shown", option_type_t::number, default_input_hold_ms, 0, 1000, 10, nullptr, 0,
		      "ms", nullptr },
		};
		constexpr option_t speed_options[]{
		    on( "meter", "Meter" ),
		    on( "horizontal", "Horizontal speed" ),
		    on( "vertical", "Vertical speed" ),
		    { "meter_full", "Meter full at", option_type_t::number, static_cast< std::int32_t >( meter_speed ), 100,
		      2000, 50, nullptr, 0, "u/s", nullptr },
		};
		constexpr option_t attempt_options[]{
		    on( "number", "Attempt number" ), on( "session_best", "Session best" ), on( "finished", "Finished" ),
		    on( "resets", "Resets" ),         on( "segments", "Reset segments" ),
		};

		// the readouts: an axis each first, then how they show. off
		// shows an axis only when the player picks it (the angles' roll,
		// which the game keeps at 0 nearly always).
		constexpr option_t off( const char* id, const char* label ) noexcept {
			return { id, label, option_type_t::toggle, 0, 0, 1, 0, nullptr, 0, nullptr, nullptr };
		}
		constexpr setting_choice_t readout_layout_choices[]{ { "column", "Column" }, { "row", "Row" } };
		constexpr option_t         readout_decimals{ "decimals",
                                             "Decimals (run max 2)",
                                             option_type_t::number,
                                             2,
                                             0,
                                             static_cast< std::int32_t >( max_readout_decimals ),
                                             1,
                                             nullptr,
                                             0,
                                             nullptr,
                                             nullptr };
		constexpr option_t         readout_title{ on( "title", "Title" ) };
		constexpr option_t         readout_labels{ on( "labels", "Axis labels" ) };
		constexpr option_t         readout_layout{
            "layout", "Layout", option_type_t::choice, 0, 0, 0, 0, readout_layout_choices, 2, nullptr, nullptr };

		// the position's point: the player's origin, at their feet,
		// or their eye, the origin plus the view offset.
		constexpr setting_choice_t position_point_choices[]{ { "origin", "Origin (feet)" }, { "eye", "Eye" } };
		constexpr std::int32_t     point_eye{ 1 };
		constexpr option_t         position_point{
            "point", "Point", option_type_t::choice, 0, 0, 0, 0, position_point_choices, 2, nullptr, nullptr };

		constexpr option_t position_options[]{ on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ), readout_decimals,
		                                       position_point, readout_title,  readout_labels, readout_layout };
		constexpr option_t angles_options[]{ on( "pitch", "Pitch" ), on( "yaw", "Yaw" ), off( "roll", "Roll" ),
		                                     readout_decimals,       readout_title,      readout_labels,
		                                     readout_layout };
		constexpr option_t velocity_options[]{ on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ), readout_decimals,
		                                       readout_title,  readout_labels, readout_layout };

		// an option that starts a group under its own heading in the editor,
		// for an element with a long list.
		constexpr option_t grouped( const char* group, option_t option ) noexcept {
			option.m_group = group;
			return option;
		}

		// the input delay: off, its average, or with its 1% high.
		constexpr setting_choice_t input_delay_choices[]{
		    { "off", "Off" }, { "average", "Average" }, { "with_high", "With 1% high" } };

		// the performance overlay: the frame rate alone by default; the
		// other numbers, the latencies and the graphs, then the
		// graphs' length and tops, then how it shows. its layout is the
		// readouts' (a column or one line). the latencies are measured only
		// while one of them shows. the editor lists them in four groups.
		constexpr option_t performance_options[]{
		    grouped( "Frame rate", on( "fps", "FPS" ) ),
		    off( "frame_time", "Frame time" ),
		    off( "low", "1% low" ),
		    off( "min_max", "Min / max" ),
		    { "input_delay", "Input delay", option_type_t::choice, 0, 0, 0, 0, input_delay_choices, 3, nullptr,
		      "Latency" },
		    off( "render_time", "Render time" ),
		    grouped( "Graphs", off( "frame_graph", "Frame time graph" ) ),
		    off( "fps_graph", "FPS graph" ),
		    off( "delay_graph", "Input delay graph" ),
		    { "graph_length", "Graph length", option_type_t::number, 5, min_graph_seconds, max_graph_seconds, 1,
		      nullptr, 0, "s", nullptr },
		    { "graph_ms", "Frame time graph top", option_type_t::number, 20, 5, 100, 5, nullptr, 0, "ms", nullptr },
		    { "graph_fps", "FPS graph top", option_type_t::number, 300, 30, 1000, 10, nullptr, 0, "FPS", nullptr },
		    { "graph_delay", "Input delay graph top", option_type_t::number, 40, 10, 200, 5, nullptr, 0, "ms",
		      nullptr },
		    grouped( "Display", off( "title", "Title" ) ),
		    on( "labels", "Labels" ),
		    readout_layout,
		};

		// the movement stats: the jump's values in jump_t's order,
		// then how they show, as the readouts do.
		constexpr option_t jump_options[]{
		    on( "gain", "Speed gain" ),
		    on( "takeoff", "Takeoff speed" ),
		    on( "distance", "Distance" ),
		    on( "height", "Height" ),
		    readout_title,
		    readout_labels,
		    readout_layout,
		};
		constexpr option_t sync_options[]{ readout_title };

		// the coop connection: its numbers, then how they show.
		constexpr option_t connection_options[]{
		    on( "ping", "Ping" ), on( "loss", "Packet loss" ), on( "choke", "Choke" ), readout_title, readout_labels,
		    readout_layout,
		};

		// practice-only elements show in the practice layout alone.
		constexpr std::uint32_t run_layouts{ layout_bit( layout_id_t::challenge_mode ) |
		                                     layout_bit( layout_id_t::fullgame ) };

		template < std::size_t count >
		constexpr std::size_t size_of( const option_t ( & )[ count ] ) noexcept {
			return count;
		}

		// in built_in's order: the readouts in Hud::readout_count's order,
		// then the performance overlay, the movement stats and the coop connection.
		constexpr std::size_t timer_element{ 0 };
		constexpr std::size_t inputs_element{ 2 };
		constexpr std::size_t speed_element{ 3 };
		constexpr std::size_t attempt_element{ 4 };
		constexpr std::size_t first_readout{ 5 };
		constexpr std::size_t performance_element{ first_readout + Hud::readout_count };
		constexpr std::size_t jump_element{ performance_element + 1 };
		constexpr std::size_t sync_element{ jump_element + 1 };
		constexpr std::size_t connection_element{ sync_element + 1 };

		// the values' indexes of the options the HUD itself reads.
		constexpr std::size_t timer_splits{ common_option_count + 3 };
		constexpr std::size_t timer_decimals{ common_option_count + 4 };
		constexpr std::size_t timer_gold_flash{ common_option_count + 6 };
		constexpr std::size_t speed_meter_full{ common_option_count + 3 };
		constexpr std::size_t inputs_hold{ common_option_count + 4 };
		constexpr std::size_t readout_axis_option{ common_option_count };  // the first axis; the others follow
		constexpr std::size_t readout_decimals_option{ common_option_count + readout_axes };
		constexpr std::size_t position_readout{ 0 };
		constexpr std::size_t position_point_option{ readout_decimals_option + 1 };

		// the performance overlay's graphs in the "hud" model, in perf_value_t's
		// order; its numbers are one row, "perf" (perf_row_t).
		constexpr const char* performance_graph_names[]{ "perf_frame_graph", "perf_fps_graph", "perf_delay_graph" };
		static_assert( sizeof( performance_graph_names ) / sizeof( performance_graph_names[ 0 ] ) == perf_graph_count,
		               "one name per graph" );

		// the overlay's options as Performance reads them.
		perf_view_t performance_view( const option_values_t& values ) noexcept {
			const auto  option = [ & ]( std::size_t index ) { return values[ common_option_count + index ]; };
			perf_view_t view{ };
			view.m_fps           = option( 0 ) != 0;
			view.m_frame_time    = option( 1 ) != 0;
			view.m_low           = option( 2 ) != 0;
			view.m_min_max       = option( 3 ) != 0;
			view.m_delay         = option( 4 );
			view.m_render        = option( 5 ) != 0;
			view.m_frame_graph   = option( 6 ) != 0;
			view.m_fps_graph     = option( 7 ) != 0;
			view.m_delay_graph   = option( 8 ) != 0;
			view.m_graph_seconds = option( 9 );
			view.m_graph_ms      = option( 10 );
			view.m_graph_fps     = option( 11 );
			view.m_graph_delay   = option( 12 );
			return view;
		}

		// each readout's axes in the "hud" model, x, y, z or pitch, yaw, roll.
		constexpr const char* readout_names[ Hud::readout_count ][ readout_axes ]{
		    { "position_x", "position_y", "position_z" },
		    { "angles_pitch", "angles_yaw", "angles_roll" },
		    { "velocity_x", "velocity_y", "velocity_z" },
		};

		// the values' widths, in characters: a list of one row per
		// element, so they take few of the model's values. a readout's row is
		// its axes (x, y, z or pitch, yaw, roll), the speed's its fits (total,
		// horizontal, vertical).
		constexpr const char* readout_width_lists[ Hud::readout_count ]{ "position_widths", "angles_widths",
		                                                                 "velocity_widths" };
		constexpr const char* readout_axis_ids[ Hud::readout_count ][ readout_axes ]{
		    { "x", "y", "z" }, { "pitch", "yaw", "roll" }, { "x", "y", "z" } };
		// the performance overlay's row: its numbers' texts in perf_value_t's
		// order, then their widths (min's for the min / max pair).
		constexpr const char* performance_ids[ perf_number_count ]{ "fps", "frame_time", "low",        "min",
		                                                            "max", "delay",      "delay_high", "render" };
		constexpr const char* performance_width_ids[ perf_number_count ]{
		    "fps_width", "frame_time_width", "low_width",        "min_max_width",
		    nullptr,     "delay_width",      "delay_high_width", "render_width" };
		constexpr const char* speed_width_ids[]{ "speed", "horizontal", "vertical" };

		constexpr std::size_t width_offset( std::size_t index, std::size_t stride, std::size_t fit ) noexcept {
			return index * stride + fit + offsetof( fit_t, m_width );
		}

		// the characters a whole number shows: its digits and a sign.
		std::size_t digit_count( std::int32_t value ) noexcept {
			std::size_t   count    = value < 0 ? 2 : 1;
			std::uint32_t quotient = value < 0 ? 0u - static_cast< std::uint32_t >( value )
			                                   : static_cast< std::uint32_t >( value );
			while( quotient >= 10 ) {
				quotient /= 10;
				++count;
			}
			return count;
		}

		// the sample the editor's preview shows before any jump.
		constexpr jump_t       sample_jump{ 312.0f, 18.0f, 248.6f, 45.3f };
		constexpr std::int32_t sample_sync{ 82 };

		// and before any coop connection: a good one.
		constexpr coop_connection_t sample_connection{ coop_link_t::online, 0.042f, 0.0f, 0.0f };

		const built_in_t built_in[]{
		    { { "timer", "screens/hud/timer.rml", "Timer", margin_x, margin_y, true, anchor_t::top_left, chamber_only,
		        timer_options, size_of( timer_options ) },
		      { anchor_t::top_left, 0.025f, 0.044f } },
		    { { "status", "screens/hud/status.rml", "Status chips", -margin_x, margin_y, true, anchor_t::top_right, 0,
		        status_options, size_of( status_options ) },
		      { anchor_t::top_left, 0.805f, 0.044f } },
		    // off until the player turns them on: a fresh layout shows the
		    // timer and the status chips. a saved layout keeps what it has.
		    { { "inputs", "screens/hud/inputs.rml", "Inputs", margin_x, -margin_y, false, anchor_t::bottom_left, 0,
		        inputs_options, size_of( inputs_options ) },
		      { anchor_t::top_left, 0.025f, 0.778f } },
		    { { "speed", "screens/hud/speed.rml", "Speed", 0.0f, -margin_y, false, anchor_t::bottom, 0, speed_options,
		        size_of( speed_options ) },
		      { anchor_t::top_left, 0.4f, 0.823f } },
		    { { "attempt", "screens/hud/attempt.rml", "Attempt", -margin_x, -margin_y, false, anchor_t::bottom_right,
		        chamber_only, attempt_options, size_of( attempt_options ) },
		      { anchor_t::top_left, 0.825f, 0.7f } },
		    // off until the player turns them on, stacked at the right edge's middle.
		    { { "position", "screens/hud/position.rml", "Position", -margin_x, -0.165f, false, anchor_t::right, 0,
		        position_options, size_of( position_options ) } },
		    { { "angles", "screens/hud/angles.rml", "Angles", -margin_x, 0.0f, false, anchor_t::right, 0,
		        angles_options, size_of( angles_options ) } },
		    { { "velocity", "screens/hud/velocity.rml", "Velocity", -margin_x, 0.165f, false, anchor_t::right, 0,
		        velocity_options, size_of( velocity_options ) } },
		    // off until the player turns it on, at the top edge's middle, clear of the corners.
		    { { "performance", "screens/hud/performance.rml", "Performance", 0.0f, margin_y, false, anchor_t::top, 0,
		        performance_options, size_of( performance_options ) } },
		    // practice only, off until the player turns them on, stacked at the left edge's middle.
		    { { "jump_stats",
		        "screens/hud/jump_stats.rml",
		        "Jump stats",
		        margin_x,
		        -0.06f,
		        false,
		        anchor_t::left,
		        run_layouts,
		        jump_options,
		        size_of( jump_options ),
		        nullptr,
		        nullptr,
		        { },
		        true } },
		    { { "strafe_sync",
		        "screens/hud/strafe_sync.rml",
		        "Strafe sync",
		        margin_x,
		        0.12f,
		        false,
		        anchor_t::left,
		        run_layouts,
		        sync_options,
		        size_of( sync_options ),
		        nullptr,
		        nullptr,
		        { },
		        true } },
		    // on in every layout, but held hidden outside coop: under the status chips.
		    { { Hud::connection_id, "screens/hud/coop_connection.rml", "Coop connection", -margin_x, 0.11f, true,
		        anchor_t::top_right, 0, connection_options, size_of( connection_options ) } },
		};
		static_assert( sizeof( built_in ) / sizeof( built_in[ 0 ] ) == Hud::element_count, "one view per element" );
		static_assert(
		    connection_element + 1 == Hud::element_count,
		    "the readouts, the performance overlay, the movement stats, then the coop connection come last" );

		// the inputs element's keys: their names in the "hud" model and the
		// game's buttons they show.
		constexpr const char*   key_names[]{ "key_forward", "key_left", "key_back",    "key_right",
		                                     "key_jump",    "key_duck", "key_primary", "key_secondary" };
		constexpr std::uint32_t key_buttons[]{ button_forward, button_move_left, button_back,   button_move_right,
		                                       button_jump,    button_duck,      button_attack, button_attack2 };
		static_assert( sizeof( key_names ) / sizeof( key_names[ 0 ] ) == Hud::key_count &&
		                   sizeof( key_buttons ) / sizeof( key_buttons[ 0 ] ) == Hud::key_count,
		               "one name and one button per key" );
		static_assert( key_buttons[ Hud::key_jump ] == button_jump, "key_jump is the jump key" );

		// the hit that completed the checkpoint named name; split_count( )
		// while it isn't reached.
		std::size_t checkpoint_hit( const timer::Timer& timer, const char* name ) noexcept {
			std::size_t index = timer.split_count( );
			while( index > 0 ) {
				player_split_t player{ };
				const char*    hit = timer.splits( )[ --index ].m_split.m_name;
				if( std::strcmp( hit, name ) == 0 ||
				    ( player_split( hit, player ) && std::strcmp( player.m_checkpoint, name ) == 0 ) )
					return index;
			}

			return timer.split_count( );
		}

		// the coop partner's delta at the attempt's split index: the shared
		// run's time there against the partner's PB time at it, worked out
		// and formatted as this player's own is, so both subtract the times
		// as shown. hidden without a linked partner or a PB time there.
		void partner_values( const coop::Link* link, const timer::Timer& timer, std::size_t index, char* text,
		                     std::size_t size, bool& shown, bool& ahead, bool& behind ) noexcept {
			std::int64_t centiseconds{ };
			shown = link && index < timer.split_count( ) &&
			        timer::delta_centiseconds( timer.splits( )[ index ].m_split.m_ticks,
			                                   link->partner_pb_split( index ), centiseconds,
			                                   timer.interval_per_tick( ) );
			ahead = behind = false;
			text[ 0 ]      = '\0';
			if( !shown )
				return;

			timer::format_delta_centiseconds( centiseconds, text, size );
			ahead  = centiseconds < 0;
			behind = centiseconds > 0;
		}
	}

	// ---- registry -----------------------------------------------------------------

	HudRegistry::~HudRegistry( ) {
		remove( );
	}

	void HudRegistry::install( Ui& ui, Config* config, const char* folder ) {
		remove( );
		m_ui     = &ui;
		m_config = config;
		m_folder = folder ? folder : "";

		// without the file, the config's older values move in, once: the
		// first write makes the file.
		std::string text;
		m_file      = !m_folder.empty( ) && read_file( m_folder + "/" + layouts_file_name, text );
		m_migrating = config && !m_file;
		if( m_file && read_layouts( text, m_stored ) ) {
			for( std::size_t index = 0; index < layout_count; ++index )
				m_names[ index ] = m_stored[ index ].m_name;
		}
		if( m_migrating )
			migrate_names( );
	}

	void HudRegistry::remove( ) {
		if( m_dirty )
			save_file( );
		if( m_ui ) {
			for( const entry_t& entry : m_elements )
				m_ui->remove_hud_element( entry.m_element.m_id.c_str( ) );
		}
		m_elements.clear( );
		m_switching = false;
		m_ui        = nullptr;
		m_config    = nullptr;
		m_folder.clear( );
		m_stored = { };
		for( std::string& name : m_names )
			name.clear( );
		m_moved.clear( );
		m_dirty     = false;
		m_file      = false;
		m_migrating = false;
		m_holding   = false;
	}

	bool HudRegistry::add( const hud_element_t& element, const layout_t* old_default ) {
		if( !m_ui || !valid_identifier( element.m_id, 1, 32 ) || element.m_document.empty( ) ||
		    !valid_options( element.m_options, element.m_option_count ) )
			return false;
		for( const entry_t& entry : m_elements ) {
			if( entry.m_element.m_id == element.m_id )
				return false;
		}
		if( !m_ui->add_hud_element( element.m_id.c_str( ), element.m_document.c_str( ) ) )
			return false;

		entry_t entry;
		entry.m_element = element;
		for( std::size_t index = 0; index < layout_count; ++index ) {
			entry.m_places[ index ]       = default_placement( element, static_cast< layout_id_t >( index ) );
			entry.m_values[ index ]       = default_values( table( entry ) );
			const stored_layout_t& stored = m_stored[ index ];
			for( std::size_t at = 0; at < stored.m_ids.size( ); ++at ) {
				if( stored.m_ids[ at ] == element.m_id )
					read_fields( stored.m_fields[ at ], table( entry ), entry.m_places[ index ],
					             entry.m_values[ index ] );
			}
		}
		const bool moved = m_migrating && migrate( entry, old_default );
		m_elements.push_back( entry );
		apply( m_elements.back( ) );
		if( moved && !m_holding )
			save_file( );
		return true;
	}

	// each layout's hud.<layout>.<id>, the per-mode values before
	// hud_layouts.json; an element without them may still have the
	// single layout's.
	bool HudRegistry::migrate( entry_t& entry, const layout_t* old_default ) {
		const hud_element_t& element = entry.m_element;
		bool                 moved{ };
		for( std::size_t index = 0; index < layout_count; ++index ) {
			const std::string name = std::string{ "hud." } + layout_name( static_cast< layout_id_t >( index ) ) + "." +
			                         element.m_id;
			const setting_id_t setting = old_setting( *m_config,
			                                          { keep_text( name ), "client", "HUD", keep_text( name ),
			                                            "An element's place in one layout, before hud_layouts.json.",
			                                            setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			if( setting == invalid_setting || !m_config->text( setting )[ 0 ] )
				continue;

			placement_t     place  = entry.m_places[ index ];
			option_values_t values = entry.m_values[ index ];
			if( parse_setting( m_config->text( setting ), table( entry ), place, values ) )
				moved = save( entry, static_cast< layout_id_t >( index ), place, values ) || moved;
			m_moved.push_back( setting );
		}

		return migrate_single( entry, old_default ) || moved;
	}

	// the single layout's settings, from before the layouts.
	bool HudRegistry::migrate_single( entry_t& entry, const layout_t* old_default ) {
		const hud_element_t& element = entry.m_element;
		const auto           setting = [ & ]( const char* suffix, setting_type_t type, double value, double minimum,
                                    double maximum, const char* text ) {
            const std::string name = "hud_" + element.m_id + suffix;
            setting_info_t    info{ keep_text( name ),
                                 "client",
                                 "HUD",
                                 keep_text( element.m_label + suffix ),
                                 "Where this element was before the HUD had a layout per mode.",
                                 type,
                                 value,
                                 minimum,
                                 maximum,
                                 text };
            if( type == setting_type_t::choice ) {
                info.m_choices      = anchor_choices( );
                info.m_choice_count = anchor_count;
            }
            return old_setting( *m_config, info );
		};
		const setting_id_t single_settings[]{
		    setting( "_visible", setting_type_t::toggle, element.m_visible ? 1.0 : 0.0, 0.0, 0.0, nullptr ),
		    setting( "_anchor", setting_type_t::choice, 0.0, 0.0, 0.0, anchor_name( element.m_anchor ) ),
		    setting( "_x", setting_type_t::decimal, element.m_x, -1.0, 1.0, nullptr ),
		    setting( "_y", setting_type_t::decimal, element.m_y, -1.0, 1.0, nullptr ),
		};
		for( const setting_id_t id : single_settings ) {
			if( id == invalid_setting )
				return false;
		}

		placement_t single{ { anchor_t::top_left, m_config->decimal( single_settings[ 2 ] ),
		                      m_config->decimal( single_settings[ 3 ] ) },
		                    m_config->toggle( single_settings[ 0 ] ) };
		anchor_named( m_config->text( single_settings[ 1 ] ), single.m_layout.m_anchor );

		// an older default place (before anchors, #261) is no placement of the player's.
		const bool moved = !same_placement( { single.m_layout, true }, { default_layout( element ), true } ) &&
		                   !( old_default && single.m_layout.m_anchor != element.m_anchor &&
		                      same_placement( { single.m_layout, true }, { *old_default, true } ) );
		if( !moved && single.m_visible == element.m_visible )
			return false;

		for( std::size_t index = 0; index < layout_count; ++index ) {
			const auto  layout = static_cast< layout_id_t >( index );
			placement_t placement{ moved ? single.m_layout : default_layout( element ),
			                       single.m_visible && ( element.m_hidden_in & layout_bit( layout ) ) == 0 };
			save( entry, layout, placement, entry.m_values[ index ] );
		}
		for( const setting_id_t id : single_settings )
			m_moved.push_back( id );

		return true;
	}

	// each layout's hud_name.<layout>, its name before hud_layouts.json.
	void HudRegistry::migrate_names( ) {
		for( std::size_t index = 0; index < layout_count; ++index ) {
			const std::string  name = std::string{ "hud_name." } + layout_name( static_cast< layout_id_t >( index ) );
			const setting_id_t setting = old_setting( *m_config,
			                                          { keep_text( name ), "client", "HUD", keep_text( name ),
			                                            "A HUD layout's name, before hud_layouts.json.",
			                                            setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			if( setting == invalid_setting || !m_config->text( setting )[ 0 ] )
				continue;

			set_name( static_cast< layout_id_t >( index ), m_config->text( setting ) );
			m_moved.push_back( setting );
		}
	}

	const std::string& HudRegistry::name( layout_id_t layout ) const noexcept {
		static const std::string none;
		return static_cast< std::size_t >( layout ) < layout_count ? m_names[ static_cast< std::size_t >( layout ) ]
		                                                           : none;
	}

	void HudRegistry::set_name( layout_id_t layout, const std::string& name ) {
		const auto index = static_cast< std::size_t >( layout );
		if( index >= layout_count || m_names[ index ] == name )
			return;

		m_names[ index ] = name;
		m_dirty          = true;
	}

	void HudRegistry::hold_writes( bool held ) {
		m_holding = held;
		if( !held && m_migrating )
			save_file( );
	}

	void HudRegistry::moved( setting_id_t setting ) {
		if( setting != invalid_setting )
			m_moved.push_back( setting );
	}

	// an element's fields into what the file keeps for it, so a write after
	// it goes (a mod unloaded) still has them.
	void HudRegistry::store( const entry_t& entry ) {
		for( std::size_t index = 0; index < layout_count; ++index ) {
			stored_layout_t&    stored = m_stored[ index ];
			const json::value_t fields = element_fields(
			    entry.m_places[ index ], default_placement( entry.m_element, static_cast< layout_id_t >( index ) ),
			    table( entry ), entry.m_values[ index ] );
			std::size_t at = 0;
			while( at < stored.m_ids.size( ) && stored.m_ids[ at ] != entry.m_element.m_id )
				++at;
			if( at == stored.m_ids.size( ) ) {
				if( fields.m_items.empty( ) )
					continue;
				stored.m_ids.push_back( entry.m_element.m_id );
				stored.m_fields.emplace_back( );
			}
			stored.m_fields[ at ] = fields;
		}
	}

	bool HudRegistry::save_file( ) {
		// the elements here in the order added, then the ones kept for
		// elements not added; an element at its defaults is left out.
		stored_layouts_t layouts{ };
		for( std::size_t index = 0; index < layout_count; ++index ) {
			stored_layout_t& layout = layouts[ index ];
			layout.m_name           = m_names[ index ];
			for( const entry_t& entry : m_elements ) {
				json::value_t fields = element_fields(
				    entry.m_places[ index ], default_placement( entry.m_element, static_cast< layout_id_t >( index ) ),
				    table( entry ), entry.m_values[ index ] );
				if( fields.m_items.empty( ) )
					continue;
				layout.m_ids.push_back( entry.m_element.m_id );
				layout.m_fields.push_back( std::move( fields ) );
			}
			const stored_layout_t& stored = m_stored[ index ];
			for( std::size_t at = 0; at < stored.m_ids.size( ); ++at ) {
				const bool added = std::any_of( m_elements.begin( ), m_elements.end( ), [ & ]( const entry_t& entry ) {
					return entry.m_element.m_id == stored.m_ids[ at ];
				} );
				if( added || stored.m_fields[ at ].m_items.empty( ) )
					continue;
				layout.m_ids.push_back( stored.m_ids[ at ] );
				layout.m_fields.push_back( stored.m_fields[ at ] );
			}
		}

		if( !m_folder.empty( ) ) {
			if( m_file && !m_dirty && m_moved.empty( ) )
				return true;
			if( !write_file_durable( m_folder + "/" + layouts_file_name, write_layouts( layouts ) ) )
				return false;
			m_file = true;
		}
		m_dirty = false;

		// what moved in is in the file now.
		for( const setting_id_t setting : m_moved )
			m_config->reset( setting );
		m_moved.clear( );
		return true;
	}

	bool HudRegistry::remove_element( const char* id ) {
		for( auto it = m_elements.begin( ); it != m_elements.end( ); ++it ) {
			if( id && it->m_element.m_id == id ) {
				store( *it );
				m_ui->remove_hud_element( id );
				m_elements.erase( it );
				return true;
			}
		}
		return false;
	}

	bool HudRegistry::allowed( const entry_t& entry, layout_id_t layout ) noexcept {
		return !entry.m_element.m_practice_only || layout == layout_id_t::practice;
	}

	bool HudRegistry::shown( const entry_t& entry, layout_id_t layout ) const noexcept {
		return !m_away && !entry.m_held && allowed( entry, layout ) &&
		       entry.m_places[ static_cast< std::size_t >( layout ) ].m_visible;
	}

	void HudRegistry::show( std::size_t index, const layout_t& layout, bool visible ) {
		if( index >= m_elements.size( ) )
			return;

		// the UI takes the anchor point's place on the screen, which a
		// layout inside the screen keeps in [0, 1].
		const char* id = m_elements[ index ].m_element.m_id.c_str( );
		const float x  = anchor_x( layout.m_anchor );
		const float y  = anchor_y( layout.m_anchor );
		const float up = y == 1.0f ? playback_lift * m_lift_share : 0.0f;
		m_ui->set_hud_element_anchor( id, x, y );
		m_ui->set_hud_element_position( id, std::clamp( x + layout.m_x, 0.0f, 1.0f ),
		                                std::clamp( y + layout.m_y - up, 0.0f, 1.0f ) );
		m_ui->set_hud_element_visible( id, visible );
		style( m_elements[ index ] );
	}

	// the element's options in the layout shown, handed over only when they
	// changed: the common ones to the UI, which styles any element's document,
	// and all of them to the element's own m_apply.
	void HudRegistry::style( entry_t& entry ) {
		const option_values_t& values = entry.m_values[ static_cast< std::size_t >( m_layout ) ];
		if( entry.m_styled && entry.m_applied == values )
			return;

		const bool common = !entry.m_styled || !std::equal( values.begin( ), values.begin( ) + common_option_count,
		                                                    entry.m_applied.begin( ) );
		entry.m_styled    = true;
		entry.m_applied   = values;
		const char* id    = entry.m_element.m_id.c_str( );
		if( common )
			m_ui->set_hud_element_style( id, scale_of( values ), opacity_of( values ), panel_of( values ) );
		if( entry.m_element.m_apply )
			entry.m_element.m_apply( entry.m_element.m_apply_context, id, values );
	}

	void HudRegistry::apply( entry_t& entry ) {
		const std::size_t index = static_cast< std::size_t >( &entry - m_elements.data( ) );
		show( index, entry.m_places[ static_cast< std::size_t >( m_layout ) ].m_layout, shown( entry, m_layout ) );
	}

	void HudRegistry::apply( ) {
		m_switching = false;
		for( entry_t& entry : m_elements )
			apply( entry );
	}

	void HudRegistry::select( layout_id_t layout, double now, bool fade ) {
		if( static_cast< std::size_t >( layout ) >= layout_count )
			return;

		const layout_id_t from = m_layout;
		m_layout               = layout;
		if( !fade || m_away ) {
			apply( );
			return;
		}

		// the first half: what goes, moves or looks different fades out where
		// it is; the rest waits for tick( ), so nothing jumps.
		bool waiting = m_switching;
		for( const entry_t& entry : m_elements ) {
			const placement_t& before_place = entry.m_places[ static_cast< std::size_t >( from ) ];
			const placement_t& after_place  = entry.m_places[ static_cast< std::size_t >( layout ) ];
			const bool         before       = shown( entry, from );
			const bool         after        = shown( entry, layout );
			const bool moved = !same_placement( { before_place.m_layout, true }, { after_place.m_layout, true } ) ||
			                   entry.m_values[ static_cast< std::size_t >( from ) ] !=
			                       entry.m_values[ static_cast< std::size_t >( layout ) ];
			if( before && ( !after || moved ) )
				m_ui->set_hud_element_visible( entry.m_element.m_id.c_str( ), false );
			waiting = waiting || ( after && ( !before || moved ) );
		}
		m_switching = waiting;
		m_switch_at = now + screen_fade_seconds;
	}

	void HudRegistry::tick( double now ) {
		if( m_switching && now >= m_switch_at )
			apply( );
		if( m_lifting )
			step_lift( now );
	}

	// the lift's next step: only the elements at the bottom edge move, and
	// nothing once it arrived.
	void HudRegistry::step_lift( double now ) {
		if( !m_lift_started ) {
			m_lift_started = true;
			m_lift.tween( m_lifted ? 1.0f : 0.0f, now );
		}
		m_lift_share = m_lift.opacity( now );
		m_lifting    = !m_lift.done( now );
		if( !m_ui || m_switching )
			return;

		const layout_id_t layout = m_layout;
		for( entry_t& entry : m_elements ) {
			const layout_t& place = entry.m_places[ static_cast< std::size_t >( layout ) ].m_layout;
			if( anchor_y( place.m_anchor ) == 1.0f )
				apply( entry );
		}
	}

	const hud_element_t* HudRegistry::element( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? &m_elements[ index ].m_element : nullptr;
	}

	placement_t HudRegistry::placement( std::size_t index, layout_id_t layout ) const noexcept {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return { };

		// a practice-only element is hidden in another layout, whatever its setting says.
		const entry_t& entry = m_elements[ index ];
		placement_t    place = entry.m_places[ static_cast< std::size_t >( layout ) ];
		place.m_visible      = place.m_visible && allowed( entry, layout );
		return place;
	}

	layout_t HudRegistry::layout( std::size_t index ) const noexcept {
		return placement( index, m_layout ).m_layout;
	}

	bool HudRegistry::visible( std::size_t index ) const noexcept {
		return index < m_elements.size( ) && placement( index, m_layout ).m_visible;
	}

	bool HudRegistry::drawn( std::size_t index ) const noexcept {
		return index < m_elements.size( ) && shown( m_elements[ index ], m_layout );
	}

	// kept here for save_file( ), and shown when it is the layout shown.
	bool HudRegistry::save( entry_t& entry, layout_id_t layout, const placement_t& placement,
	                        const option_values_t& values ) {
		const auto index = static_cast< std::size_t >( layout );
		m_dirty = m_dirty || !same_placement( entry.m_places[ index ], placement ) || entry.m_values[ index ] != values;
		entry.m_places[ index ] = placement;
		entry.m_values[ index ] = values;
		const bool listed       = !m_elements.empty( ) && &entry >= m_elements.data( ) &&
		                    &entry < m_elements.data( ) + m_elements.size( );
		if( listed && layout == m_layout && !m_switching )
			apply( entry );
		return true;
	}

	bool HudRegistry::set_placement( std::size_t index, layout_id_t layout, const placement_t& placement ) {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count ||
		    !anchor_name( placement.m_layout.m_anchor ) || std::fabs( placement.m_layout.m_x ) > 1.0f ||
		    std::fabs( placement.m_layout.m_y ) > 1.0f )
			return false;

		entry_t& entry = m_elements[ index ];
		if( placement.m_visible && !allowed( entry, layout ) )
			return false;

		return save( entry, layout, placement, entry.m_values[ static_cast< std::size_t >( layout ) ] );
	}

	option_table_t HudRegistry::options( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? table( m_elements[ index ] ) : option_table_t{ };
	}

	option_values_t HudRegistry::applied( std::size_t index ) const noexcept {
		return index < m_elements.size( ) ? m_elements[ index ].m_applied : default_values( { } );
	}

	option_values_t HudRegistry::values( std::size_t index ) const noexcept {
		return values( index, m_layout );
	}

	option_values_t HudRegistry::values( std::size_t index, layout_id_t layout ) const noexcept {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return default_values( { } );

		return m_elements[ index ].m_values[ static_cast< std::size_t >( layout ) ];
	}

	bool HudRegistry::set_values( std::size_t index, layout_id_t layout, const option_values_t& values ) {
		if( index >= m_elements.size( ) || static_cast< std::size_t >( layout ) >= layout_count )
			return false;

		entry_t&             entry = m_elements[ index ];
		const option_table_t own   = table( entry );
		for( std::size_t option = 0; option < own.count( ); ++option ) {
			if( !valid_value( *own.at( option ), values[ option ] ) )
				return false;
		}

		return save( entry, layout, entry.m_places[ static_cast< std::size_t >( layout ) ], values );
	}

	bool HudRegistry::set_value( std::size_t index, std::size_t option, std::int32_t value ) {
		if( index >= m_elements.size( ) || option >= table( m_elements[ index ] ).count( ) )
			return false;

		option_values_t changed = values( index );
		changed[ option ]       = value;
		return set_values( index, m_layout, changed );
	}

	bool HudRegistry::set_layout( std::size_t index, const layout_t& layout ) {
		return set_placement( index, m_layout, { layout, visible( index ) } );
	}

	bool HudRegistry::set_visible( std::size_t index, bool visible ) {
		return set_placement( index, m_layout, { layout( index ), visible } );
	}

	void HudRegistry::reset( std::size_t index ) {
		reset( index, m_layout );
	}

	void HudRegistry::reset( std::size_t index, layout_id_t layout ) {
		if( index < m_elements.size( ) && static_cast< std::size_t >( layout ) < layout_count ) {
			entry_t& entry = m_elements[ index ];
			save( entry, layout, default_placement( entry.m_element, layout ), default_values( table( entry ) ) );
		}
	}

	void HudRegistry::set_away( bool away ) {
		if( away == m_away )
			return;

		m_away = away;
		if( m_ui )
			apply( );
	}

	void HudRegistry::set_lifted( bool lifted ) {
		if( lifted == m_lifted )
			return;

		m_lifted       = lifted;
		m_lifting      = true;
		m_lift_started = false;
	}

	void HudRegistry::hold( const char* id, bool held ) {
		for( entry_t& entry : m_elements ) {
			if( !id || entry.m_element.m_id != id || entry.m_held == held )
				continue;

			entry.m_held = held;
			if( !m_switching )
				apply( entry );
		}
	}

	// ---- values -------------------------------------------------------------------

	std::int32_t meter_fill( double speed, float full ) noexcept {
		const double part = full > 0.0f ? speed / full * 100.0 : 100.0;
		return static_cast< std::int32_t >( part > 100.0 ? 100 : std::lround( part ) );
	}

	void speed_values( const vector_t& velocity, std::int32_t& total, std::int32_t& horizontal, std::int32_t& vertical,
	                   std::int32_t& fill, float full ) noexcept {
		const double flat = std::sqrt( static_cast< double >( velocity.m_x ) * velocity.m_x +
		                               static_cast< double >( velocity.m_y ) * velocity.m_y );
		const double all  = std::sqrt( flat * flat + static_cast< double >( velocity.m_z ) * velocity.m_z );
		total             = static_cast< std::int32_t >( std::lround( all ) );
		horizontal        = static_cast< std::int32_t >( std::lround( flat ) );
		vertical          = static_cast< std::int32_t >( std::lround( velocity.m_z ) );
		fill              = meter_fill( all, full );
	}

	void trim_decimals( char* text, std::size_t decimals ) noexcept {
		char* point = text ? std::strchr( text, '.' ) : nullptr;
		if( !point )
			return;

		// the digits after the point, then whatever follows them.
		std::size_t digits = 0;
		while( point[ 1 + digits ] >= '0' && point[ 1 + digits ] <= '9' )
			++digits;
		if( digits <= decimals )
			return;

		char* keep = decimals ? point + 1 + decimals : point;
		std::memmove( keep, point + 1 + digits, std::strlen( point + 1 + digits ) + 1 );
	}

	std::size_t split_window( std::size_t count, std::size_t focus, std::size_t shown ) noexcept {
		if( shown >= count )
			return 0;

		// the focus row and the next one end the window when they can.
		const std::size_t end = focus + 2 < shown ? shown : focus + 2;
		return std::min( end - shown, count - shown );
	}

	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count,
	                        reset_row_t* rows, std::size_t capacity ) noexcept {
		if( !rows || ( !splits && split_count ) )
			return 0;

		// without splits and without a reset past one, there is one segment.
		std::size_t used = counts.m_resets.size( );
		while( used > 0 && counts.m_resets[ used - 1 ] == 0 )
			--used;
		if( split_count == 0 && used <= 1 )
			return 0;

		std::size_t count{ };
		for( std::size_t segment = 0; segment < used && count < capacity; ++segment ) {
			if( counts.m_resets[ segment ] == 0 )
				continue;

			reset_row_t& row = rows[ count++ ];
			if( segment < split_count )
				copy_text( row.m_name, splits[ segment ].m_name );
			else if( segment == split_count && split_count > 0 )
				copy_text( row.m_name, "End" );
			else
				std::snprintf( row.m_name, sizeof( row.m_name ), "Segment %u", static_cast< unsigned >( segment + 1 ) );
			row.m_count = static_cast< std::int32_t >( counts.m_resets[ segment ] );
		}

		return count;
	}

	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;
		if( counts.m_attempts == 0 ) {
			copy_text( buffer, size, display::missing_text );
			return std::strlen( buffer );
		}

		// "·" is U+00B7.
		const int written = std::snprintf(
		    buffer, size, "%u / %u \xC2\xB7 %u%%", static_cast< unsigned >( counts.m_finished ),
		    static_cast< unsigned >( counts.m_attempts ), static_cast< unsigned >( attempts::finish_rate( counts ) ) );
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept {
		if( seen && !key.m_seen )
			key.m_until = now + hold;
		key.m_seen = seen;

		return seen || now < key.m_until;
	}

	// ---- the HUD ------------------------------------------------------------------

	Hud::~Hud( ) {
		remove( );
	}

	void Hud::push( const char* name ) {
		++m_pushes;
		m_sources.m_ui->dirty( m_model, name );
	}

	bool Hud::install( const hud_sources_t& sources ) {
		if( !sources.m_ui )
			return false;
		remove( );
		m_sources = sources;
		Ui& ui    = *sources.m_ui;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		ui_field_t split_fields[ 13 + pill_field_count ]{
		    { "name", ui_value_t::text, offsetof( split_row_t, m_name ), sizeof( split_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( split_row_t, m_time ), sizeof( split_row_t::m_time ) },
		    { "delta", ui_value_t::text, offsetof( split_row_t, m_delta ), sizeof( split_row_t::m_delta ) },
		    { "target", ui_value_t::toggle, offsetof( split_row_t, m_target ), 0 },
		    { "current", ui_value_t::toggle, offsetof( split_row_t, m_current ), 0 },
		    { "ahead", ui_value_t::toggle, offsetof( split_row_t, m_ahead ), 0 },
		    { "behind", ui_value_t::toggle, offsetof( split_row_t, m_behind ), 0 },
		    { "gold", ui_value_t::toggle, offsetof( split_row_t, m_gold ), 0 },
		    { "partner_delta", ui_value_t::text, offsetof( split_row_t, m_partner_delta ),
		      sizeof( split_row_t::m_partner_delta ) },
		    { "partner", ui_value_t::toggle, offsetof( split_row_t, m_partner ), 0 },
		    { "partner_ahead", ui_value_t::toggle, offsetof( split_row_t, m_partner_ahead ), 0 },
		    { "partner_behind", ui_value_t::toggle, offsetof( split_row_t, m_partner_behind ), 0 },
		    { "flash", ui_value_t::toggle, offsetof( split_row_t, m_flash ), 0 },
		};
		pill_fields( offsetof( split_row_t, m_blue ), offsetof( split_row_t, m_orange ), split_fields + 13 );
		const ui_field_t reset_fields[]{
		    { "name", ui_value_t::text, offsetof( reset_row_t, m_name ), sizeof( reset_row_t::m_name ) },
		    { "count", ui_value_t::integer, offsetof( reset_row_t, m_count ), 0 },
		};
		bool bound =
		    ui.bind_text( m_model, "chamber", m_chamber, sizeof( m_chamber ) ) &&
		    ui.bind_toggle( m_model, "challenge_mode", &m_challenge_mode ) &&
		    ui.bind_text( m_model, "time", m_time, sizeof( m_time ) ) &&
		    ui.bind_text( m_model, "delta", m_delta, sizeof( m_delta ) ) &&
		    ui.bind_toggle( m_model, "delta_ahead", &m_delta_ahead ) &&
		    ui.bind_toggle( m_model, "delta_behind", &m_delta_behind ) &&
		    ui.bind_text( m_model, "partner_delta", m_partner_delta, sizeof( m_partner_delta ) ) &&
		    ui.bind_toggle( m_model, "partner", &m_partner ) &&
		    ui.bind_toggle( m_model, "partner_ahead", &m_partner_ahead ) &&
		    ui.bind_toggle( m_model, "partner_behind", &m_partner_behind ) &&
		    ui.bind_text( m_model, "comparison", m_comparison, sizeof( m_comparison ) ) &&
		    ui.bind_text( m_model, "sum_of_best", m_sum_of_best, sizeof( m_sum_of_best ) ) &&
		    ui.bind_list( m_model, "splits", split_fields, sizeof( split_fields ) / sizeof( split_fields[ 0 ] ),
		                  m_splits.data( ), sizeof( split_row_t ), &m_split_count ) &&
		    ui.bind_toggle( m_model, "player_known", &m_reading_known ) &&
		    ui.bind_integer( m_model, "speed", &m_speed ) && ui.bind_integer( m_model, "horizontal", &m_horizontal ) &&
		    ui.bind_integer( m_model, "vertical", &m_vertical ) && ui.bind_integer( m_model, "fill", &m_fill ) &&
		    ui.bind_integer( m_model, "attempt", &m_attempt ) &&
		    ui.bind_text( m_model, "session_best", m_session_best, sizeof( m_session_best ) ) &&
		    ui.bind_text( m_model, "finished", m_finished, sizeof( m_finished ) ) &&
		    ui.bind_integer( m_model, "resets", &m_resets ) &&
		    ui.bind_list( m_model, "reset_rows", reset_fields, sizeof( reset_fields ) / sizeof( reset_fields[ 0 ] ),
		                  m_reset_rows.data( ), sizeof( reset_row_t ), &m_reset_row_count ) &&
		    ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		    ui.bind_text( m_model, "status_level", m_status_level, sizeof( m_status_level ) ) &&
		    ui.bind_toggle( m_model, "recording", &m_recording ) &&
		    ui.bind_toggle( m_model, "partner_column", &m_partner_column ) &&
		    ui.bind_toggle( m_model, "partner_orange", &m_partner_orange ) &&
		    ui.bind_toggle( m_model, "connection_sample", &m_connection_sample );
		for( std::size_t index = 0; index < m_keys.size( ); ++index ) {
			bool* key = &m_keys[ index ];
			bound     = bound && ui.bind_toggle( m_model, key_names[ index ], key );
		}

		// each element's own options, bound before the registry hands them
		// over: one row, <id>_view, with them by their ids, so a document
		// reads them as view.splits. the common ones (size, opacity,
		// background) are the registry's to apply through the UI.
		for( std::size_t element = 0; element < element_count; ++element ) {
			const hud_element_t& info = built_in[ element ].m_element;
			m_views[ element ]        = default_values( { info.m_options, info.m_option_count } );
			m_view_names[ element ]   = info.m_id + "_view";

			std::array< ui_field_t, max_element_options > fields{ };
			for( std::size_t option = 0; option < info.m_option_count; ++option )
				fields[ option ] = { info.m_options[ option ].m_id, ui_value_t::integer,
				                     ( common_option_count + option ) * sizeof( std::int32_t ), 0 };
			bound = bound &&
			        ui.bind_list( m_model, m_view_names[ element ].c_str( ), fields.data( ), info.m_option_count,
			                      &m_views[ element ], sizeof( option_values_t ), &m_view_rows );
		}

		// the readouts' axes, formatted when they first show.
		m_readouts      = { };
		m_reading_known = false;
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			for( std::size_t axis = 0; axis < readout_axes; ++axis ) {
				readout_axis_t& shown = m_readouts[ readout ][ axis ];
				bound                 = bound &&
				        ui.bind_text( m_model, readout_names[ readout ][ axis ], shown.m_text, sizeof( shown.m_text ) );
			}
			ui_field_t widths[ readout_axes ]{ };
			for( std::size_t axis = 0; axis < readout_axes; ++axis )
				widths[ axis ] = { readout_axis_ids[ readout ][ axis ], ui_value_t::integer,
				                   width_offset( axis, sizeof( readout_axis_t ), offsetof( readout_axis_t, m_fit ) ),
				                   0 };
			bound = bound && ui.bind_list( m_model, readout_width_lists[ readout ], widths, readout_axes,
			                               &m_readouts[ readout ], sizeof( readout_t ), &m_view_rows );
		}

		// the performance overlay's numbers and graphs, worked out while it shows.
		m_performance.clear( );
		m_performance_live = false;
		for( std::size_t graph = 0; graph < perf_graph_count; ++graph )
			bound = bound &&
			        ui.bind_text( m_model, performance_graph_names[ graph ],
			                      m_performance.graph( static_cast< perf_value_t >( perf_number_count + graph ) ),
			                      max_graph_columns + 1 );
		std::array< ui_field_t, 2 * perf_number_count + 2 > performance_fields{ };
		std::size_t                                         performance_field_count{ };
		for( std::size_t value = 0; value < perf_number_count; ++value ) {
			const std::size_t number = offsetof( perf_row_t, m_numbers ) + value * sizeof( readout_axis_t );
			performance_fields[ performance_field_count++ ] = { performance_ids[ value ], ui_value_t::text,
			                                                    number + offsetof( readout_axis_t, m_text ),
			                                                    sizeof( readout_axis_t::m_text ) };
			if( performance_width_ids[ value ] )
				performance_fields[ performance_field_count++ ] = {
				    performance_width_ids[ value ], ui_value_t::integer,
				    number + offsetof( readout_axis_t, m_fit ) + offsetof( fit_t, m_width ), 0 };
		}
		performance_fields[ performance_field_count++ ] = { "to_screen", ui_value_t::toggle,
		                                                    offsetof( perf_row_t, m_to_screen ), 0 };
		performance_fields[ performance_field_count++ ] = { "render_known", ui_value_t::toggle,
		                                                    offsetof( perf_row_t, m_render_known ), 0 };
		bound        = bound && ui.bind_list( m_model, "perf", performance_fields.data( ), performance_field_count,
		                                      &m_performance.row( ), sizeof( perf_row_t ), &m_view_rows );
		m_speed_fits = { };
		m_narrow_at  = 0.0;
		ui_field_t speed_widths[ 3 ]{ };
		for( std::size_t value = 0; value < 3; ++value )
			speed_widths[ value ] = { speed_width_ids[ value ], ui_value_t::integer,
			                          width_offset( value, sizeof( fit_t ), 0 ), 0 };
		bound = bound && ui.bind_list( m_model, "speed_widths", speed_widths, 3, m_speed_fits.data( ),
		                               sizeof( m_speed_fits ), &m_view_rows );

		// the movement stats, followed while they show: one row, so both
		// elements take one of the model's values.
		m_jumps.clear( );
		m_movement      = { };
		m_movement_live = false;
		const auto text = [ & ]( const char* name, std::size_t offset ) {
			return ui_field_t{ name, ui_value_t::text, offset + offsetof( readout_axis_t, m_text ),
			                   sizeof( readout_axis_t::m_text ) };
		};
		const auto width = [ & ]( const char* name, std::size_t offset ) {
			return ui_field_t{ name, ui_value_t::integer,
			                   offset + offsetof( readout_axis_t, m_fit ) + offsetof( fit_t, m_width ), 0 };
		};
		const std::size_t jump = offsetof( movement_view_t, m_jump );
		const ui_field_t  movement_fields[]{
            text( "gain", jump ),
            text( "takeoff", jump + sizeof( readout_axis_t ) ),
            text( "distance", jump + 2 * sizeof( readout_axis_t ) ),
            text( "height", jump + 3 * sizeof( readout_axis_t ) ),
            text( "sync", offsetof( movement_view_t, m_sync ) ),
            width( "gain_width", jump ),
            width( "takeoff_width", jump + sizeof( readout_axis_t ) ),
            width( "distance_width", jump + 2 * sizeof( readout_axis_t ) ),
            width( "height_width", jump + 3 * sizeof( readout_axis_t ) ),
            width( "sync_width", offsetof( movement_view_t, m_sync ) ),
            { "gain_up", ui_value_t::toggle, offsetof( movement_view_t, m_gain_up ), 0 },
            { "gain_down", ui_value_t::toggle, offsetof( movement_view_t, m_gain_down ), 0 },
            { "jumped", ui_value_t::toggle, offsetof( movement_view_t, m_jumped ), 0 },
        };
		static_assert( jump_value_count == 4, "a field per jump value" );
		bound = bound && ui.bind_list( m_model, "movement", movement_fields,
		                               sizeof( movement_fields ) / sizeof( movement_fields[ 0 ] ), &m_movement,
		                               sizeof( movement_view_t ), &m_movement_rows );

		// the coop connection, read while it shows in coop: one row as well.
		m_connection.clear( );
		m_connection_live = false;
		const ui_field_t connection_fields[]{
		    { "status", ui_value_t::text, offsetof( connection_view_t, m_status ),
		      sizeof( connection_view_t::m_status ) },
		    text( "ping", offsetof( connection_view_t, m_ping ) ),
		    text( "loss", offsetof( connection_view_t, m_loss ) ),
		    text( "choke", offsetof( connection_view_t, m_choke ) ),
		    width( "ping_width", offsetof( connection_view_t, m_ping ) ),
		    width( "loss_width", offsetof( connection_view_t, m_loss ) ),
		    width( "choke_width", offsetof( connection_view_t, m_choke ) ),
		    { "warning", ui_value_t::toggle, offsetof( connection_view_t, m_warning ), 0 },
		    { "ping_high", ui_value_t::toggle, offsetof( connection_view_t, m_ping_high ), 0 },
		    { "loss_high", ui_value_t::toggle, offsetof( connection_view_t, m_loss_high ), 0 },
		    { "choke_high", ui_value_t::toggle, offsetof( connection_view_t, m_choke_high ), 0 },
		};
		bound = bound && ui.bind_list( m_model, "connection", connection_fields,
		                               sizeof( connection_fields ) / sizeof( connection_fields[ 0 ] ),
		                               &m_connection.view( ), sizeof( connection_view_t ), &m_connection_rows );

		// the built-in elements' older values move in with one write.
		m_registry.install( ui, sources.m_config, sources.m_user_data );
		m_registry.hold_writes( true );
		m_readout_index.fill( static_cast< std::size_t >( -1 ) );
		m_performance_index = static_cast< std::size_t >( -1 );
		m_jump_index        = static_cast< std::size_t >( -1 );
		m_sync_index        = static_cast< std::size_t >( -1 );
		m_connection_index  = static_cast< std::size_t >( -1 );
		m_inputs_index      = static_cast< std::size_t >( -1 );
		m_speed_index       = static_cast< std::size_t >( -1 );
		for( std::size_t element = 0; element < element_count; ++element ) {
			hud_element_t shown   = built_in[ element ].m_element;
			shown.m_apply         = &on_options;
			shown.m_apply_context = this;
			const bool added      = m_registry.add( shown, &built_in[ element ].m_old );
			if( added && element >= first_readout && element < performance_element )
				m_readout_index[ element - first_readout ] = m_registry.count( ) - 1;
			if( added && element == performance_element )
				m_performance_index = m_registry.count( ) - 1;
			if( added && element == jump_element )
				m_jump_index = m_registry.count( ) - 1;
			if( added && element == sync_element )
				m_sync_index = m_registry.count( ) - 1;
			if( added && element == connection_element )
				m_connection_index = m_registry.count( ) - 1;
			if( added && element == inputs_element )
				m_inputs_index = m_registry.count( ) - 1;
			if( added && element == speed_element )
				m_speed_index = m_registry.count( ) - 1;
			bound = added && bound;
		}

		// held hidden until a frame shows coop.
		m_registry.hold( connection_id, true );
		m_connection_held = true;

		// the mode's layout: the elements added later (the fullgame timer's,
		// mods') take their place in it as they come.
		m_clock  = 0.0;
		m_layout = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run, m_challenge_mode );
		m_registry.select( m_layout, m_clock, false );
		hold_chamber( );

		// the inputs element's shortest press is its own option now;
		// while the older values move in, a value from the old setting moves
		// into every layout that has the option's default.
		m_holds = { };
		if( m_registry.migrating( ) )
			move_inputs_hold( *sources.m_config );
		m_registry.hold_writes( false );

		if( Events* events = sources.m_events ) {
			events->add_listener< frame_event_t >( &on_frame, this );
			events->add_listener< level_start_event_t >( &on_level_start, this );
			events->add_listener< mode_changed_event_t >( &on_mode, this );
		}

		// hidden until a map runs.
		m_visible = false;
		ui.set_hud_visible( false );
		m_first = true;
		return bound;
	}

	void Hud::remove( ) {
		stop_performance( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		m_registry.remove( );
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		m_model   = invalid_model;
		m_sources = { };
		m_preview = false;
	}

	void Hud::move_inputs_hold( Config& config ) {
		const setting_id_t old =
		    old_setting( config, { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown",
		                           "Moved to the Inputs element's options in the HUD editor.", setting_type_t::integer,
		                           static_cast< double >( default_input_hold_ms ), 0.0, 1000.0, nullptr } );
		if( old == invalid_setting || config.integer( old ) == default_input_hold_ms ||
		    m_inputs_index >= m_registry.count( ) )
			return;

		const option_table_t table = m_registry.options( m_inputs_index );
		const option_t*      hold  = table.at( inputs_hold );
		if( !hold )
			return;
		const std::int32_t value = nearest_value( *hold, config.integer( old ) );
		for( std::size_t layout = 0; layout < layout_count; ++layout ) {
			option_values_t values = m_registry.values( m_inputs_index, static_cast< layout_id_t >( layout ) );
			if( values[ inputs_hold ] != default_input_hold_ms )
				continue;
			values[ inputs_hold ] = value;
			m_registry.set_values( m_inputs_index, static_cast< layout_id_t >( layout ), values );
		}
		m_registry.moved( old );
	}

	void Hud::refresh_attempts( ) {
		const attempts::SessionStats* session = m_sources.m_attempts;
		if( session )
			m_attempts_revision = session->revision( );
		if( !m_sources.m_timer || !m_sources.m_timer->map( )[ 0 ] )
			return;

		// the attempt number counts every attempt in this chamber, and the
		// PB's splits name the segments.
		const char*                             map = m_sources.m_timer->map( );
		std::array< split_t, max_store_splits > splits{ };
		std::size_t                             split_count{ };
		if( Store* store = m_sources.m_store ) {
			chamber_stats_t stats{ };
			store->chamber( map, timer::cm_category, stats );
			m_attempt   = static_cast< std::int32_t >( stats.m_attempts ) + 1;
			split_count = store->pb_splits( map, timer::cm_category, splits.data( ), splits.size( ) );
		}

		// this session in the current mode; practice never mixes into run.
		const attempts::chamber_session_t  none{ };
		const attempts::chamber_session_t* found   = session ? session->chamber( map, m_practice_mode ) : nullptr;
		const attempts::chamber_session_t& chamber = found ? *found : none;
		display::format_time( chamber.m_best_ticks, m_session_best, sizeof( m_session_best ),
		                      m_sources.m_timer->interval_per_tick( ) );
		format_finished( chamber.m_counts, m_finished, sizeof( m_finished ) );
		m_resets          = static_cast< std::int32_t >( chamber.m_counts.m_attempts - chamber.m_counts.m_finished );
		m_reset_row_count = hud::reset_rows( chamber.m_counts, splits.data( ), split_count, m_reset_rows.data( ),
		                                     m_reset_rows.size( ) );
		if( m_model != invalid_model ) {
			push( "attempt" );
			push( "session_best" );
			push( "finished" );
			push( "resets" );
			push( "reset_rows" );
		}
	}

	void Hud::set_badge( const char* text, run_mode::badge_level_t level ) {
		if( !text )
			return;

		copy_text( m_badge, text );
		m_badge_level = level;
		show_status( );
	}

	// the chip as shown: the badge, or "Demo" while one plays.
	void Hud::show_status( ) {
		const char* text  = m_playback ? "Demo" : m_badge;
		const char* level = run_mode::level_class( m_playback ? run_mode::badge_level_t::practice : m_badge_level );
		if( std::strcmp( level, m_status_level ) == 0 && std::strcmp( text, m_status ) == 0 )
			return;

		copy_text( m_status, text );
		copy_text( m_status_level, level );
		if( m_model != invalid_model ) {
			push( "status" );
			push( "status_level" );
		}
	}

	void Hud::update_splits( ) {
		const timer::Timer& timer         = *m_sources.m_timer;
		const split_t*      compare       = timer.compare_splits( );
		const std::size_t   compare_count = timer.compare_split_count( );
		const float         interval      = timer.interval_per_tick( );
		const bool          running       = timer.state( ) == timer::timer_state_t::running;
		// after a restart, the last attempt's splits are no hits of this one.
		const std::size_t live_count = m_hits_stale ? 0 : timer.checkpoint_count( );

		const char*       rules[ max_splits ];
		const std::size_t rule_count = m_sources.m_triggers ? m_sources.m_triggers->split_names( rules, max_splits )
		                                                    : 0;

		// a coop checkpoint's players, each against the same player in the
		// comparison; a row of one player's only is named without
		// its colour, which its pill shows.
		const auto players = [ & ]( const char* name, split_row_t& out ) {
			timer::row_players_t row{ };
			timer.players( name, row );
			if( m_hits_stale ) {
				for( timer::player_pill_t& pill : row.m_players ) {
					pill.m_ticks = no_time;
					pill.m_gold  = false;
				}
			}
			copy_text( out.m_name, row.m_name );
			pill_view( row.m_players[ 0 ], out.m_blue, interval );
			pill_view( row.m_players[ 1 ], out.m_orange, interval );
		};

		// a comparison known by its final time only (a WR) has no split times.
		const bool compare_timed = std::any_of( compare, compare + compare_count,
		                                        []( const split_t& split ) { return split.m_ticks != no_time; } );

		// one row: a split this attempt reached (live) or one ahead, against
		// the comparison's split of the same name (reference). a row the
		// comparison never reached, for either player, shows only once this
		// attempt reaches it.
		std::size_t count   = 0;
		bool        current = false;
		const auto  row     = [ & ]( const char* name, const timer::live_split_t* live, std::size_t live_index,
                                const split_t* reference ) {
            if( count == max_splits )
                return;
            split_row_t& out = m_rows[ count ];
            out              = { };
            players( name, out );
            // a trigger set's split the comparison lacks is in its route without a time.
            const bool timed    = reference && reference->m_ticks != no_time;
            const bool reached  = live || out.m_blue.m_reached || out.m_orange.m_reached;
            const bool compared = timed || out.m_blue.m_compared || out.m_orange.m_compared;
            if( !split_row_shown( reached, compared, compare_timed ) )
                return;

            ++count;
            if( !live ) {
                // the comparison's time is the target, in the time column; the
                // delta waits for the split.
                out.m_current = running && !current;
                current       = current || out.m_current;
                out.m_target  = timed;
                display::format_time( timed ? reference->m_ticks : no_time, out.m_time, sizeof( out.m_time ),
                                      interval );
                return;
            }

            // missing where the comparison has no time (the WR has no splits).
            timer::format_time( live->m_split.m_ticks, out.m_time, sizeof( out.m_time ), interval );
            out.m_gold  = live->m_new_gold;
            out.m_flash = m_flashing && live_index == m_flash_split;
            std::int64_t centiseconds{ };
            if( reference &&
                timer::delta_centiseconds( live->m_split.m_ticks, reference->m_ticks, centiseconds, interval ) ) {
                timer::format_delta_centiseconds( centiseconds, out.m_delta, sizeof( out.m_delta ) );
                out.m_ahead  = centiseconds < 0;
                out.m_behind = centiseconds > 0;
            } else
                copy_text( out.m_delta, display::missing_text );

            const std::size_t delta_size = sizeof( out.m_partner_delta );
            partner_values( m_sources.m_link, timer, checkpoint_hit( timer, name ), out.m_partner_delta, delta_size,
			                     out.m_partner, out.m_partner_ahead, out.m_partner_behind );
		};
		const auto live_index = [ & ]( const char* name ) {
			std::size_t index = 0;
			while( index < live_count && std::strcmp( timer.checkpoints( )[ index ].m_split.m_name, name ) != 0 )
				++index;
			return index;
		};

		// the map's split triggers from its load, hit or not; a split that
		// isn't in the set (a mod's) follows them.
		std::array< split_t, max_splits > names{ };
		std::array< split_t, max_splits > route{ };
		for( std::size_t index = 0; index < rule_count; ++index )
			copy_text( names[ index ].m_name, rules[ index ] );
		const std::size_t route_count = fold_checkpoints( names.data( ), rule_count, route.data( ), route.size( ) );
		for( std::size_t index = 0; index < route_count; ++index ) {
			const char*       name = route[ index ].m_name;
			const std::size_t live = live_index( name );
			row( name, live < live_count ? &timer.checkpoints( )[ live ] : nullptr, live,
			     timer::find_split( compare, compare_count, name ) );
		}
		for( std::size_t index = 0; index < live_count; ++index ) {
			const timer::live_split_t& live = timer.checkpoints( )[ index ];
			if( !timer::find_split( route.data( ), route_count, live.m_split.m_name ) )
				row( live.m_split.m_name, &live, index,
				     timer::find_split( compare, compare_count, live.m_split.m_name ) );
		}

		// without a set: the comparison's splits past this attempt's.
		for( std::size_t index = live_count; route_count == 0 && index < compare_count; ++index )
			row( compare[ index ].m_name, nullptr, 0, &compare[ index ] );

		m_row_count = count;
		show_splits( );
	}

	std::size_t Hud::decimals( ) const noexcept {
		return static_cast< std::size_t >( m_views[ timer_element ][ timer_decimals ] ) + 1;
	}

	void Hud::trim_into( char* shown, std::size_t size, const char* full ) const noexcept {
		copy_text( shown, size, full );
		trim_decimals( shown, decimals( ) );
	}

	void Hud::show_splits( ) {
		// the row to keep in view: the next to reach, else the first not
		// reached (before a run), else the end.
		std::size_t focus = 0;
		while( focus < m_row_count && !m_rows[ focus ].m_current )
			++focus;
		if( focus == m_row_count ) {
			focus = 0;
			while( focus < m_row_count && m_rows[ focus ].m_delta[ 0 ] != '\0' )
				++focus;
		}

		const std::size_t shown = std::min( m_row_count,
		                                    static_cast< std::size_t >( m_views[ timer_element ][ timer_splits ] ) );
		const std::size_t first = split_window( m_row_count, focus, shown );
		const std::size_t keep  = decimals( );
		for( std::size_t index = 0; index < shown; ++index ) {
			split_row_t& row = m_splits[ index ];
			row              = m_rows[ first + index ];
			trim_decimals( row.m_time, keep );
			trim_decimals( row.m_delta, keep );
			trim_decimals( row.m_partner_delta, keep );
			trim_decimals( row.m_blue.m_text, keep );
			trim_decimals( row.m_orange.m_text, keep );
		}
		m_split_count = shown;
		push( "splits" );

		// the partner's column shows while any split has their delta, unless
		// the players' pills show: they hold the partner's delta already, and
		// the panel keeps its solo width.
		bool partner = false;
		bool pills   = false;
		for( std::size_t index = 0; index < m_row_count; ++index ) {
			partner = partner || m_rows[ index ].m_partner;
			pills   = pills || m_rows[ index ].m_blue.m_shown || m_rows[ index ].m_orange.m_shown;
		}
		partner = partner && !pills;
		if( partner != m_partner_column ) {
			m_partner_column = partner;
			push( "partner_column" );
			push( "partner_orange" );
		}
	}

	void Hud::show_timer( ) {
		show_splits( );
		trim_into( m_time, sizeof( m_time ), m_time_full );
		trim_into( m_delta, sizeof( m_delta ), m_delta_full );
		trim_into( m_partner_delta, sizeof( m_partner_delta ), m_partner_delta_full );
		trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
		push( "time" );
		push( "delta" );
		push( "partner_delta" );
		push( "sum_of_best" );
	}

	const option_values_t* Hud::view( const char* id ) const noexcept {
		for( std::size_t element = 0; id && element < element_count; ++element ) {
			if( built_in[ element ].m_element.m_id == id )
				return &m_views[ element ];
		}

		return nullptr;
	}

	void Hud::on_options( void* context, const char* id, const option_values_t& values ) {
		auto*                  hud   = static_cast< Hud* >( context );
		const option_values_t* found = hud->view( id );
		const std::size_t element = found ? static_cast< std::size_t >( found - hud->m_views.data( ) ) : element_count;
		if( element == element_count || hud->m_model == invalid_model )
			return;

		// the element's own options; pushed only when one changed.
		option_values_t&      view = hud->m_views[ element ];
		const option_values_t before{ view };
		const std::size_t     own = built_in[ element ].m_element.m_option_count;
		for( std::size_t option = common_option_count; option < common_option_count + own; ++option )
			view[ option ] = values[ option ];
		if( before == view )
			return;

		hud->push( hud->m_view_names[ element ].c_str( ) );

		// what the HUD itself works out from them: the timer's decimals and
		// splits shown (the next frame works the comparison out again), the
		// speed meter's fill.
		if( element == timer_element &&
		    ( before[ timer_splits ] != view[ timer_splits ] || before[ timer_decimals ] != view[ timer_decimals ] ) ) {
			hud->show_timer( );
			hud->m_last_split_count = static_cast< std::size_t >( -1 );
		}
		if( element == speed_element && before[ speed_meter_full ] != view[ speed_meter_full ] ) {
			hud->m_fill = meter_fill( hud->m_speed, static_cast< float >( view[ speed_meter_full ] ) );
			hud->push( "fill" );
		}

		// the performance overlay: a part turned on, or a graph's length or
		// top changed, shows at once; the editor's preview shows every part.
		if( element == performance_element ) {
			hud->push_performance( hud->m_performance.refresh( performance_view( view ), hud->m_preview ) );
			return;
		}

		// a readout: its axes again at its decimal places, at the next frame
		// it shows; at once in the editor's preview, where no frame does.
		if( element >= first_readout && element < performance_element ) {
			const std::size_t readout = element - first_readout;
			// the position's point too, its eye read at once.
			const bool point = readout == position_readout &&
			                   before[ position_point_option ] != view[ position_point_option ];
			if( before[ readout_decimals_option ] != view[ readout_decimals_option ] || point ) {
				for( readout_axis_t& axis : hud->m_readouts[ readout ] )
					axis.m_steps = stale_reading;
			}
			if( point && view[ position_point_option ] == point_eye )
				hud->read_eye( );
			if( hud->m_preview )
				hud->show_readout( readout, true );
		}
	}

	void Hud::push_performance( std::uint32_t changed ) {
		for( std::size_t graph = 0; changed && graph < perf_graph_count; ++graph ) {
			if( changed & perf_bit( static_cast< perf_value_t >( perf_number_count + graph ) ) )
				push( performance_graph_names[ graph ] );
		}
		// the numbers are one row: any of them, or a width, pushes it.
		if( m_performance.take_widths( ) || ( changed & ( perf_bit( perf_value_t::frame_graph ) - 1 ) ) )
			push( "perf" );
	}

	void Hud::note_widths( ) {
		m_narrow_at = 0.0;
		for( const readout_t& readout : m_readouts ) {
			for( const readout_axis_t& axis : readout )
				m_narrow_at = next_narrowing( m_narrow_at, axis.m_fit );
		}
		for( const readout_axis_t& value : m_movement.m_jump )
			m_narrow_at = next_narrowing( m_narrow_at, value.m_fit );
		m_narrow_at                   = next_narrowing( m_narrow_at, m_movement.m_sync.m_fit );
		const connection_view_t& link = m_connection.view( );
		for( const readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			m_narrow_at = next_narrowing( m_narrow_at, value->m_fit );
		for( const fit_t& fit : m_speed_fits )
			m_narrow_at = next_narrowing( m_narrow_at, fit );
	}

	void Hud::settle_widths( ) {
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			bool narrowed = false;
			for( readout_axis_t& axis : m_readouts[ readout ] )
				narrowed = settle_fit( axis.m_fit, m_clock ) || narrowed;
			if( narrowed )
				push( readout_width_lists[ readout ] );
		}
		bool movement = settle_fit( m_movement.m_sync.m_fit, m_clock );
		for( readout_axis_t& value : m_movement.m_jump )
			movement = settle_fit( value.m_fit, m_clock ) || movement;
		if( movement )
			push( "movement" );
		connection_view_t& link       = m_connection.view( );
		bool               connection = false;
		for( readout_axis_t* value : { &link.m_ping, &link.m_loss, &link.m_choke } )
			connection = settle_fit( value->m_fit, m_clock ) || connection;
		if( connection )
			push( "connection" );
		bool speed = false;
		for( fit_t& fit : m_speed_fits )
			speed = settle_fit( fit, m_clock ) || speed;
		if( speed )
			push( "speed_widths" );
		note_widths( );
	}

	void Hud::update_performance( float frame_time ) {
		const perf_view_t view = performance_view( m_views[ performance_element ] );
		if( !m_performance_live ) {
			m_performance.clear( );
			m_performance_live = true;
			push_performance( m_performance.refresh( view, m_preview ) );
		}
		measure_latency( view.m_delay != 0 || view.m_delay_graph, view.m_render );
		push_performance( m_performance.frame( frame_time, view, m_preview ) );
	}

	void Hud::stop_performance( ) {
		m_performance_live = false;
		measure_latency( false, false );
	}

	void Hud::measure_latency( bool delay, bool render ) {
		// nothing at all while no latency shows: the source is told
		// once that it stops, and times nothing after.
		const bool on = delay || render;
		if( !m_sources.m_latency || ( !on && !m_latency_on ) )
			return;

		m_latency_on = on;
		latency_reading_t readings[ max_latency_readings ];
		const std::size_t count = m_sources.m_latency( m_sources.m_latency_context, delay, render, readings,
		                                               max_latency_readings );
		for( std::size_t index = 0; index < count; ++index )
			m_performance.add_latency( readings[ index ] );
	}

	void Hud::push_movement( bool force, bool sample ) {
		const bool    landed = m_jumps.landed( );
		const jump_t* jump   = landed ? &m_jumps.last( ) : sample ? &sample_jump : nullptr;
		if( show_movement( m_movement, jump, landed || !sample ? sync_percent( m_jumps.sync( ) ) : sample_sync, force,
		                   m_clock ) ) {
			push( "movement" );
			m_widths_moved = true;
		}
	}

	void Hud::update_movement( const player_state_t& player, std::int32_t tick ) {
		// nothing at all unless an element shows (in Practice: the practice
		// layout alone shows them); they start afresh each time they come on.
		const bool shown = m_practice_mode &&
		                   ( m_registry.visible( m_jump_index ) || m_registry.visible( m_sync_index ) );
		if( !shown ) {
			m_movement_live = false;
			return;
		}

		const bool start = !m_movement_live;
		if( start )
			m_jumps.clear( );
		m_movement_live = true;
		if( m_jumps.sample( player, tick ) || start )
			push_movement( start, false );
	}

	void Hud::update_connection( const game_state_t& state ) {
		const auto hold = [ this ]( bool held ) {
			if( held != m_connection_held ) {
				m_connection_held = held;
				m_registry.hold( connection_id, held );
			}
		};

		// outside coop, and in a demo of it, the element is held hidden and nothing is read.
		const bool coop = state.m_coop_role != coop_role_t::none && !state.m_demo_playback && m_sources.m_connection;
		if( !coop )
			hold( true );
		if( !coop || !m_registry.visible( m_connection_index ) ) {
			m_connection_live = false;
			return;
		}

		// it starts afresh each time it comes on, then reads now and then.
		const bool start = !m_connection_live;
		if( start )
			m_connection.clear( );
		m_connection_live = true;
		if( !start && !m_connection.due( m_clock ) )
			return;

		// split screen has no channel to the partner to report: held
		// hidden there, and shown again once a reading has one.
		const coop_connection_t connection = m_sources.m_connection( m_sources.m_connection_context );
		hold( connection.m_link == coop_link_t::local );
		if( m_connection.show( connection, m_clock, start ) ) {
			push( "connection" );
			m_widths_moved = true;
		}
	}

	void Hud::show_readout( std::size_t readout, bool force ) {
		const option_values_t& view     = m_views[ first_readout + readout ];
		const std::size_t      decimals = shown_decimals( static_cast< std::size_t >( view[ readout_decimals_option ] ),
                                                     m_practice_mode ? run_mode_t::practice : run_mode_t::run );
		vector_t               value    = m_readings[ readout ];
		bool                   known    = m_reading_known;
		// the position's eye: its origin plus the view offset, when known.
		if( readout == position_readout && view[ position_point_option ] == point_eye ) {
			value = { value.m_x + m_view_offset.m_x, value.m_y + m_view_offset.m_y, value.m_z + m_view_offset.m_z };
			known = known && m_eye_known;
		}
		const float axes[ readout_axes ]{ value.m_x, value.m_y, value.m_z };
		for( std::size_t axis = 0; axis < readout_axes; ++axis ) {
			if( !force && view[ readout_axis_option + axis ] == 0 )
				continue;
			// a value read afresh (an option changed) takes its width at once.
			readout_axis_t& shown = m_readouts[ readout ][ axis ];
			const bool      fresh = force || shown.m_steps == stale_reading;
			if( !read_axis( shown, axes[ axis ], known, decimals, force ) )
				continue;
			push( readout_names[ readout ][ axis ] );
			if( fit_axis( shown, m_clock, fresh ) )
				push( readout_width_lists[ readout ] );
			m_widths_moved = true;
		}
	}

	void Hud::read_eye( ) {
		m_eye_known = m_sources.m_view_offset &&
		              m_sources.m_view_offset( m_sources.m_view_offset_context, m_view_offset );
	}

	void Hud::format_splits( char* line, std::size_t size ) const noexcept {
		if( !line || size == 0 )
			return;

		line[ 0 ]        = '\0';
		std::size_t used = 0;
		for( std::size_t index = 0; index < m_split_count && used < size; ++index ) {
			const split_row_t& row     = m_splits[ index ];
			const bool         reached = row.m_delta[ 0 ] != '\0';
			const int written = std::snprintf( line + used, size - used, "%s%s %s%s", index ? ", " : "", row.m_name,
			                                   reached ? "x" : "-", row.m_current ? "*" : "" );
			if( written < 0 )
				break;
			used += static_cast< std::size_t >( written );
		}
	}

	void Hud::update_timer( ) {
		const timer::Timer& timer = *m_sources.m_timer;

		// splits, a state change or a new comparison (or a map change) work
		// the splits out again; the ticks alone never do. the partner's PB
		// comes with the run's start and splits, but the host may learn it
		// from the guest's setting only later.
		const auto          timer_state    = static_cast< std::int32_t >( timer.state( ) );
		const std::int32_t  partner_pb     = m_sources.m_link ? m_sources.m_link->partner_pb_ticks( ) : no_time;
		const std::uint32_t route_revision = m_sources.m_triggers ? m_sources.m_triggers->revision( ) : 0;
		if( timer.state( ) == timer::timer_state_t::running || timer.watching( ) )
			m_hits_stale = false;
		// a gold's highlight ends with its animation; still, this is one branch.
		if( m_flashing && m_clock >= m_flash_until ) {
			m_flashing         = false;
			m_last_split_count = static_cast< std::size_t >( -1 );
		}
		if( timer.split_count( ) != m_last_split_count || timer_state != m_last_timer_state ||
		    partner_pb != m_last_partner_pb || timer.revision( ) != m_last_timer_revision ||
		    route_revision != m_last_route_revision ) {
			// a split just reached that set a gold lights its row up;
			// a restart takes the lit one away.
			const std::size_t reached = m_last_checkpoint_count;
			const bool        flash   = m_last_split_count != static_cast< std::size_t >( -1 ) && !m_hits_stale &&
			                   m_views[ timer_element ][ timer_gold_flash ] != 0;
			m_flashing = m_flashing && m_flash_split < timer.checkpoint_count( );
			for( std::size_t index = reached; flash && index < timer.checkpoint_count( ); ++index ) {
				if( !timer.checkpoints( )[ index ].m_new_gold )
					continue;

				m_flashing    = true;
				m_flash_split = index;
				m_flash_until = m_clock + gold_flash_seconds;
			}
			m_last_route_revision   = route_revision;
			m_last_split_count      = timer.split_count( );
			m_last_checkpoint_count = timer.checkpoint_count( );
			m_last_timer_state      = timer_state;
			m_last_partner_pb       = partner_pb;
			m_last_timer_revision   = timer.revision( );
			update_splits( );

			// the sum of best with this attempt's golds.
			display::format_time( timer.chamber_sum_of_best( ), m_sum_of_best_full, sizeof( m_sum_of_best_full ),
			                      timer.interval_per_tick( ) );
			trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
			push( "sum_of_best" );

			// the pace: a finished attempt's time against the comparison's
			// final time, else the last split's delta against the comparison.
			const bool                 finished = timer.state( ) == timer::timer_state_t::finished;
			const timer::live_split_t* last     = timer.checkpoint_count( ) && !m_hits_stale
			                                          ? &timer.checkpoints( )[ timer.checkpoint_count( ) - 1 ]
			                                          : nullptr;
			const split_t* compare = last ? timer::find_split( timer.compare_splits( ), timer.compare_split_count( ),
			                                                   last->m_split.m_name )
			                              : nullptr;
			std::int64_t   centiseconds{ };
			m_delta_full[ 0 ] = '\0';
			m_delta_ahead = m_delta_behind = false;
			const bool known = finished ? timer::delta_centiseconds( timer.ticks( ), timer.compare_ticks( ),
			                                                         centiseconds, timer.interval_per_tick( ) )
			                            : last && compare &&
			                                  timer::delta_centiseconds( last->m_split.m_ticks, compare->m_ticks,
			                                                             centiseconds, timer.interval_per_tick( ) );
			if( known ) {
				timer::format_delta_centiseconds( centiseconds, m_delta_full, sizeof( m_delta_full ) );
				m_delta_ahead  = centiseconds < 0;
				m_delta_behind = centiseconds > 0;
			}
			trim_into( m_delta, sizeof( m_delta ), m_delta_full );
			push( "delta" );
			push( "delta_ahead" );
			push( "delta_behind" );

			// what is compared and its final time: "vs AngerySnek (WR) 16.31".
			char target[ 16 ];
			timer::format_time( timer.compare_ticks( ), target, sizeof( target ), timer.interval_per_tick( ) );
			trim_decimals( target, decimals( ) );
			if( timer.compare_ticks( ) == no_time )
				std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s", timer.compare_label( ) );
			else
				std::snprintf( m_comparison, sizeof( m_comparison ), "vs %s %s", timer.compare_label( ), target );
			push( "comparison" );
			m_last_pace = no_time;

			// the partner's pace under it, at the same split; pushed only while
			// shown or just hidden, so without a partner it costs nothing.
			const bool shown = m_partner;
			partner_values( last ? m_sources.m_link : nullptr, timer,
			                last ? checkpoint_hit( timer, last->m_split.m_name ) : 0, m_partner_delta_full,
			                sizeof( m_partner_delta_full ), m_partner, m_partner_ahead, m_partner_behind );
			trim_into( m_partner_delta, sizeof( m_partner_delta ), m_partner_delta_full );
			if( m_partner || shown ) {
				push( "partner_delta" );
				push( "partner" );
				push( "partner_orange" );
				push( "partner_ahead" );
				push( "partner_behind" );
			}
		}

		// against a board run without splits, the pace stands in for the
		// split delta while running: formatted only when it moves.
		const std::int32_t pace = timer.state( ) == timer::timer_state_t::running ? timer.pace( ) : no_time;
		if( pace != no_time && pace != m_last_pace ) {
			m_last_pace = pace;
			timer::format_delta( pace, m_delta_full, sizeof( m_delta_full ), timer.interval_per_tick( ) );
			trim_into( m_delta, sizeof( m_delta ), m_delta_full );
			m_delta_ahead  = pace < 0;
			m_delta_behind = pace > 0;
			push( "delta" );
			push( "delta_ahead" );
			push( "delta_behind" );
		}

		// the time changes every tick while running; formatted only then.
		const std::int32_t ticks = timer.state( ) == timer::timer_state_t::idle ? 0 : timer.ticks( );
		if( ticks != m_last_ticks ) {
			m_last_ticks = ticks;
			timer::format_time( ticks, m_time_full, sizeof( m_time_full ), timer.interval_per_tick( ) );
			trim_into( m_time, sizeof( m_time ), m_time_full );
			push( "time" );
		}
	}

	void Hud::pick_layout( ) {
		const layout_id_t layout = choose_layout( m_practice_mode ? run_mode_t::practice : run_mode_t::run,
		                                          m_challenge_mode );
		if( layout != m_layout ) {
			m_layout = layout;
			if( !m_preview )
				m_registry.select( layout, m_clock, m_visible );
		}
		hold_chamber( );
	}

	// practice has one layout for both, so its challenge mode timer and
	// attempts would stand at zero on a map played out of challenge mode.
	void Hud::hold_chamber( ) {
		const bool held = m_practice_mode && !m_challenge_mode && !m_preview;
		for( const std::size_t element : { timer_element, attempt_element } )
			m_registry.hold( built_in[ element ].m_element.m_id.c_str( ), held );
	}

	void Hud::set_preview( bool preview ) {
		if( preview == m_preview || m_model == invalid_model )
			return;

		m_preview = preview;
		hold_chamber( );
		if( preview ) {
			// what an attempt in progress shows, only where the HUD has nothing.
			m_preview_chamber = m_chamber[ 0 ] == '\0';
			if( m_preview_chamber )
				copy_text( m_chamber, "Chamber" );
			if( m_row_count == 0 ) {
				const split_row_t samples[]{
				    { "Entry", "1.96", "-0.04", false, false, true, false, true, "", false, false, false, false },
				    { "Button", "5.12", "+0.11", false, false, false, true, false, "", false, false, false, false },
				    { "Exit", "9.41", "", true, true, false, false, false, "", false, false, false, false } };
				for( const split_row_t& sample : samples )
					m_rows[ m_row_count++ ] = sample;
				show_splits( );
				copy_text( m_sum_of_best_full, "8.83" );
				trim_into( m_sum_of_best, sizeof( m_sum_of_best ), m_sum_of_best_full );
			}
			if( m_comparison[ 0 ] == '\0' )
				copy_text( m_comparison, "vs PB" );
			if( m_reset_row_count == 0 ) {
				m_reset_rows[ 0 ] = { "Entry", 2 };
				m_reset_rows[ 1 ] = { "Button", 1 };
				m_reset_row_count = 2;
			}
			// the readouts and the performance overlay's parts, hidden ones
			// too: the editor can show them; the position's eye as it is now.
			if( m_views[ first_readout + position_readout ][ position_point_option ] == point_eye )
				read_eye( );
			for( std::size_t readout = 0; readout < readout_count; ++readout )
				show_readout( readout, true );
			push_performance( m_performance.refresh( performance_view( m_views[ performance_element ] ), true ) );
			push_movement( true, true );
			// the coop connection's sample where it shows none of its own.
			// outside coop it shows too, dimmed and saying it is for coop
			// only, so its frame in the editor isn't empty.
			if( !m_connection_live ) {
				m_connection.show( sample_connection, m_clock, true );
				m_connection_sample = m_connection_held;
				if( m_connection_sample ) {
					m_connection.set_status( "Coop only" );
					m_registry.hold( connection_id, false );
				}
				push( "connection" );
				push( "connection_sample" );
			}
			m_sources.m_ui->set_hud_visible( true );
			m_sources.m_ui->dirty_all( m_model );
			return;
		}

		// back to the real values: everything is worked out again at the next frame.
		if( m_preview_chamber )
			m_chamber[ 0 ] = '\0';
		m_preview_chamber = false;
		m_comparison[ 0 ] = '\0';
		copy_text( m_sum_of_best_full, display::missing_text );
		copy_text( m_sum_of_best, display::missing_text );
		m_row_count        = 0;
		m_split_count      = 0;
		m_reset_row_count  = 0;
		m_last_split_count = static_cast< std::size_t >( -1 );
		m_last_timer_state = -1;
		m_last_partner_pb  = no_time;
		m_first            = true;
		refresh_attempts( );
		// the coop connection reads afresh at the next frame it shows, and
		// is held hidden again outside coop.
		m_connection_live = false;
		if( m_connection_sample ) {
			m_connection_sample = false;
			m_registry.hold( connection_id, m_connection_held );
			push( "connection_sample" );
		}
		// the movement stats' own jumps again, or none: they start afresh when next shown.
		if( m_movement_live )
			push_movement( true, false );
		// the mode's layout again, whichever the editor showed last.
		m_registry.select( m_layout, m_clock, false );
		m_sources.m_ui->set_hud_visible( m_visible );
		m_sources.m_ui->dirty_all( m_model );
	}

	void Hud::update( const game_state_t& state, float frame_time ) {
		// hidden by the player while a demo plays: everything shows afresh after.
		if( m_registry.away( ) ) {
			m_first = true;
			return;
		}
		if( m_model == invalid_model )
			return;

		// a layout switch's second half, and a new map's challenge mode flag
		// (set before it loads) picking the layout; the editor's preview too.
		m_clock += frame_time > 0.0f ? frame_time : 0.0f;
		if( m_registry.switching( ) || m_registry.lifting( ) )
			m_registry.tick( m_clock );
		// a watched challenge mode demo shows the challenge mode HUD
		// as the live run did. during playback only the watched run says so:
		// the game's challenge mode flag is the player's own session's, and a
		// fullgame run's demo isn't one.
		const bool watched        = m_sources.m_timer && m_sources.m_timer->watching( );
		const bool challenge_mode = state.m_demo_playback ? watched : state.m_challenge_mode;
		if( challenge_mode != m_challenge_mode ) {
			m_challenge_mode = challenge_mode;
			push( "challenge_mode" );
			pick_layout( );
		}
		// the editor's preview: only the performance overlay goes on, each
		// part of it, since the editor's picker can turn it on at any time.
		if( m_preview ) {
			update_performance( frame_time );
			return;
		}

		// hidden in menus, while loading and while switched off.
		const bool visible = m_enabled.load( std::memory_order_relaxed ) && state.m_map[ 0 ] != '\0' &&
		                     !state.m_loading;
		if( visible != m_visible || m_first ) {
			m_visible = visible;
			m_sources.m_ui->set_hud_visible( visible );
		}
		if( !visible ) {
			m_first           = false;
			m_movement_live   = false;
			m_connection_live = false;
			m_speed_live      = false;
			m_inputs_live     = false;
			stop_performance( );
			return;
		}

		// the performance overlay: nothing at all while it is off; its
		// frames start afresh each time it comes on or the HUD shows again.
		if( m_registry.visible( m_performance_index ) )
			update_performance( frame_time );
		else
			stop_performance( );

		if( m_sources.m_timer )
			update_timer( );

		// the session's numbers change only when an attempt is counted.
		if( m_sources.m_attempts && m_sources.m_attempts->revision( ) != m_attempts_revision )
			refresh_attempts( );

		// a demo's values are its recording player's, never someone's here.
		const player_state_t player = !state.m_demo_playback ? state.m_player
		                              : m_sources.m_demo_player
		                                  ? m_sources.m_demo_player( m_sources.m_demo_player_context )
		                                  : player_state_t{ };

		// speed: worked out every frame (p2sr_hud reads it), pushed only
		// while its element shows, and all of it on the frame it comes on:
		// a push to a hidden document makes it lay out again.
		const bool known_changed = player.m_known != m_reading_known;
		if( known_changed || m_first ) {
			m_reading_known = player.m_known;
			push( "player_known" );
		}
		std::int32_t total{ }, horizontal{ }, vertical{ }, fill{ };
		speed_values( player.m_velocity, total, horizontal, vertical, fill,
		              static_cast< float >( m_views[ speed_element ][ speed_meter_full ] ) );
		const bool speed_shown = m_registry.visible( m_speed_index );
		const bool speed_all   = speed_shown && ( !m_speed_live || m_first );
		m_speed_live           = speed_shown;
		const std::int32_t    values[]{ total, horizontal, vertical, fill };
		std::int32_t* const   shown[]{ &m_speed, &m_horizontal, &m_vertical, &m_fill };
		constexpr const char* names[]{ "speed", "horizontal", "vertical", "fill" };
		for( std::size_t value = 0; value < 4; ++value ) {
			const bool moved = *shown[ value ] != values[ value ];
			*shown[ value ]  = values[ value ];
			if( speed_shown && ( moved || speed_all ) )
				push( names[ value ] );

			// the numbers' widths (not the meter's fill), from what they show.
			if( value < m_speed_fits.size( ) && ( moved || speed_all || known_changed ) ) {
				if( fit_length( m_speed_fits[ value ], m_reading_known ? digit_count( values[ value ] ) : 1, m_clock,
				                speed_all ) &&
				    speed_shown )
					push( "speed_widths" );
				m_widths_moved = true;
			}
		}

		// readouts: only those shown, and only an axis that reads differently.
		// the position's eye is read only while it shows it.
		m_readings = { player.m_position, player.m_angles, player.m_velocity };
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			if( !m_registry.visible( m_readout_index[ readout ] ) )
				continue;
			if( readout == position_readout &&
			    m_views[ first_readout + readout ][ position_point_option ] == point_eye )
				read_eye( );
			show_readout( readout, false );
		}

		update_movement( player, state.m_tick );
		update_connection( state );

		// inputs: every command's buttons since the last frame, each press
		// lit for the setting's time at least. m_buttons too, for a state
		// that doesn't fill m_buttons_seen. pushed as the speed is.
		const std::uint32_t buttons      = player.m_buttons | player.m_buttons_seen;
		const double        hold         = m_views[ inputs_element ][ inputs_hold ] / 1000.0;
		const bool          inputs_shown = m_registry.visible( m_inputs_index );
		const bool          inputs_all   = inputs_shown && ( !m_inputs_live || m_first );
		m_inputs_live                    = inputs_shown;
		for( std::size_t index = 0; index < key_count; ++index ) {
			const bool lit   = hold_key( m_holds[ index ], ( buttons & key_buttons[ index ] ) != 0, m_clock, hold );
			const bool moved = lit != m_keys[ index ];
			m_keys[ index ]  = lit;
			if( inputs_shown && ( moved || inputs_all ) )
				push( key_names[ index ] );
		}

		// the partner's robot: orange (P-body) while this player hosts as blue.
		const bool orange = state.m_coop_role == coop_role_t::host;
		if( orange != m_partner_orange ) {
			m_partner_orange = orange;
			if( m_partner || m_partner_column )
				push( "partner_orange" );
		}

		// status chips: the badge comes through set_badge( ), and says
		// "Demo" while one plays.
		if( state.m_demo_playback != m_playback ) {
			m_playback = state.m_demo_playback;
			show_status( );
		}
		if( state.m_demo_recording != m_recording || m_first ) {
			m_recording = state.m_demo_recording;
			push( "recording" );
		}

		// the widths: when a value's text changed, the next narrowing
		// due; once it is due, the widths held for a shorter text narrow.
		if( m_widths_moved ) {
			m_widths_moved = false;
			note_widths( );
		}
		if( m_narrow_at != 0.0 && m_clock >= m_narrow_at )
			settle_widths( );

		m_first = false;
	}

	void Hud::on_frame( void* context, const frame_event_t& event ) {
		static_cast< Hud* >( context )->update( *event.m_state, event.m_frame_time );
	}

	void Hud::on_level_start( void* context, const level_start_event_t& event ) {
		auto*           hud     = static_cast< Hud* >( context );
		const cm_map_t* chamber = event.m_map ? find_cm_map( event.m_map ) : nullptr;
		copy_text( hud->m_chamber, chamber ? chamber->m_name : event.m_map );
		// a restart or a new map: none of this level's splits is reached
		// until an attempt runs, and the splits are worked out again. a
		// watched demo's map loading again (a seek back) keeps its run.
		if( hud->m_sources.m_timer && hud->m_sources.m_timer->state( ) != timer::timer_state_t::running &&
		    !hud->m_sources.m_timer->watching( ) ) {
			hud->m_hits_stale       = true;
			hud->m_last_split_count = static_cast< std::size_t >( -1 );
		}
		if( hud->m_model != invalid_model )
			hud->push( "chamber" );
		hud->refresh_attempts( );
		// a new level's jumps start afresh.
		hud->m_movement_live = false;
	}

	void Hud::on_mode( void* context, const mode_changed_event_t& event ) {
		auto* hud            = static_cast< Hud* >( context );
		hud->m_practice_mode = event.m_mode == run_mode_t::practice;
		// Run mode caps the readouts' decimal places, so they read again: at
		// the next frame they show, at once in the editor's preview.
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			for( readout_axis_t& axis : hud->m_readouts[ readout ] )
				axis.m_steps = stale_reading;
			if( hud->m_preview )
				hud->show_readout( readout, true );
		}
		hud->pick_layout( );
		hud->refresh_attempts( );
	}

}
