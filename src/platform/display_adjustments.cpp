#include "display_adjustments.h"

#include "console.h"
#include "d3d9_util.h"
#include "game_profile.h"
#include "monitor_gamma_shader.h"
#include "pattern.h"
#include "platform_signatures.h"
#include "vmt.h"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace p2sr {
	namespace {
		constexpr float neutral_monitor_gamma{ 2.2f };
		constexpr float gamma_epsilon{ 0.001f };

		// IDirect3DDevice9::SetViewport, the same slot on both OSes (d3d9.h's
		// order; docs/re/display_adjustments.md).
		constexpr std::size_t set_viewport_slot{ 47 };

		bool same_rect( const RECT& left, const RECT& right ) noexcept {
			return left.left == right.left && left.top == right.top && left.right == right.right && left.bottom == right.bottom;
		}
	}

	DisplayAdjustments* DisplayAdjustments::m_instance{ };

	// the hooked SetViewport's original. it outlives remove( ), as the render
	// hook's do: a hook installed on top of ours keeps ours in the chain.
	std::atomic< DisplayAdjustments::set_viewport_fn_t > DisplayAdjustments::m_original_set_viewport{ };

	bool viewport_scale_active( float scale ) noexcept {
		return scale < 1.0f - gamma_epsilon;
	}

	D3DVIEWPORT9 clamp_degenerate_viewport( const D3DVIEWPORT9& viewport ) noexcept {
		D3DVIEWPORT9 clamped = viewport;
		if( clamped.Width == 0 || clamped.Height == 0 ) {
			clamped.Width  = 1;
			clamped.Height = 1;
		}
		return clamped;
	}

	bool viewport_commit_patch( const std::uint8_t* code, const char* signature, std::vector< std::uint8_t >& expected, std::vector< std::uint8_t >& patched ) {
		if( !code || !signature )
			return false;

		const pattern::bytes_t bytes = pattern::parse( signature );
		std::size_t            branches[ 2 ]{ };
		std::size_t            count = 0;
		for( std::size_t i = 0; i + 1 < bytes.size( ); ++i ) {
			if( bytes[ i ].m_wildcard || bytes[ i ].m_value != 0x74 || !bytes[ i + 1 ].m_wildcard )
				continue;
			if( count == 2 )
				return false;
			branches[ count++ ] = i;
		}
		if( count != 2 )
			return false;

		expected.assign( code, code + branches[ 1 ] + 2 );
		patched = expected;
		for( const std::size_t branch : branches ) {
			patched[ branch ]     = 0x90;
			patched[ branch + 1 ] = 0x90;
		}
		return true;
	}

	float monitor_gamma_curve( float monitor_gamma ) noexcept {
		return std::clamp( monitor_gamma, 1.6f, 2.6f ) / neutral_monitor_gamma;
	}

	bool final_pass( bool windowed, float monitor_gamma, float intensity, final_pass_t& pass ) noexcept {
		const float gamma          = std::clamp( monitor_gamma, 1.6f, 2.6f );
		const float multiplier     = std::clamp( intensity, min_intensity, max_intensity );
		const bool  gamma_active   = windowed && std::fabs( gamma - neutral_monitor_gamma ) > gamma_epsilon;
		const bool  intensity_live = std::fabs( multiplier - 1.0f ) > gamma_epsilon;
		if( !gamma_active && !intensity_live )
			return false;

		pass.m_curve     = gamma_active ? monitor_gamma_curve( gamma ) : 1.0f;
		pass.m_intensity = multiplier;
		return true;
	}

	bool scaled_viewport_rect( const D3DVIEWPORT9&    viewport,
	                           const D3DSURFACE_DESC& target,
	                           float                  scale,
	                           viewport_scale_t&      result ) noexcept {
		if( scale <= 0.0f || scale >= 1.0f - gamma_epsilon || viewport.Width < 16 || viewport.Height < 16 )
			return false;

		unsigned int width  = std::max( 1u, static_cast< unsigned int >( std::lround( viewport.Width / scale ) ) );
		unsigned int height = std::max( 1u, static_cast< unsigned int >( std::lround( viewport.Height / scale ) ) );
		if( width <= viewport.Width || height <= viewport.Height )
			return false;
		if( viewport.X + width > target.Width + 1u || viewport.Y + height > target.Height + 1u )
			return false;

		// lround can leave the destination a pixel or two short of the target
		// edge at non-even scales; that stale strip of the previous frame would
		// show through beside the expanded image. snap to the exact edge.
		const LONG dest_right  = static_cast< LONG >( viewport.X + width );
		const LONG dest_bottom = static_cast< LONG >( viewport.Y + height );
		if( dest_right < static_cast< LONG >( target.Width ) && static_cast< LONG >( target.Width ) - dest_right <= 2 )
			width += static_cast< unsigned int >( static_cast< LONG >( target.Width ) - dest_right );
		if( dest_bottom < static_cast< LONG >( target.Height ) && static_cast< LONG >( target.Height ) - dest_bottom <= 2 )
			height += static_cast< unsigned int >( static_cast< LONG >( target.Height ) - dest_bottom );

		result.m_source      = { static_cast< LONG >( viewport.X ),
		                         static_cast< LONG >( viewport.Y ),
		                         static_cast< LONG >( viewport.X + viewport.Width ),
		                         static_cast< LONG >( viewport.Y + viewport.Height ) };
		result.m_destination = { static_cast< LONG >( viewport.X ),
		                         static_cast< LONG >( viewport.Y ),
		                         static_cast< LONG >( viewport.X + width ),
		                         static_cast< LONG >( viewport.Y + height ) };
		return true;
	}

	DisplayAdjustments::~DisplayAdjustments( ) {
		remove( );
	}

	bool DisplayAdjustments::install( sdk::ICvar* cvar ) {
		if( m_installed )
			return true;
		if( m_instance || !m_commands.connect( cvar ) )
			return false;

		m_monitor_gamma  = m_commands.find_variable( "mat_monitorgamma" );
		m_viewport_scale = m_commands.find_variable( "mat_viewportscale" );
		if( !m_monitor_gamma || !m_viewport_scale ) {
			m_commands.disconnect( );
			return false;
		}

		m_instance = this;
		// p2boost's r_intensity command; the Video page's row runs it.
		m_commands.add( "r_intensity", "Scale final-frame RGB brightness (0.0 to 2.0, 1.0 neutral).", &IntensityCommand );
		// a cheat in the client module, so without this the Video page's
		// Render scale couldn't set it outside sv_cheats. it only changes how
		// the picture is drawn. remove( ) restores the flag.
		m_commands.remove_flags( "mat_viewportscale", cvar_flag_cheat );
		m_installed = true;
		return true;
	}

	bool DisplayAdjustments::attach( IDirect3DDevice9* device, const portal2_modules_t& modules ) {
		if( available( ) )
			return true;
		if( !m_installed || !device )
			return false;

		// the swap chain's mode now; every later change comes through Reset.
		com_ptr< IDirect3DSwapChain9 > swap_chain;
		D3DPRESENT_PARAMETERS          parameters{ };
		if( SUCCEEDED( device->GetSwapChain( 0, swap_chain.put( ) ) ) && swap_chain && SUCCEEDED( swap_chain->GetPresentParameters( &parameters ) ) )
			m_windowed.store( parameters.Windowed != FALSE, std::memory_order_relaxed );

		m_device            = device;
		void** set_viewport = vmt_slot( device, set_viewport_slot );
		// published before the slot changes, so a hooked call never finds it unset.
		if( set_viewport && *set_viewport != reinterpret_cast< void* >( &SetViewport ) )
			m_original_set_viewport.store( reinterpret_cast< set_viewport_fn_t >( *set_viewport ), std::memory_order_release );
		if( !m_set_viewport.install( set_viewport, reinterpret_cast< void* >( &SetViewport ) ) ) {
			m_device = nullptr;
			return false;
		}

		find_viewport_commit( modules );
		m_attached.store( true, std::memory_order_release );
		return true;
	}

	void DisplayAdjustments::find_viewport_commit( const portal2_modules_t& modules ) {
		// CommitSetViewports guards both dimensions with a je each (Windows:
		// cmp [esi+8],0 / cmp [esi+0xc],0; Linux: test edx,edx / test
		// eax,eax), so the D3D9 device never sees the hidden slot's 0-size
		// viewport and keeps the fullscreen boundary viewport active. NOPing
		// both falls through to the device dispatch so the degenerate rect
		// reaches the device, where SetViewport clamps it to one pixel. only
		// found here: sync_viewport_commit( ) applies it while the scale is
		// below 1 (#1014).
		const char*   signature = game::portal2_platform_signatures( ).viewport_commit_skip;
		const Address commit    = modules.m_shader_api.find( signature );
		if( commit && viewport_commit_patch( commit.as< const std::uint8_t* >( ), signature, m_viewport_commit_expected, m_viewport_commit_patched ) )
			m_viewport_commit_address = commit.as< void* >( );
	}

	void DisplayAdjustments::sync_viewport_commit( ) {
		// render thread, between frames: the shader API commits viewports on
		// this thread, so none is running through the patched bytes now.
		const bool wanted = m_viewport_commit_address && viewport_scale_active( m_viewport_scale->value_float( ) );
		if( wanted == m_viewport_commit.installed( ) )
			return;
		if( wanted ? !m_viewport_commit.install( m_viewport_commit_address, m_viewport_commit_expected, m_viewport_commit_patched )
		           : !m_viewport_commit.remove( ) )
			m_viewport_commit_address = nullptr;  // the bytes changed under us; stop trying.
	}

	void DisplayAdjustments::remove( ) {
		m_attached.store( false, std::memory_order_release );
		m_viewport_commit.remove( );
		m_set_viewport.remove( );
		release_resources( );
		m_commands.disconnect( );
		m_monitor_gamma           = nullptr;
		m_viewport_scale          = nullptr;
		m_device                  = nullptr;
		m_scaled_view             = { };
		m_scaled_view_pending     = false;
		m_internal_viewport       = false;
		m_installed               = false;
		m_viewport_commit_address = nullptr;
		m_intensity.store( 1.0f, std::memory_order_relaxed );
		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_CDECL DisplayAdjustments::IntensityCommand( const sdk::CCommand& command ) {
		DisplayAdjustments* instance = m_instance;
		if( !instance )
			return;

		if( command.ArgC( ) == 1 ) {
			console_print( "[p2sr] r_intensity = %g (0.0 to 2.0, 1.0 neutral)\n", instance->intensity( ) );
			return;
		}

		char*       end   = nullptr;
		const float value = std::strtof( command.Arg( 1 ), &end );
		if( command.ArgC( ) != 2 || end == command.Arg( 1 ) || *end != '\0' || std::isnan( value ) || value < min_intensity || value > max_intensity ) {
			console_print( "[p2sr] usage: r_intensity <0.0..2.0>\n" );
			return;
		}

		instance->set_intensity( value );
		console_print( "[p2sr] r_intensity = %g\n", instance->intensity( ) );
	}

	bool DisplayAdjustments::ensure_copy_target( IDirect3DDevice9* device, const D3DSURFACE_DESC& description ) {
		if( m_copy_texture && m_copy_width == description.Width && m_copy_height == description.Height &&
		    m_copy_format == description.Format )
			return true;

		release_resources( );
		if( FAILED( device->CreateTexture( description.Width,
		                                   description.Height,
		                                   1,
		                                   D3DUSAGE_RENDERTARGET,
		                                   description.Format,
		                                   D3DPOOL_DEFAULT,
		                                   m_copy_texture.put( ),
		                                   nullptr ) ) )
			return false;

		m_copy_width  = description.Width;
		m_copy_height = description.Height;
		m_copy_format = description.Format;
		return true;
	}

	bool DisplayAdjustments::ensure_upscale_target( IDirect3DDevice9* device, LONG width, LONG height ) {
		const LONG padded_width  = width + 2;
		const LONG padded_height = height + 2;
		if( m_upscale_texture && m_upscale_width == static_cast< unsigned int >( padded_width ) &&
		    m_upscale_height == static_cast< unsigned int >( padded_height ) )
			return true;

		// one pixel of black padding on every side gives the linear expansion
		// a guaranteed-clean sample at the source boundary. the region outside
		// the source rect is cleared once here and never written again, so the
		// border stays black even when the scale changes mid-frame.
		m_upscale_texture.reset( );
		D3DSURFACE_DESC description{ };
		if( !back_buffer_description( device, description ) )
			return false;

		if( FAILED( device->CreateTexture( static_cast< UINT >( padded_width ),
		                                   static_cast< UINT >( padded_height ),
		                                   1,
		                                   D3DUSAGE_RENDERTARGET,
		                                   description.Format,
		                                   D3DPOOL_DEFAULT,
		                                   m_upscale_texture.put( ),
		                                   nullptr ) ) )
			return false;

		m_upscale_width  = static_cast< unsigned int >( padded_width );
		m_upscale_height = static_cast< unsigned int >( padded_height );

		// clear the padding while the surface is bound, then restore the
		// device's original render target so the engine's next draw is safe.
		com_ptr< IDirect3DSurface9 > surface;
		com_ptr< IDirect3DSurface9 > previous_target;
		if( SUCCEEDED( m_upscale_texture->GetSurfaceLevel( 0, surface.put( ) ) ) && surface &&
		    SUCCEEDED( device->GetRenderTarget( 0, previous_target.put( ) ) ) ) {
			const D3DVIEWPORT9 padded_viewport{ 0, 0, m_upscale_width, m_upscale_height, 0.0f, 1.0f };
			m_internal_viewport = true;
			device->SetViewport( &padded_viewport );
			device->SetRenderTarget( 0, surface.get( ) );
			device->Clear( 0, nullptr, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0 );
			device->SetRenderTarget( 0, previous_target.get( ) );
			m_internal_viewport = false;
		}
		return true;
	}

	bool DisplayAdjustments::ensure_gamma_resources( IDirect3DDevice9* device ) {
		if( !m_gamma_shader &&
		    FAILED( device->CreatePixelShader( reinterpret_cast< const DWORD* >( monitor_gamma_shader ), m_gamma_shader.put( ) ) ) )
			return false;
		if( !m_state_block && FAILED( device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) )
			return false;
		return true;
	}

	bool DisplayAdjustments::copy_back_buffer( IDirect3DDevice9*    device,
	                                           const RECT*          source,
	                                           const RECT*          destination,
	                                           D3DTEXTUREFILTERTYPE filter ) {
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		D3DSURFACE_DESC                    description{ };
		com_ptr< IDirect3DSurface9 >       copy_surface;
		if( !surface || FAILED( surface->GetDesc( &description ) ) || !ensure_copy_target( device, description ) ||
		    FAILED( m_copy_texture->GetSurfaceLevel( 0, copy_surface.put( ) ) ) || !copy_surface )
			return false;

		const RECT  full_target{ 0, 0, static_cast< LONG >( description.Width ), static_cast< LONG >( description.Height ) };
		const RECT* copy_destination = destination ? destination : &full_target;
		return SUCCEEDED( device->StretchRect( surface.get( ), source, copy_surface.get( ), copy_destination, filter ) );
	}

	bool DisplayAdjustments::restore_back_buffer( IDirect3DDevice9* device ) {
		if( !m_copy_texture )
			return false;

		com_ptr< IDirect3DSurface9 >       copy_surface;
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		if( surface && SUCCEEDED( m_copy_texture->GetSurfaceLevel( 0, copy_surface.put( ) ) ) && copy_surface &&
		    SUCCEEDED( device->StretchRect( copy_surface.get( ), nullptr, surface.get( ), nullptr, D3DTEXF_NONE ) ) )
			return true;

		// reverse StretchRect support is driver-dependent, and a multisampled
		// destination can reject it. an identity draw restores the same source.
		return draw_fullscreen_copy( device, 1.0f, 1.0f );
	}

	bool DisplayAdjustments::apply_viewport_scale( IDirect3DDevice9* device, const viewport_scale_t& view ) {
		// p2boost also waits for mat_viewportupscale here; the client always
		// expands a scaled view back to its slot (docs/decisions.md).
		if( !m_viewport_scale )
			return false;

		if( !viewport_scale_active( m_viewport_scale->value_float( ) ) )
			return false;

		const LONG source_width  = view.m_source.right - view.m_source.left;
		const LONG source_height = view.m_source.bottom - view.m_source.top;
		if( source_width <= 0 || source_height <= 0 )
			return false;

		// stage the scaled scene in a source-sized texture wrapped in a one-pixel
		// black border. the linear expansion then samples only scene pixels (or
		// the border) instead of whatever the back buffer holds beside the source
		// rect, which otherwise bleeds stale content into the expanded edges.
		if( !ensure_upscale_target( device, source_width, source_height ) )
			return false;

		com_ptr< IDirect3DSurface9 >       stage_surface;
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		if( !surface || FAILED( m_upscale_texture->GetSurfaceLevel( 0, stage_surface.put( ) ) ) || !stage_surface )
			return false;

		const RECT stage_rect{ 1, 1, source_width + 1, source_height + 1 };
		return SUCCEEDED( device->StretchRect( surface.get( ), &view.m_source, stage_surface.get( ), &stage_rect, D3DTEXF_NONE ) ) &&
		       SUCCEEDED( device->StretchRect( stage_surface.get( ), &stage_rect, surface.get( ), &view.m_destination, D3DTEXF_LINEAR ) );
	}

	// D3D9 interprets Clear pRects relative to the current viewport, which at
	// viewport-boundary time is still the scaled 3D rect (or one of the engine's
	// 1px border-clear rects). normalize to the full back buffer before the
	// clear and restore afterwards, so the rects always land where the
	// expansion expects them.
	void DisplayAdjustments::clear_back_buffer_rects( IDirect3DDevice9* device, const D3DRECT* rects, DWORD count ) {
		if( !device || !rects || !count )
			return;

		D3DVIEWPORT9    previous{ };
		const bool      has_previous = SUCCEEDED( device->GetViewport( &previous ) );
		D3DSURFACE_DESC description{ };
		if( !back_buffer_description( device, description ) )
			return;

		const D3DVIEWPORT9 fullscreen{ 0, 0, description.Width, description.Height, 0.0f, 1.0f };
		m_internal_viewport = true;
		device->SetViewport( &fullscreen );
		device->Clear( count, rects, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0 );
		if( has_previous )
			device->SetViewport( &previous );
		m_internal_viewport = false;
	}

	bool DisplayAdjustments::draw_fullscreen_copy( IDirect3DDevice9* device, float curve_value, float intensity ) {
		if( !m_copy_texture || !m_gamma_shader || !m_state_block || FAILED( m_state_block->Capture( ) ) )
			return false;

		const D3DVIEWPORT9 viewport{ 0, 0, m_copy_width, m_copy_height, 0.0f, 1.0f };
		const float        curve[ 4 ]{ curve_value, intensity, 0.0f, 0.0f };

		m_internal_viewport = true;
		device->SetViewport( &viewport );
		m_internal_viewport = false;
		device->SetVertexShader( nullptr );
		device->SetPixelShader( m_gamma_shader.get( ) );
		device->SetTexture( 0, m_copy_texture.get( ) );
		device->SetPixelShaderConstantF( 0, curve, 1 );
		device->SetRenderState( D3DRS_ZENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, 0 );
		device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT );
		const bool drawn =
		    draw_screen_quad( device, screen_quad( 0.0f, 0.0f, static_cast< float >( m_copy_width ), static_cast< float >( m_copy_height ) ) );

		// restore state even after a failed draw; callers only need to know
		// whether this pass actually copied pixels.
		m_state_block->Apply( );
		return drawn;
	}

	bool DisplayAdjustments::draw_final_pass( IDirect3DDevice9* device ) {
		if( !m_monitor_gamma || !available( ) )
			return false;

		// neutral values (and, in exclusive fullscreen, any Brightness) end
		// here: one comparison per frame, nothing created or copied.
		final_pass_t pass{ };
		if( !final_pass( m_windowed.load( std::memory_order_relaxed ), m_monitor_gamma->value_float( ), m_intensity.load( std::memory_order_relaxed ), pass ) )
			return false;
		if( !copy_back_buffer( device, nullptr, nullptr, D3DTEXF_NONE ) || !ensure_gamma_resources( device ) || !draw_fullscreen_copy( device, pass.m_curve, pass.m_intensity ) )
			return false;

		m_gamma_passes.fetch_add( 1, std::memory_order_relaxed );
		return true;
	}

	void DisplayAdjustments::release_resources( ) {
		m_state_block.reset( );
		m_gamma_shader.reset( );
		m_copy_texture.reset( );
		m_upscale_texture.reset( );
		m_copy_width     = 0;
		m_copy_height    = 0;
		m_copy_format    = D3DFMT_UNKNOWN;
		m_upscale_width  = 0;
		m_upscale_height = 0;
	}

	void DisplayAdjustments::begin_present( IDirect3DDevice9* device ) {
		if( !available( ) )
			return;

		sync_viewport_commit( );
		if( !m_scaled_view_pending )
			return;

		// a full-screen destination has nothing to expand into.
		D3DSURFACE_DESC description{ };
		const bool      subview = back_buffer_description( device, description ) &&
		                     !same_rect( m_scaled_view.m_destination,
		                                 RECT{ 0, 0, static_cast< LONG >( description.Width ), static_cast< LONG >( description.Height ) } );
		if( subview && apply_viewport_scale( device, m_scaled_view ) )
			m_viewport_passes.fetch_add( 1, std::memory_order_relaxed );
		m_scaled_view_pending = false;
	}

	// present only the corrected pixels. restoring the captured linear frame
	// prevents retained loading frames from feeding the gamma pass repeatedly.
	void DisplayAdjustments::end_present( IDirect3DDevice9* device, bool drawn ) {
		if( drawn )
			restore_back_buffer( device );
	}

	void DisplayAdjustments::before_reset( const D3DPRESENT_PARAMETERS* parameters ) {
		release_resources( );
		m_scaled_view         = { };
		m_scaled_view_pending = false;
		// a switch between a window and exclusive fullscreen is a Reset; DXVK
		// applies the game's gamma ramp again under the new mode.
		if( parameters )
			m_windowed.store( parameters->Windowed != FALSE, std::memory_order_relaxed );
		for( auto& slot : m_reset_listeners )
			if( const auto listener = slot.m_listener.load( std::memory_order_acquire ) )
				listener( slot.m_context );
	}

	bool DisplayAdjustments::add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept {
		for( auto& slot : m_reset_listeners ) {
			if( slot.m_listener.load( std::memory_order_acquire ) )
				continue;
			slot.m_context = context;
			slot.m_listener.store( listener, std::memory_order_release );
			return true;
		}
		return false;
	}

	void DisplayAdjustments::remove_reset_listener( void* context ) noexcept {
		for( auto& slot : m_reset_listeners )
			if( slot.m_context == context )
				slot.m_listener.store( nullptr, std::memory_order_release );
	}

	void DisplayAdjustments::finish_scaled_view( IDirect3DDevice9* device, const RECT& destination ) {
		if( !m_scaled_view_pending || !same_rect( destination, m_scaled_view.m_destination ) )
			return;

		if( apply_viewport_scale( device, m_scaled_view ) )
			m_viewport_passes.fetch_add( 1, std::memory_order_relaxed );
		m_scaled_view_pending = false;
	}

	HRESULT P2SR_STDCALL DisplayAdjustments::SetViewport( IDirect3DDevice9* device, const D3DVIEWPORT9* viewport ) {
		DisplayAdjustments* instance = m_instance;
		const auto          next     = m_original_set_viewport.load( std::memory_order_acquire );
		if( !instance || !instance->available( ) || instance->m_internal_viewport || !viewport || !instance->m_viewport_scale || device != instance->m_device )
			return next( device, viewport );

		// the default value is 1.0, so ordinary gameplay takes this inexpensive
		// branch without querying COM surfaces on every SetViewport call, and
		// the viewport reaches the device exactly as the game set it (#1014).
		const float scale = std::clamp( instance->m_viewport_scale->value_float( ), 1.0f / 640.0f, 1.0f );
		if( !viewport_scale_active( scale ) )
			return next( device, viewport );

		// With ss_force_primary_fullscreen the hidden secondary slot is a 1x1 box
		// at the corner. After viewport scaling that becomes a 0-size viewport,
		// which the engine's CommitSetViewports normally swallows. the companion
		// engine patch forwards it to the device, and D3D9 rejects a zero rect and
		// keeps the previous (fullscreen) one. clamp the degenerate rect to one
		// pixel so the hidden 3D scene clips to nothing, exactly as intended.
		const D3DVIEWPORT9 clamped = clamp_degenerate_viewport( *viewport );
		viewport                   = &clamped;

		D3DSURFACE_DESC description{ };
		if( back_buffer_is_target( device, description ) ) {
			const RECT incoming{ static_cast< LONG >( viewport->X ),
			                     static_cast< LONG >( viewport->Y ),
			                     static_cast< LONG >( viewport->X + viewport->Width ),
			                     static_cast< LONG >( viewport->Y + viewport->Height ) };

			viewport_scale_t candidate{ };
			const bool       scaled = scaled_viewport_rect( *viewport, description, scale, candidate );

			// Source never clears color. blank the whole scaled slot once per
			// frame, before its 3D scene paints: pixels below or beside the scaled
			// viewport would otherwise freeze the previous fullscreen frame there
			// forever, and unpainted pixels inside it would feed the expansion
			// feedback loop.
			if( scaled && !instance->m_scaled_view_pending ) {
				const D3DRECT region{ candidate.m_destination.left,
				                      candidate.m_destination.top,
				                      candidate.m_destination.right,
				                      candidate.m_destination.bottom };
				instance->clear_back_buffer_rects( device, &region, 1 );
			}
			if( scaled ) {
				instance->m_scaled_view         = candidate;
				instance->m_scaled_view_pending = true;
			}

			// the next unscaled viewport marks the exact boundary between 3D and
			// native-resolution HUD work for this split-screen slot.
			instance->finish_scaled_view( device, incoming );
		}

		return next( device, viewport );
	}

}
