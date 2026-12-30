#include "shadow_depth_reuse.h"

#include "callback.h"
#include "client.h"
#include "client/globals.h"
#include "fixes.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "game_display.h"
#include "projected_frustum.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	ShadowDepthReuse* ShadowDepthReuse::m_instance{ };

	namespace {
		// a player's body and held gun around the eye: the hull is 32 units wide and the eye 64 above the feet (28
		// crouched); generous on every side, since a miss only costs a re-render.
		constexpr vec3_t body_below{ 48.0f, 48.0f, 80.0f };
		constexpr vec3_t body_above{ 48.0f, 48.0f, 24.0f };

		// writes a light's fields one after the other into its key.
		struct key_writer_t {
			std::uint8_t* m_cursor{ };

			void append( const void* field, std::size_t length ) noexcept {
				std::memcpy( m_cursor, field, length );
				m_cursor += length;
			}

			void skip( std::size_t length ) noexcept {
				m_cursor += length;
			}
		};
	}

	ShadowDepthReuse::key_t ShadowDepthReuse::make_key( const sdk::CViewSetup& view ) noexcept {
		constexpr std::size_t ortho_size      = 4 * sizeof( float );
		constexpr std::size_t projection_size = offsetof( sdk::CViewSetup, m_unknown_bc ) -
		                                        offsetof( sdk::CViewSetup, fov );

		// the CViewSetup lives on ComputeShadowDepthTextures' stack without a constructor, so only the fields it writes
		// are compared.
		key_t        key{ };
		key_writer_t writer{ key.data( ) };

		writer.append( &view.width, sizeof( view.width ) );
		writer.append( &view.height, sizeof( view.height ) );
		writer.append( &view.m_bOrtho, 1 );

		// the ortho bounds are only written for an ortho light.
		if( view.m_bOrtho )
			writer.append( &view.m_OrthoLeft, ortho_size );
		else
			writer.skip( ortho_size );

		// m_bViewToProjectionOverride is a bool: the three bytes after it are leftover stack, equal between two views
		// of one frame but not across frames.
		writer.append( &view.m_bViewToProjectionOverride, 1 );
		writer.append( &view.fov, projection_size );
		writer.append( &view.m_draw_flags, 1 );

		return key;
	}

	ShadowDepthReuse::ShadowDepthReuse( )
	    : Feature{ "shadow_depth_reuse", "reuse depth maps another view rendered this frame" } {
		row( "Rendering", "Reuse shadow depth maps",
		     "Reuses shadow work the game already did this frame instead of doing it again." );
		performance( "performance_rendering" );
		goes_in( stage_t::display );
		needs< Fixes >( );
	}

	void ShadowDepthReuse::install( ) {
		// the cache says whose view each depth map is for. without that every view would count as the same viewer,
		// which is wrong in split screen.
		ProjectedShadowCache& cache = get< ProjectedShadowCache >( );
		if( !cache.works( ) ) {
			fail( "needs shadow_cache (it tells reuse whose view a depth map is for), which isn't installed" );
			return;
		}

		const Fixes& fixes = get< Fixes >( );
		m_globals          = &sdk::gpGlobals;
		m_materials        = fixes.interfaces( ).material_system( );
		m_entries          = { };
		m_instance         = this;

		// where the client draws one light's depth map.
		if( !m_globals || !m_UpdateShadowDepthTexture.install< &UpdateShadowDepthTexture >(
		                      &sdk::CViewRender::vmt->UpdateShadowDepthTexture, fixes.modules( ).m_client ) ) {
			fail( "optional shadow-depth reuse unavailable" );
			return;
		}

		cache.set_view_listener( member_callback< &ShadowDepthReuse::begin_view >, this );

		attach_display( get< GameDisplay >( ).handed_over( ) );
		listen< &ShadowDepthReuse::on_frame >( );
		listen< &ShadowDepthReuse::on_map_loaded >( );
	}

	void ShadowDepthReuse::attach_display( DisplayHooks* display ) {
		m_display = display;

		if( m_display )
			m_display->add_reset_listener( member_callback< &ShadowDepthReuse::invalidate >, this );
	}

	void ShadowDepthReuse::remove( ) {
		ProjectedShadowCache& cache = get< ProjectedShadowCache >( );
		cache.set_view_listener( nullptr, nullptr );
		cache.set_stable_depth_order( false );

		if( m_display )
			m_display->remove_reset_listener( this );

		m_UpdateShadowDepthTexture.remove( );
		m_display   = nullptr;
		m_globals   = nullptr;
		m_materials = nullptr;
		m_viewer    = nullptr;
		m_entries   = { };
		m_instance  = nullptr;
	}

	void ShadowDepthReuse::set_enabled( bool on ) {
		get< ProjectedShadowCache >( ).set_stable_depth_order( on );
	}

	std::string ShadowDepthReuse::detail( ) const {
		return std::to_string( m_rendered.load( std::memory_order_relaxed ) ) + " rendered, " +
		       std::to_string( m_reused.load( std::memory_order_relaxed ) ) + " reused";
	}

	void ShadowDepthReuse::on_frame( const frame_event_t& ) {
		m_pace.frame( Qpc::now( ) );
	}

	void ShadowDepthReuse::on_map_loaded( const map_loaded_event_t& ) {
		invalidate( );
	}

	void ShadowDepthReuse::begin_view( const sdk::CViewSetup* view ) noexcept {
		m_viewer     = view;
		m_viewer_eye = view ? view->origin : vec3_t{ };
	}

	bool ShadowDepthReuse::fresh( const entry_t& entry, int frame ) const noexcept {
		// drawn this frame.
		if( entry.m_frame == frame )
			return true;

		// or its refresh isn't due yet. it comes a frame early when it would share its frame with the partner's view.
		const int fps = m_max_fps.load( std::memory_order_relaxed );
		return fps > 0 && !m_pace.due( entry.m_time, Qpc::frequency( ) / fps, get< PartnerView >( ).redraws_next( ) );
	}

	// C_Portal_Player isn't drawn in its own view, depth maps included, so a map from one player's view lacks that
	// player's body and has the other's. another view may take it only when neither body can be in the light.
	bool ShadowDepthReuse::shareable( const sdk::CViewSetup& light, const entry_t& entry ) const noexcept {
		// the view it was drawn for can always take it.
		if( entry.m_viewer == m_viewer )
			return true;

		if( !entry.m_viewer || !m_viewer )
			return false;

		// what the light shines on.
		frustum::camera_view_t camera{ };
		camera.m_origin       = light.origin;
		camera.m_angles       = light.angles;
		camera.m_near_z       = light.zNear;
		camera.m_far_z        = light.zFar;
		camera.m_fov          = light.fov;
		camera.m_aspect_ratio = light.m_flAspectRatio;

		frustum::frustum_t volume{ };
		if( !frustum::camera_frustum( camera, volume ) )
			return false;

		// is either player's body in it?
		for( const vec3_t& eye : { entry.m_viewer_eye, m_viewer_eye } )
			if( frustum::frusta_intersect( volume, frustum::box( eye - body_below, eye + body_above ) ) )
				return false;

		return true;
	}

	// CShadowDepthView::Draw sets ClearColor3ub( 255, 255, 255 ) and nothing else that outlives its Push3DView/PopView;
	// the main view clears with that color when its camera is in solid space (out of bounds).
	void ShadowDepthReuse::repeat_draw_state( ) const noexcept {
		if( const sdk::RenderContextRef context{ m_materials } )
			context->ClearColor3ub( 255, 255, 255 );
	}

	bool ShadowDepthReuse::UpdateShadowDepthTexture( sdk::CViewRender* render, void* color, void* depth,
	                                                 const sdk::CViewSetup* view ) {
		ShadowDepthReuse* reuse = m_instance;
		if( !reuse )
			return m_UpdateShadowDepthTexture.original( render, color, depth, view );

		const sdk::CGlobalVarsBase* globals = reuse->m_globals ? *reuse->m_globals : nullptr;
		if( !depth || !view || !globals ) {
			reuse->m_rendered.fetch_add( 1, std::memory_order_relaxed );
			return m_UpdateShadowDepthTexture.original( render, color, depth, view );
		}

		// drop the maps invalidate( ) gave up. this is the main thread, inside ComputeShadowDepthTextures; the queued
		// render worker draws these in the same order.
		if( reuse->m_invalidate.exchange( false, std::memory_order_acq_rel ) )
			reuse->m_entries = { };

		const int   frame = globals->framecount;
		const key_t key   = make_key( *view );

		// what does this texture hold already?
		auto entry = std::find_if( reuse->m_entries.begin( ), reuse->m_entries.end( ),
		                           [ depth ]( const entry_t& candidate ) { return candidate.m_texture == depth; } );

		// the same light, still fresh and the same for this view: leave the texture as it is.
		const bool same_light = entry != reuse->m_entries.end( ) && entry->m_frame >= 0 && entry->m_key == key;
		const bool reusable   = same_light && reuse->on( ) && reuse->fresh( *entry, frame );

		if( reusable && reuse->shareable( *view, *entry ) ) {
			reuse->repeat_draw_state( );
			reuse->m_reused.fetch_add( 1, std::memory_order_relaxed );

			return true;
		}

		const bool rendered = m_UpdateShadowDepthTexture.original( render, color, depth, view );
		reuse->m_rendered.fetch_add( 1, std::memory_order_relaxed );

		// track every render, even while disabled, so the texture's contents are known when reuse is switched on
		// mid-frame. a new texture takes the oldest entry.
		if( entry == reuse->m_entries.end( ) ) {
			entry = std::min_element(
			    reuse->m_entries.begin( ), reuse->m_entries.end( ),
			    []( const entry_t& left, const entry_t& right ) { return left.m_time < right.m_time; } );
		}

		entry->m_texture    = depth;
		entry->m_frame      = rendered ? frame : -1;
		entry->m_time       = reuse->m_pace.start( );
		entry->m_key        = key;
		entry->m_viewer     = reuse->m_viewer;
		entry->m_viewer_eye = reuse->m_viewer_eye;

		return rendered;
	}

	// -- shadow_depth_fps --

	ShadowDepthRate::ShadowDepthRate( )
	    : Feature{ "shadow_depth_fps",
	               "also reuse shadow-depth maps across frames, refreshed this often (0 = off; Run mode needs 30 or "
	               "more)" } {
		row( "Rendering", "Shadow refresh rate",
		     "About how many times a second shadows are redrawn. Lower is faster, 0 redraws every frame. Runs: 0, or 30 "
		     "and up." );
		performance( );
		range( 0, 1000, 120 );
		run_minimum( 30 );
		goes_in( stage_t::display );
		needs< ShadowDepthReuse >( );
	}

	void ShadowDepthRate::follow( ) {
		get< ShadowDepthReuse >( ).set_max_fps( on( ) ? value( ) : 0 );
	}

	std::string ShadowDepthRate::detail( ) const {
		return get< ShadowDepthReuse >( ).detail( );
	}

}
