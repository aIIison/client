#include "crosshair_scale.h"

#include "bridge/command_watch.h"
#include "console.h"
#include "engine/engine_client.h"
#include "fixes.h"
#include "report.h"

#include <cmath>
#include <cstring>

namespace p2sr {

	CrosshairScale* CrosshairScale::m_instance{ };

	float crosshair_scale_for( int pixels, int stock_pixels, int reference_height, int screen_height ) noexcept {
		if( pixels <= 0 || stock_pixels <= 0 )
			return 1.0f;

		const float scale = static_cast< float >( pixels ) / static_cast< float >( stock_pixels );
		if( reference_height <= 0 || screen_height <= 0 )
			return scale;

		return scale * static_cast< float >( screen_height ) / static_cast< float >( reference_height );
	}

	crosshair_sizes_t scaled_crosshair( const crosshair_sizes_t& stock, float scale ) noexcept {
		const auto pixels = [ scale ]( std::int32_t value ) {
			return static_cast< std::int32_t >( std::lround( static_cast< float >( value ) * scale ) );
		};

		crosshair_sizes_t sizes{ };
		sizes.m_dot_gap       = pixels( stock.m_dot_gap );
		sizes.m_bracket_x     = pixels( stock.m_bracket_x );
		sizes.m_bracket_y     = pixels( stock.m_bracket_y );
		sizes.m_bracket_scale = stock.m_bracket_scale * scale;

		return sizes;
	}

	CrosshairScale::CrosshairScale( )
	    : Feature{ "crosshair_pixels",
	               "draw the game's crosshair, and a crosshair picture, this many pixels across, in 1080p pixels while "
	               "the crosshair scales with resolution; 21 is the stock size (0 = the game's own size, untouched)" } {
		row( "Crosshair", "Size of the game's crosshair",
		     "In pixels, for a crosshair picture too. 21 is the game's own size, 0 leaves it alone." );
		range( 0, 256, stock_extent );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	CrosshairScale::~CrosshairScale( ) {
		remove( );
	}

	void CrosshairScale::install( ) {
		if( !hook( ) ) {
			fail( "the crosshair panel's sizes weren't found on this build; the crosshair keeps its stock size" );
			return;
		}

		// panels built until now need the brackets as they were asked for.
		refresh( );
	}

	bool CrosshairScale::hook( ) {
		// ApplySchemeSettings stores each size with an instruction that has the field's offset in it
		// (docs/re/crosshair.md).
		const auto apply_scheme = &sdk::CHUDQuickInfo::ApplySchemeSettings;

		for( std::size_t index = 0; index < m_fields.size( ); ++index ) {
			m_fields[ index ] = apply_scheme.mark( index + 1 ).value< std::int32_t >( );

			// a panel is a few kilobytes at most, so anything else isn't its field.
			if( m_fields[ index ] <= 0 || m_fields[ index ] > 0x1000 )
				return false;
		}

		// from here on every panel comes through us.
		const Fixes& fixes = get< Fixes >( );
		m_interfaces       = &fixes.interfaces( );
		m_panels           = { };
		m_reported         = -1.0f;
		m_instance         = this;

		return m_ApplySchemeSettings.install_in_table< &ApplySchemeSettings >( apply_scheme, fixes.modules( ).m_client );
	}

	void CrosshairScale::remove( ) {
		// the panels keep their sizes: at shutdown the HUD may be gone already. the row set to 0 puts the
		// stock ones back.
		m_ApplySchemeSettings.remove( );
		m_panels     = { };
		m_interfaces = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void CrosshairScale::report( Report& report ) const {
		report.state( "crosshair_pixels", resized( ) ? "resized" : "stock" );
		report.value( "pixels", m_pixels );
		report.value( "reference_height", m_reference );
		report.value( "brackets", !m_hide_brackets );
	}

	void CrosshairScale::follow( ) {
		const int size   = m_sized ? value( ) : stock_extent;
		const int pixels = on( ) ? size : 0;
		if( m_pixels == pixels )
			return;

		m_pixels = pixels;
		refresh( );
	}

	void CrosshairScale::set_reference_height( int height ) {
		if( m_reference == height )
			return;

		m_reference = height;
		refresh( );
	}

	void CrosshairScale::set_hide_brackets( bool hide ) {
		if( m_hide_brackets == hide )
			return;

		m_hide_brackets = hide;
		refresh( );
	}

	void CrosshairScale::set_sized( bool sized ) {
		m_sized = sized;
		follow( );
	}

	void CrosshairScale::refresh( ) {
		if( !m_ApplySchemeSettings.installed( ) )
			return;

		// the panels that are known.
		bool written = false;

		for( const panel_t& panel : m_panels ) {
			if( panel.m_panel ) {
				write( panel );
				written = true;
			}
		}

		// no panel is known when the HUD was built before the hook was in. then the game applies its
		// scheme again, and that brings the panels through ApplySchemeSettings.
		const bool changed = resized( ) || m_hide_brackets;
		if( written || !changed || !m_interfaces )
			return;

		if( sdk::IVEngineClient* engine_client = m_interfaces->engine_client( ) )
			CommandWatch::run_now( engine_client, reload_command );
	}

	bool CrosshairScale::resized( ) const noexcept {
		return m_pixels > 0 && ( m_pixels != stock_extent || m_reference > 0 );
	}

	CrosshairScale::panel_t* CrosshairScale::remember( sdk::CHUDQuickInfo* panel ) noexcept {
		for( panel_t& entry : m_panels ) {
			if( entry.m_panel == panel || !entry.m_panel ) {
				entry.m_panel = panel;
				return &entry;
			}
		}

		return nullptr;
	}

	void CrosshairScale::store( void* panel, const crosshair_sizes_t& sizes ) const {
		auto* const base = static_cast< unsigned char* >( panel );
		std::memcpy( base + m_fields[ 0 ], &sizes.m_dot_gap, sizeof( sizes.m_dot_gap ) );
		std::memcpy( base + m_fields[ 1 ], &sizes.m_bracket_x, sizeof( sizes.m_bracket_x ) );
		std::memcpy( base + m_fields[ 2 ], &sizes.m_bracket_y, sizeof( sizes.m_bracket_y ) );
		std::memcpy( base + m_fields[ 3 ], &sizes.m_bracket_scale, sizeof( sizes.m_bracket_scale ) );
	}

	crosshair_sizes_t CrosshairScale::load( const void* panel ) const {
		crosshair_sizes_t sizes{ };
		const auto* const base = static_cast< const unsigned char* >( panel );
		std::memcpy( &sizes.m_dot_gap, base + m_fields[ 0 ], sizeof( sizes.m_dot_gap ) );
		std::memcpy( &sizes.m_bracket_x, base + m_fields[ 1 ], sizeof( sizes.m_bracket_x ) );
		std::memcpy( &sizes.m_bracket_y, base + m_fields[ 2 ], sizeof( sizes.m_bracket_y ) );
		std::memcpy( &sizes.m_bracket_scale, base + m_fields[ 3 ], sizeof( sizes.m_bracket_scale ) );

		return sizes;
	}

	void CrosshairScale::write( const panel_t& panel ) {
		// the scale can depend on how high the window is.
		int width{ };
		int height{ };

		if( sdk::IVEngineClient* engine_client = m_interfaces ? m_interfaces->engine_client( ) : nullptr )
			engine_client->GetScreenSize( width, height );

		const float       scale = crosshair_scale_for( m_pixels, stock_extent, m_reference, height );
		crosshair_sizes_t sizes = scaled_crosshair( panel.m_stock, scale );

		if( m_hide_brackets )
			sizes.m_bracket_scale = 0.0f;

		store( panel.m_panel, sizes );

		// one line when the drawn scale changes, which the game tests read.
		if( m_reported == scale )
			return;

		m_reported = scale;
		console_detail( "[p2sr] crosshair_pixels: drawn at %.3fx on a %d px high window (dots %d px from the "
		                "centre, %d px across)\n",
		                scale, height, sizes.m_dot_gap, 2 * sizes.m_dot_gap + 1 );
	}

	void CrosshairScale::ApplySchemeSettings( sdk::CHUDQuickInfo* panel, void* scheme ) {
		m_ApplySchemeSettings.original( panel, scheme );

		// the game has just set its own sizes: keep them as the stock ones.
		CrosshairScale* const crosshair = m_instance;
		panel_t* const        entry     = crosshair ? crosshair->remember( panel ) : nullptr;
		if( !entry )
			return;

		entry->m_stock = crosshair->load( panel );

		if( crosshair->resized( ) || crosshair->m_hide_brackets )
			crosshair->write( *entry );
	}

}
