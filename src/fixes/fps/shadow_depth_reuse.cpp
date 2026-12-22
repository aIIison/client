#include "shadow_depth_reuse.h"

#include "address.h"
#include "fixes_signatures.h"
#include "projected_frustum.h"
#include "view_render.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	ShadowDepthReuse* ShadowDepthReuse::m_instance{ };

	namespace {
		// a player's body and held gun around the eye: the hull is 32 units
		// wide and the eye 64 above the feet (28 crouched); generous on every
		// side, since a miss only costs a re-render.
		constexpr vec3_t body_below{ 48.0f, 48.0f, 80.0f };
		constexpr vec3_t body_above{ 48.0f, 48.0f, 24.0f };
	}

	ShadowDepthReuse::key_t ShadowDepthReuse::make_key( const sdk::CViewSetup& view ) noexcept {
		// the CViewSetup lives on ComputeShadowDepthTextures' stack without a
		// constructor, so only the fields it writes are compared.
		key_t       key{ };
		std::size_t cursor = 0;
		auto        append = [ & ]( const void* field, std::size_t length ) {
            std::memcpy( key.data( ) + cursor, field, length );
            cursor += length;
		};

		constexpr std::size_t ortho_size      = 4 * sizeof( float );
		constexpr std::size_t projection_size = offsetof( sdk::CViewSetup, m_unknown_bc ) -
		                                        offsetof( sdk::CViewSetup, fov );
		append( &view.width, sizeof( view.width ) );
		append( &view.height, sizeof( view.height ) );
		append( &view.m_bOrtho, 1 );
		if( view.m_bOrtho )
			append( &view.m_OrthoLeft, ortho_size );
		else
			cursor += ortho_size;
		// m_bViewToProjectionOverride is a bool: the three bytes after it are
		// leftover stack, equal between two views of one frame but not across
		// frames.
		append( &view.m_bViewToProjectionOverride, 1 );
		append( &view.fov, projection_size );
		append( &view.m_draw_flags, 1 );
		return key;
	}

	ShadowDepthReuse::~ShadowDepthReuse( ) {
		remove( );
	}

	bool ShadowDepthReuse::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_update_depth.installed( ) || !modules.m_client || !game || !game->globals_frame )
			return false;

		void** const update_slot = view_render_slot( modules.m_client, game->vmt_update_shadow_depth );
		if( !update_slot )
			return false;

		// gpGlobals separates frames: a map is only reused within one frame.
		const Address frame   = modules.m_client.find( game->globals_frame );
		const Address globals = frame ? frame.operand( game->xref_globals_pointer ) : Address{ };
		if( !modules.m_client.contains( globals, sizeof( void* ) ) )
			return false;

		m_globals   = globals.as< sdk::client_globals_t* const* >( );
		m_materials = interfaces.material_system( );
		m_entries   = { };
		m_instance  = this;
		if( !m_update_depth.install( update_slot, reinterpret_cast< void* >( &UpdateShadowDepthTexture ) ) ) {
			m_instance = nullptr;
			m_globals  = nullptr;
			return false;
		}
		return true;
	}

	void ShadowDepthReuse::remove( ) {
		detach_display( );
		m_update_depth.remove( );
		m_enabled.store( false, std::memory_order_relaxed );
		m_globals   = nullptr;
		m_materials = nullptr;
		m_viewer    = nullptr;
		m_entries   = { };

		if( m_instance == this )
			m_instance = nullptr;
	}

	void ShadowDepthReuse::attach_display( DisplayHooks& display ) noexcept {
		if( !m_display && display.add_reset_listener( &ResetListener, this ) )
			m_display = &display;
	}

	void ShadowDepthReuse::detach_display( ) noexcept {
		if( m_display )
			m_display->remove_reset_listener( this );
		m_display = nullptr;
	}

	// runs inside the device Reset hook; the next depth render drops the maps.
	void ShadowDepthReuse::ResetListener( void* context ) {
		static_cast< ShadowDepthReuse* >( context )->invalidate( );
	}

	void ShadowDepthReuse::begin_view( const sdk::CViewSetup* view ) noexcept {
		m_viewer     = view;
		m_viewer_eye = view ? view->origin : vec3_t{ };
	}

	// a map rendered for another view holds the same pixels only when neither
	// view's player could be drawn into it.
	bool ShadowDepthReuse::shareable( const sdk::CViewSetup& light, const entry_t& entry ) const noexcept {
		if( entry.m_viewer == m_viewer )
			return true;
		if( !entry.m_viewer || !m_viewer )
			return false;

		const frustum::camera_view_t camera{ light.origin, light.angles, light.zNear,
		                                     light.zFar,   light.fov,    light.m_flAspectRatio };
		frustum::frustum_t           volume{ };
		if( !frustum::camera_frustum( camera, volume ) )
			return false;
		for( const vec3_t& eye : { entry.m_viewer_eye, m_viewer_eye } )
			if( frustum::frusta_intersect( volume, frustum::box( eye - body_below, eye + body_above ) ) )
				return false;
		return true;
	}

	// CShadowDepthView::Draw sets ClearColor3ub( 255, 255, 255 ) and nothing
	// else that outlives its Push3DView/PopView; the main view clears with
	// that color when its camera is in solid space (out of bounds).
	void ShadowDepthReuse::repeat_draw_state( ) const noexcept {
		if( const sdk::RenderContextRef context{ m_materials } )
			context->ClearColor3ub( 255, 255, 255 );
	}

	bool P2SR_THISCALL_HOOK ShadowDepthReuse::UpdateShadowDepthTexture( void* self P2SR_EDX, void* color, void* depth,
	                                                                    const sdk::CViewSetup* view ) {
		ShadowDepthReuse* reuse    = m_instance;
		const auto        original = reuse ? reuse->m_update_depth.previous< update_depth_fn_t >( ) : nullptr;
		if( !original )
			return false;

		const sdk::client_globals_t* globals = reuse->m_globals ? *reuse->m_globals : nullptr;
		if( !depth || !view || !globals ) {
			reuse->m_rendered.fetch_add( 1, std::memory_order_relaxed );
			return original( self, color, depth, view );
		}

		// runs on the main thread inside ComputeShadowDepthTextures; the
		// queued render worker draws these in the same order.
		if( reuse->m_invalidate.exchange( false, std::memory_order_acq_rel ) )
			reuse->m_entries = { };

		const Qpc::tick_t now   = Qpc::now( );
		const int         frame = globals->framecount;
		const key_t       key   = make_key( *view );
		auto              entry = std::find_if( reuse->m_entries.begin( ), reuse->m_entries.end( ),
		                                        [ depth ]( const entry_t& candidate ) { return candidate.m_texture == depth; } );

		// the same light in the same texture: always reusable later in the same
		// frame, and across frames while its refresh interval has not elapsed.
		if( entry != reuse->m_entries.end( ) && reuse->enabled( ) && entry->m_frame >= 0 && entry->m_key == key ) {
			const int  fps   = reuse->m_max_fps.load( std::memory_order_relaxed );
			const bool fresh = fps > 0 && now - entry->m_time < Qpc::frequency( ) / fps;
			if( ( entry->m_frame == frame || fresh ) && reuse->shareable( *view, *entry ) ) {
				reuse->repeat_draw_state( );
				reuse->m_reused.fetch_add( 1, std::memory_order_relaxed );
				return true;
			}
		}

		const bool rendered = original( self, color, depth, view );
		reuse->m_rendered.fetch_add( 1, std::memory_order_relaxed );

		// track every render, even while disabled, so the texture's contents
		// are known when reuse is switched on mid-frame.
		if( entry == reuse->m_entries.end( ) ) {
			entry = std::min_element(
			    reuse->m_entries.begin( ), reuse->m_entries.end( ),
			    []( const entry_t& left, const entry_t& right ) { return left.m_time < right.m_time; } );
		}
		entry->m_texture    = depth;
		entry->m_frame      = rendered ? frame : -1;
		entry->m_time       = now;
		entry->m_key        = key;
		entry->m_viewer     = reuse->m_viewer;
		entry->m_viewer_eye = reuse->m_viewer_eye;

		entry->m_view = { { view->origin.x, view->origin.y, view->origin.z },
		                  { view->angles.x, view->angles.y, view->angles.z },
		                  view->fov,
		                  entry->m_frame };
		return rendered;
	}

	std::array< ShadowDepthReuse::light_view_t, 32 > ShadowDepthReuse::views( ) const noexcept {
		std::array< light_view_t, 32 > result{ };
		for( std::size_t index = 0; index < m_entries.size( ); ++index )
			result[ index ] = m_entries[ index ].m_texture ? m_entries[ index ].m_view : light_view_t{ };
		return result;
	}

}
