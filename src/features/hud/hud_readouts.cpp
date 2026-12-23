#include "hud_readouts.h"

#include "display_format.h"
#include "hud_elements.h"
#include "text.h"

#include <algorithm>
#include <cmath>

namespace p2sr::hud {
	namespace {
		constexpr option_t readout_decimals{ "decimals",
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

		// the position's point: the player's origin, at their feet,
		// or their eye, the origin plus the view offset.
		constexpr setting_choice_t position_point_choices[]{ { "origin", "Origin (feet)" }, { "eye", "Eye" } };
		constexpr std::int32_t     point_eye{ 1 };
		constexpr option_t         position_point{
            "point", "Point", option_type_t::choice, 0, 0, 0, 0, position_point_choices, 2, nullptr, nullptr };

		constexpr option_t position_table[]{ on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ), readout_decimals,
		                                     position_point, readout_title,  readout_labels, readout_layout };
		constexpr option_t angles_table[]{ on( "pitch", "Pitch" ), on( "yaw", "Yaw" ), off( "roll", "Roll" ),
		                                   readout_decimals,       readout_title,      readout_labels,
		                                   readout_layout };
		constexpr option_t velocity_table[]{ on( "x", "X" ), on( "y", "Y" ), on( "z", "Z" ), readout_decimals,
		                                     readout_title,  readout_labels, readout_layout };

		// the values' indexes of the options the HUD itself reads.
		constexpr std::size_t readout_axis_option{ common_option_count };  // the first axis; the others follow
		constexpr std::size_t readout_decimals_option{ common_option_count + readout_axes };
		constexpr std::size_t position_readout{ 0 };
		constexpr std::size_t position_point_option{ readout_decimals_option + 1 };

		// each readout's axes in the "hud" model, x, y, z or pitch, yaw, roll.
		constexpr const char* readout_names[ Hud::readout_count ][ readout_axes ]{
		    { "position_x", "position_y", "position_z" },
		    { "angles_pitch", "angles_yaw", "angles_roll" },
		    { "velocity_x", "velocity_y", "velocity_z" },
		};

		// the values' widths, in characters: a list of one row per element,
		// its axes, so they take few of the model's values.
		constexpr const char* readout_width_lists[ Hud::readout_count ]{ "position_widths", "angles_widths",
		                                                                 "velocity_widths" };
		constexpr const char* readout_axis_ids[ Hud::readout_count ][ readout_axes ]{
		    { "x", "y", "z" }, { "pitch", "yaw", "roll" }, { "x", "y", "z" } };

		constexpr double powers[]{ 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9 };
		static_assert( sizeof( powers ) / sizeof( powers[ 0 ] ) == max_readout_decimals + 1,
		               "one power per decimal place" );

		std::size_t places( std::size_t decimals ) noexcept {
			return decimals > max_readout_decimals ? max_readout_decimals : decimals;
		}
	}

	std::size_t shown_decimals( std::size_t decimals, run_mode_t mode ) noexcept {
		const std::size_t limit = mode == run_mode_t::run ? run_readout_decimals : max_readout_decimals;
		return decimals > limit ? limit : decimals;
	}

	std::int64_t readout_steps( float value, std::size_t decimals ) noexcept {
		if( !std::isfinite( value ) )
			return no_reading;

		// a million at 9 decimals, far past any map's size or speed; a double
		// holds every step up to here exactly.
		constexpr double limit{ 1e15 };
		const double     scaled = std::clamp( static_cast< double >( value ) * powers[ places( decimals ) ], -limit,
		                                      limit );

		return static_cast< std::int64_t >( std::llround( scaled ) );
	}

	void format_readout( std::int64_t steps, std::size_t decimals, char* buffer, std::size_t size ) noexcept {
		if( steps == no_reading || steps == stale_reading ) {
			copy_text( buffer, size, display::missing_text );
			return;
		}

		const std::size_t shown = places( decimals );
		format_fixed( buffer, size, static_cast< double >( steps ) / powers[ shown ], static_cast< int >( shown ) );
	}

	bool read_axis( readout_axis_t& axis, float value, bool known, std::size_t decimals, bool force ) noexcept {
		const std::int64_t steps = known ? readout_steps( value, decimals ) : no_reading;
		if( steps == axis.m_steps && !force )
			return false;

		axis.m_steps = steps;
		format_readout( steps, decimals, axis.m_text, sizeof( axis.m_text ) );

		return true;
	}

	std::size_t text_length( const char* text ) noexcept {
		std::size_t          length{ };
		const unsigned char* at = reinterpret_cast< const unsigned char* >( text ? text : "" );
		while( next_character( at ) != 0 )
			++length;

		return length;
	}

	bool fit_length( fit_t& fit, std::size_t length, double now, bool at_once ) noexcept {
		const auto shown = static_cast< std::int32_t >( length );
		fit.m_length     = shown;

		// as long or longer: at once.
		if( shown >= fit.m_width || at_once ) {
			const bool changed = shown != fit.m_width;
			fit.m_width        = shown;
			fit.m_narrow_at    = 0.0;

			return changed;
		}

		// shorter: narrow to the longest text seen meanwhile once the hold is over.
		if( fit.m_narrow_at == 0.0 ) {
			fit.m_held      = shown;
			fit.m_narrow_at = now + fit_hold_seconds;
		}
		else {
			fit.m_held = std::max< std::int32_t >( fit.m_held, shown );
		}

		return false;
	}

	bool settle_fit( fit_t& fit, double now ) noexcept {
		if( fit.m_narrow_at == 0.0 || now < fit.m_narrow_at )
			return false;

		fit.m_width     = fit.m_held;
		fit.m_narrow_at = 0.0;

		// a text shorter still holds afresh from now.
		if( fit.m_length < fit.m_width ) {
			fit.m_held      = fit.m_length;
			fit.m_narrow_at = now + fit_hold_seconds;
		}

		return true;
	}

	double next_narrowing( double due, const fit_t& fit ) noexcept {
		if( fit.m_narrow_at == 0.0 )
			return due;

		return due == 0.0 ? fit.m_narrow_at : std::min< double >( due, fit.m_narrow_at );
	}

	bool fit_axis( readout_axis_t& axis, double now, bool at_once ) noexcept {
		return fit_length( axis.m_fit, text_length( axis.m_text ), now, at_once );
	}

	const option_table_t position_options{ position_table, std::size( position_table ) };
	const option_table_t angles_options{ angles_table, std::size( angles_table ) };
	const option_table_t velocity_options{ velocity_table, std::size( velocity_table ) };

	void Hud::bind_readouts( model_binder_t& bind ) {
		// every number reads afresh.
		m_readouts      = { };
		m_reading_known = false;

		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			readout_t& axes = m_readouts[ readout ];
			ui_field_t widths[ readout_axes ]{ };

			// the numbers are values, their widths a list of one row.
			for( std::size_t axis = 0; axis < readout_axes; ++axis ) {
				bind.value( readout_names[ readout ][ axis ], axes[ axis ].m_text );
				widths[ axis ] = number_width( readout_axis_ids[ readout ][ axis ], axis * sizeof( readout_axis_t ) );
			}

			bind.list( readout_width_lists[ readout ], widths, &axes, m_view_rows );
		}
	}

	bool Hud::readout_at_eye( std::size_t readout ) const noexcept {
		return readout == position_readout && m_views[ first_readout + readout ][ position_point_option ] == point_eye;
	}

	// a readout's axes again at its decimal places or point, at the next frame
	// it shows; at once in the editor's preview, where no frame does.
	void Hud::readout_options_changed( std::size_t readout, const option_values_t& before,
	                                   const option_values_t& view ) {
		// did its decimal places change, or the position's point?
		const bool point = readout == position_readout &&
		                   before[ position_point_option ] != view[ position_point_option ];
		if( before[ readout_decimals_option ] == view[ readout_decimals_option ] && !point )
			return;

		// format every axis again, at the eye if that is the point now.
		for( readout_axis_t& axis : m_readouts[ readout ] )
			axis.m_steps = stale_reading;

		if( point && readout_at_eye( readout ) )
			read_eye( );

		if( m_preview )
			show_readout( readout, true );
	}

	// only the readouts shown, and only an axis that reads differently.
	// the position's eye is read only while it shows it.
	void Hud::update_readouts( const player_state_t& player ) {
		m_readings = { player.m_position, player.m_angles, player.m_velocity };

		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			if( !element_shown( first_readout + readout ) )
				continue;

			if( readout_at_eye( readout ) )
				read_eye( );

			show_readout( readout, false );
		}
	}

	void Hud::preview_readouts( ) {
		if( readout_at_eye( position_readout ) )
			read_eye( );

		for( std::size_t readout = 0; readout < readout_count; ++readout )
			show_readout( readout, true );
	}

	void Hud::show_readout( std::size_t readout, bool force ) {
		const option_values_t& view     = m_views[ first_readout + readout ];
		const run_mode_t       mode     = m_practice_mode ? run_mode_t::practice : run_mode_t::run;
		const std::size_t      decimals = shown_decimals( static_cast< std::size_t >( view[ readout_decimals_option ] ),
		                                                  mode );

		vector_t value = m_readings[ readout ];
		bool     known = m_reading_known;

		// the position's eye: its origin plus the view offset, when known.
		if( readout_at_eye( readout ) ) {
			value = { value.m_x + m_view_offset.m_x, value.m_y + m_view_offset.m_y, value.m_z + m_view_offset.m_z };
			known = known && m_eye_known;
		}

		// only the axes that show, and only those that read differently.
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

	void Hud::settle_readout_widths( ) {
		for( std::size_t readout = 0; readout < readout_count; ++readout ) {
			bool narrowed = false;

			for( readout_axis_t& axis : m_readouts[ readout ] )
				narrowed = settle_fit( axis.m_fit, m_clock ) || narrowed;

			if( narrowed )
				push( readout_width_lists[ readout ] );
		}
	}

	void Hud::read_eye( ) {
		m_eye_known = m_sources.m_view_offset &&
		              m_sources.m_view_offset( m_sources.m_view_offset_context, m_view_offset );
	}
}
