#include "crosshair_scale.h"

#include "console.h"
#include "feature_table.h"
#include "fixes_signatures.h"

#include <cmath>
#include <cstring>

namespace p2sr {

	CrosshairScale* CrosshairScale::m_instance{ };

	namespace {
		// the stock crosshair's extent, the row's default (feature_table.h).
		constexpr int stock_extent =
		    feature_table[ static_cast< std::size_t >( feature_t::crosshair_pixels ) ].m_default;
	}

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

	CrosshairScale::~CrosshairScale( ) {
		remove( );
	}

	bool CrosshairScale::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game || !game->crosshair_apply_scheme )
			return false;

		// ApplySchemeSettings stores each size with an instruction that has the field's offset in it
		// (docs/re/crosshair.md).
		const Address apply_scheme = modules.m_client.find( game->crosshair_apply_scheme );
		void**        slot         = modules.m_client.unique_slot( apply_scheme );
		if( !slot )
			return false;

		const std::ptrdiff_t xrefs[]{ game->xref_crosshair_dot_gap, game->xref_crosshair_bracket_x,
		                              game->xref_crosshair_bracket_y, game->xref_crosshair_bracket_scale };

		for( std::size_t index = 0; index < m_fields.size( ); ++index ) {
			m_fields[ index ] = apply_scheme.operand< std::int32_t >( xrefs[ index ] );

			// a panel is a few kilobytes at most, so anything else isn't its field.
			if( m_fields[ index ] <= 0 || m_fields[ index ] > 0x1000 )
				return false;
		}

		// from here on every panel comes through us.
		m_interfaces = &interfaces;
		m_panels     = { };
		m_reported   = -1.0f;
		m_instance   = this;

		if( !m_apply_scheme.install( slot, reinterpret_cast< void* >( &ApplySchemeSettings ) ) ) {
			remove( );
			return false;
		}

		// a saved setting is there before the fixes are, so panels built until now need it too.
		refresh( );
		return true;
	}

	void CrosshairScale::remove( ) {
		// the panels keep their sizes: at shutdown the HUD may be gone already. the row set to 0 puts the
		// stock ones back.
		m_apply_scheme.remove( );
		m_panels     = { };
		m_interfaces = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void CrosshairScale::set_pixels( int pixels ) {
		if( m_pixels.exchange( pixels, std::memory_order_relaxed ) != pixels )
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

	void CrosshairScale::refresh( ) {
		if( !installed( ) )
			return;

		// the panels that are known.
		bool written = false;

		for( const panel_t& panel : m_panels ) {
			if( panel.m_panel ) {
				write( panel );
				written = true;
			}
		}

		// no panel is known when the HUD was built before the slot was replaced. then the game applies its
		// scheme again, and that brings the panels through ApplySchemeSettings.
		const bool changed = resized( ) || m_hide_brackets;
		if( written || !changed || !m_interfaces )
			return;

		if( sdk::IVEngineClient* engine_client = m_interfaces->engine_client( ) )
			engine_client->ExecuteClientCmd( reload_command );
	}

	bool CrosshairScale::resized( ) const noexcept {
		return pixels( ) > 0 && ( pixels( ) != stock_extent || m_reference > 0 );
	}

	CrosshairScale::panel_t* CrosshairScale::remember( void* panel ) noexcept {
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

		const float       scale = crosshair_scale_for( pixels( ), stock_extent, m_reference, height );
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

	void P2SR_THISCALL_HOOK CrosshairScale::ApplySchemeSettings( void* self P2SR_EDX, void* scheme ) {
		CrosshairScale* crosshair = m_instance;
		const auto      original  = crosshair ? crosshair->m_apply_scheme.previous< apply_scheme_fn_t >( ) : nullptr;
		if( !original )
			return;

		original( self, scheme );

		// the game has just set its own sizes: keep them as the stock ones.
		panel_t* panel = crosshair->remember( self );
		if( !panel )
			return;

		panel->m_stock = crosshair->load( self );

		if( crosshair->resized( ) || crosshair->m_hide_brackets )
			crosshair->write( *panel );
	}

}
