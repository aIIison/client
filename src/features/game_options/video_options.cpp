#include "game_options_model.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "game_options_screen.h"
#include "option_table.h"

#include <cmath>
#include <cstdio>
#include <iterator>

// Resolution and Display mode: the sizes they offer, and a new mode on trial until it is kept.
namespace p2sr::game_options {
	namespace {
		// the resolutions offered when the display's can't be read; the current one always joins them.
		// clang-format off
		constexpr os::display_size_t fallback_resolutions[]{
		    { 1280, 720 },  { 1280, 800 },  { 1366, 768 },  { 1440, 900 },  { 1600, 900 },
		    { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1080 }, { 2560, 1440 },
		    { 2560, 1600 }, { 3440, 1440 }, { 3840, 2160 },
		};
		// clang-format on

		// the usual aspect ratios, and how far a size may be from one (1366 x 768 is 16:9, 3440 x 1440 and
		// 2560 x 1080 are 21:9).
		struct aspect_t {
			const char* m_name;
			double      m_ratio;
		};

		constexpr double   aspect_tolerance = 0.03;
		constexpr aspect_t aspects[]{
		    { "4:3", 4.0 / 3.0 },
		    { "5:4", 5.0 / 4.0 },
		    { "3:2", 3.0 / 2.0 },
		    { "16:10", 16.0 / 10.0 },
		    { "16:9", 16.0 / 9.0 },
		    { "21:9", 21.0 / 9.0 },
		    { "32:9", 32.0 / 9.0 },
		};

		std::int32_t greatest_divisor( std::int32_t left, std::int32_t right ) noexcept {
			while( right != 0 ) {
				const std::int32_t rest = left % right;
				left                    = right;
				right                   = rest;
			}

			return left;
		}
	}

	const char* aspect_name( std::int32_t width, std::int32_t height ) noexcept {
		if( width <= 0 || height <= 0 )
			return nullptr;

		const double ratio = static_cast< double >( width ) / height;
		for( const aspect_t& aspect : aspects ) {
			if( std::fabs( ratio / aspect.m_ratio - 1.0 ) <= aspect_tolerance )
				return aspect.m_name;
		}

		return nullptr;
	}

	void resolution_label( char* buffer, std::size_t size, std::int32_t width, std::int32_t height ) noexcept {
		if( !buffer || size == 0 )
			return;

		// U+00D7, the multiplication sign, in UTF-8. a ratio that isn't a usual one says something when its
		// terms are small ("5:3"); 683:384 doesn't.
		const char*        aspect  = aspect_name( width, height );
		const std::int32_t divisor = width > 0 && height > 0 ? greatest_divisor( width, height ) : 1;

		if( aspect )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%s)", width, height, aspect );
		else if( width / divisor <= 32 && height / divisor <= 32 )
			std::snprintf( buffer, size, "%d \xC3\x97 %d (%d:%d)", width, height, width / divisor, height / divisor );
		else
			std::snprintf( buffer, size, "%d \xC3\x97 %d", width, height );
	}

	void GameOptionsModel::set_display_sizes( const os::display_size_t* sizes, std::size_t count ) noexcept {
		m_display_size_count = 0;
		for( std::size_t index = 0; sizes && index < count && m_display_size_count < m_display_sizes.size( ); ++index )
			m_display_sizes[ m_display_size_count++ ] = sizes[ index ];
	}

	bool GameOptionsModel::set_video_mode( std::int32_t width, std::int32_t height, display_mode_t display ) {
		if( !m_video_known || display == display_mode_t::unknown )
			return false;

		if( width <= 0 || height <= 0 )
			return false;

		const int windowed   = display == display_mode_t::fullscreen ? 0 : 1;
		const int borderless = display == display_mode_t::borderless ? 1 : 0;
		char      command[ 96 ];
		std::snprintf( command, sizeof( command ), "mat_setvideomode %d %d %d %d", width, height, windowed,
		               borderless );
		if( !run( command ) )
			return false;

		run( "mat_savechanges" );
		m_video.m_width  = width;
		m_video.m_height = height;
		m_display        = display;

		return true;
	}

	bool GameOptionsModel::keep_video( ) noexcept {
		const bool trial = m_trial;
		m_trial          = false;

		return trial;
	}

	bool GameOptionsModel::revert_video( ) {
		if( !m_trial )
			return false;

		m_trial = false;
		return set_video_mode( m_trial_from.m_width, m_trial_from.m_height, m_trial_from.m_display );
	}

	bool GameOptionsModel::video_mode( video_mode_t& mode ) const {
		const EngineBridge& game = m_screen.client( ).game( );
		bool                windowed{ };
		bool                borderless{ };

		// does the material system know it?
		if( game.video_mode( mode.m_width, mode.m_height, windowed, borderless ) ) {
			if( !windowed )
				mode.m_display = display_mode_t::fullscreen;
			else if( borderless )
				mode.m_display = display_mode_t::borderless;
			else
				mode.m_display = display_mode_t::windowed;

			return true;
		}

		// without it (p2sr_status says why), the screen's size.
		view_matrix_t matrix{ };
		float         width{ };
		float         height{ };

		if( !game.view( matrix, width, height ) )
			return false;

		mode.m_width   = static_cast< std::int32_t >( width );
		mode.m_height  = static_cast< std::int32_t >( height );
		mode.m_display = display_mode_t::unknown;

		return true;
	}

	void GameOptionsModel::read_video( ) {
		video_mode_t mode{ 0, 0, display_mode_t::unknown };
		const bool   read = video_mode( mode );
		m_video_known     = read && mode.m_width > 0 && mode.m_height > 0;
		m_video           = mode;
		if( mode.m_display != display_mode_t::unknown )
			m_display = mode.m_display;

		// the display's sizes, or the common ones, and the current size.
		const bool                display = m_display_size_count > 0;
		const os::display_size_t* sizes   = display ? m_display_sizes.data( ) : fallback_resolutions;
		const std::size_t         count   = display ? m_display_size_count : std::size( fallback_resolutions );
		m_resolution_count                = 0;

		for( std::size_t index = 0; index < count; ++index )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count,
			                      sizes[ index ].m_width, sizes[ index ].m_height );

		if( m_video_known )
			os::add_display_size( m_resolutions.data( ), m_resolutions.size( ), m_resolution_count, m_video.m_width,
			                      m_video.m_height );
	}

	// -- the trial --

	// a new video mode is on trial, from the mode before its first change; going back to that one by hand
	// ends the trial.
	bool GameOptionsModel::try_video_mode( const video_mode_t& mode ) {
		const video_mode_t before{ m_video.m_width, m_video.m_height, m_display };
		if( !set_video_mode( mode.m_width, mode.m_height, mode.m_display ) )
			return false;

		if( !m_trial )
			m_trial_from = before;

		// a mode the engine couldn't name can't come back: no trial from it.
		const video_mode_t& from    = m_trial_from;
		const bool          resized = mode.m_width != from.m_width || mode.m_height != from.m_height;
		m_trial                     = from.m_display != display_mode_t::unknown && ( resized || mode.m_display != from.m_display );
		if( m_trial )
			++m_trial_serial;

		return true;
	}
}
