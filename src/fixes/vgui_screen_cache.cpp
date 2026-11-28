#include "vgui_screen_cache.h"

#include "address.h"
#include "fixes_signatures.h"
#include "interfaces.h"
#include "surface_drawing.h"

#include <cstring>

namespace p2sr {

	VguiScreenCache* VguiScreenCache::m_instance{ };

	VguiScreenCache::~VguiScreenCache( ) {
		remove( );
	}

	bool VguiScreenCache::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces, void** draw_model_slot ) {
		sdk::ISurface*        surface   = interfaces.surface( );
		sdk::IMaterialSystem* materials = interfaces.material_system( );
		if( m_instance || m_draw_panel.installed( ) || !modules.m_surface || !modules.m_material_system || !surface || !materials ||
		    !modules.m_client.contains( Address{ draw_model_slot }, sizeof( void* ) ) || !game::fixes( ) )
			return false;

		// IMatSystemSurface::DrawPanelIn3DSpace, its 3D StartDrawing, and the 2D
		// StartDrawing/FinishDrawing pair PaintTraverseEx calls around a panel.
		const game::fixes_signatures_t* game       = game::fixes( );
		const Address                   draw_panel = surface->DrawPanelIn3DSpaceAddress( );
		const Address                   start_3d   = modules.m_surface.find( game->surface_start_drawing_3d );
		const Address                   traverse   = surface->PaintTraverseExAddress( );
		const surface_drawing_t         drawing    = find_surface_drawing( modules.m_surface, traverse );
		if( !modules.m_surface.matches( draw_panel, game->surface_draw_panel_in_3d ) || !start_3d || !drawing.m_start ||
		    !modules.m_material_system.contains( materials->FindMaterialAddress( ) ) ||
		    !modules.m_material_system.contains( materials->CreateNamedRenderTargetAddress( ) ) )
			return false;
		if( !create_atlas( materials ) )
			return false;

		// C_VGuiScreen::DrawModel marks the DrawPanelIn3DSpace calls this cache
		// may take; every other caller (movie displays) keeps the stock path.
		void** model_slot = draw_model_slot;

		m_materials      = materials;
		m_start_3d       = start_3d.as< start_3d_fn_t >( );
		m_start_drawing  = drawing.m_start.as< start_drawing_fn_t >( );
		m_finish_drawing = drawing.m_finish.as< finish_drawing_fn_t >( );
		reset_atlas( );
		m_instance = this;
		if( !m_draw_panel.install( surface->DrawPanelIn3DSpaceSlot( ), reinterpret_cast< void* >( &DrawPanelIn3DSpace ) ) ||
		    !m_draw_model.install( model_slot, reinterpret_cast< void* >( &DrawModel ) ) ) {
			m_draw_panel.remove( );
			m_instance       = nullptr;
			m_materials      = nullptr;
			m_start_3d       = nullptr;
			m_start_drawing  = nullptr;
			m_finish_drawing = nullptr;
			return false;
		}
		return true;
	}

	int P2SR_THISCALL_HOOK VguiScreenCache::DrawModel( void* self P2SR_EDX, int flags, const void* instance ) {
		VguiScreenCache* cache    = m_instance;
		const auto       original = cache ? cache->m_draw_model.previous< draw_model_fn_t >( ) : nullptr;
		if( !original )
			return 0;

		cache->m_in_draw_model = true;
		const int result       = original( self, flags, instance );
		cache->m_in_draw_model = false;
		return result;
	}

	void VguiScreenCache::remove( ) {
		m_draw_model.remove( );
		m_draw_panel.remove( );
		m_in_draw_model = false;
		m_max_fps.store( 0, std::memory_order_relaxed );
		m_materials      = nullptr;
		m_start_3d       = nullptr;
		m_start_drawing  = nullptr;
		m_finish_drawing = nullptr;
		m_texture        = nullptr;
		m_material       = nullptr;
		m_texture_id     = -1;
		reset_atlas( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	// the atlas is a named render target sampled by a material. p2boost made
	// the material by writing a .vmt next to the game's and loading it with
	// FindMaterial, then created the render target with the material system's
	// allocation flag raised for that one call (a 2048x2048 BGRA8888 target
	// with a separate depth buffer, clamped, without mipmaps or LOD, sampled
	// by an UnlitGeneric material with $nocull, $nofog and $ignorez). the
	// client never writes into
	// the game folder, and building the material in memory (CreateMaterial
	// with engine KeyValues) needs reverse engineering not done yet, so this
	// fails closed before touching the material system.
	bool VguiScreenCache::create_atlas( sdk::IMaterialSystem* materials ) {
		static_cast< void >( materials );
		m_texture  = nullptr;
		m_material = nullptr;
		return false;
	}

	void VguiScreenCache::reset_atlas( ) noexcept {
		m_entries      = { };
		m_shelf_x      = 0;
		m_shelf_y      = 0;
		m_shelf_height = 0;
	}

	// first-fit shelves, left to right, top to bottom. a screen keeps its
	// rectangle while its panel and pixel size stay the same.
	VguiScreenCache::entry_t* VguiScreenCache::find_or_allocate( const void* panel, int width, int height, int atlas_width, int atlas_height ) {
		entry_t* free_slot = nullptr;
		for( entry_t& entry : m_entries ) {
			if( entry.m_panel == panel && entry.m_width == width && entry.m_height == height )
				return &entry;
			if( !entry.m_panel && !free_slot )
				free_slot = &entry;
		}
		if( width > atlas_width || height > atlas_height )
			return nullptr;

		// a full atlas holds rectangles of panels that were replaced; once the
		// stalest has gone a second without a draw, start over.
		if( !free_slot || ( m_shelf_x + width > atlas_width && m_shelf_y + m_shelf_height + height > atlas_height ) ) {
			const Qpc::tick_t now    = Qpc::now( );
			Qpc::tick_t       oldest = now;
			for( const entry_t& entry : m_entries )
				if( entry.m_panel && entry.m_used < oldest )
					oldest = entry.m_used;
			if( now - oldest < Qpc::frequency( ) )
				return nullptr;
			reset_atlas( );
			free_slot = &m_entries[ 0 ];
		}

		if( m_shelf_x + width > atlas_width ) {
			m_shelf_y += m_shelf_height;
			m_shelf_x      = 0;
			m_shelf_height = 0;
		}
		if( m_shelf_y + height > atlas_height )
			return nullptr;

		free_slot->m_panel   = panel;
		free_slot->m_x       = m_shelf_x;
		free_slot->m_y       = m_shelf_y;
		free_slot->m_width   = width;
		free_slot->m_height  = height;
		free_slot->m_time    = 0;
		free_slot->m_painted = false;
		m_shelf_x += width;
		if( height > m_shelf_height )
			m_shelf_height = height;
		return free_slot;
	}

	void P2SR_THISCALL_HOOK VguiScreenCache::DrawPanelIn3DSpace( void* self P2SR_EDX, void* panel, const float* matrix, int pixel_width, int pixel_height, float width, float height ) {
		VguiScreenCache* cache    = m_instance;
		const auto       original = cache ? cache->m_draw_panel.previous< draw_panel_fn_t >( ) : nullptr;
		if( !original )
			return;

		const int fps = cache->m_max_fps.load( std::memory_order_relaxed );
		if( fps <= 0 || !cache->m_in_draw_model || !panel || !matrix || pixel_width <= 0 || pixel_height <= 0 ) {
			original( self, panel, matrix, pixel_width, pixel_height, width, height );
			return;
		}

		const game::fixes_signatures_t* game         = game::fixes( );
		sdk::ITexture*                  texture      = cache->m_texture;
		const int                       atlas_width  = texture->GetActualWidth( );
		const int                       atlas_height = texture->GetActualHeight( );
		if( cache->m_invalidate.exchange( false, std::memory_order_acq_rel ) || atlas_width != cache->m_atlas_width || atlas_height != cache->m_atlas_height ) {
			cache->reset_atlas( );
			cache->m_atlas_width  = atlas_width;
			cache->m_atlas_height = atlas_height;
		}

		entry_t* entry = cache->find_or_allocate( panel, pixel_width, pixel_height, atlas_width, atlas_height );
		if( !entry ) {
			original( self, panel, matrix, pixel_width, pixel_height, width, height );
			return;
		}

		const Qpc::tick_t now = Qpc::now( );
		entry->m_used         = now;
		const bool due        = !entry->m_painted || now - entry->m_time >= Qpc::frequency( ) / fps;

		// the stock method: lay the panel out, take the render context, set the
		// panel's depth mode, and load the panel-to-world transform.
		auto* const   surface = static_cast< sdk::ISurface* >( self );
		auto* const   vpanel  = static_cast< sdk::VPanel* >( panel );
		const Address fields{ self };
		auto*         flags = fields.add( game->surface_paint_flags ).as< std::uint8_t* >( );
		surface->SolveTraverse( vpanel, false );
		const sdk::RenderContextRef context{ cache->m_materials };
		if( !context ) {
			original( self, panel, matrix, pixel_width, pixel_height, width, height );
			return;
		}
		context->BeginRender( );
		context->OverrideDepthEnable( true, false, true );
		*flags |= 2;
		cache->m_start_3d( self, matrix, pixel_width, pixel_height, width, height );

		if( due ) {
			// paint the panel in 2D into its rectangle of the full-screen
			// texture, keeping the panel's depth override: the texture's depth
			// buffer holds nothing meaningful, and image materials without
			// $ignorez would test against it. the surface clips against its
			// extents, which StartDrawing takes from the viewport origin; the
			// rectangle's paint runs from 0,0.
			context->PushRenderTargetAndViewport( texture, entry->m_x, entry->m_y, pixel_width, pixel_height );
			// the rectangle starts black: a panel's paint blends over whatever
			// is there, and the atlas is drawn opaque (the paint leaves no
			// usable alpha behind, so translucent or additive screen art ends
			// up composited over black rather than over the wall).
			context->ClearColor4ub( 0, 0, 0, 0 );
			context->ClearBuffers( true, false, false );
			cache->m_start_drawing( self );
			auto* extents = fields.add( game->surface_extents ).as< int* >( );
			extents[ 0 ]  = 0;
			extents[ 1 ]  = 0;
			extents[ 2 ]  = pixel_width;
			extents[ 3 ]  = pixel_height;
			if( sdk::IClientPanel* client = vpanel->Client( ) ) {
				client->Repaint( );
				client->PaintTraverse( true, false );
			}
			cache->m_finish_drawing( );
			context->PopRenderTargetAndViewport( );
			entry->m_time    = now;
			entry->m_painted = true;
			cache->m_painted.fetch_add( 1, std::memory_order_relaxed );
		} else {
			cache->m_reused.fetch_add( 1, std::memory_order_relaxed );
		}

		// draw the rectangle in the panel's place, as End3DPaint's
		// DrawFullScreenBuffer does: the atlas material on a lazily created
		// texture id, white, half-texel inset.
		if( cache->m_texture_id == -1 ) {
			cache->m_texture_id = surface->CreateNewTextureID( false );
			surface->DrawSetTextureMaterial( cache->m_texture_id, cache->m_material );
		}
		std::uint8_t color[ 4 ];
		std::memcpy( color, fields.add( game->surface_draw_color ).as< const void* >( ), sizeof( color ) );
		surface->DrawSetColor( 255, 255, 255, 255 );
		surface->DrawSetTexture( cache->m_texture_id );
		const float u0 = ( static_cast< float >( entry->m_x ) + 0.5f ) / static_cast< float >( atlas_width );
		const float v0 = ( static_cast< float >( entry->m_y ) + 0.5f ) / static_cast< float >( atlas_height );
		const float u1 = ( static_cast< float >( entry->m_x + pixel_width ) - 0.5f ) / static_cast< float >( atlas_width );
		const float v1 = ( static_cast< float >( entry->m_y + pixel_height ) - 0.5f ) / static_cast< float >( atlas_height );
		surface->DrawTexturedSubRect( 0, 0, pixel_width, pixel_height, u0, v0, u1, v1 );
		std::memcpy( fields.add( game->surface_draw_color ).as< void* >( ), color, sizeof( color ) );

		cache->m_finish_drawing( );
		context->OverrideDepthEnable( false, true, true );
		*flags &= static_cast< std::uint8_t >( ~2 );
		context->EndRender( );
	}

}
