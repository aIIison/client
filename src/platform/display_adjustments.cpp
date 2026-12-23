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

		// below this a view is one of the engine's own small viewports, never a scaled scene.
		constexpr DWORD min_scaled_side{ 16 };

		RECT rect_at( DWORD x, DWORD y, DWORD width, DWORD height ) noexcept {
			return { static_cast< LONG >( x ), static_cast< LONG >( y ), static_cast< LONG >( x + width ),
			         static_cast< LONG >( y + height ) };
		}

		bool same_rect( const RECT& left, const RECT& right ) noexcept {
			return left.left == right.left && left.top == right.top && left.right == right.right &&
			       left.bottom == right.bottom;
		}

		// one side of a scaled view at its full size; 0 when that doesn't fit the target.
		// rounding can leave it a pixel or two short of the target's edge, where a strip of
		// the previous frame would show beside the picture: it then reaches the edge.
		DWORD expanded_side( DWORD offset, DWORD side, DWORD target, float scale ) noexcept {
			const DWORD full = static_cast< DWORD >( std::lround( side / scale ) );
			const DWORD end  = offset + full;
			if( full <= side || end > target + 1 )
				return 0;

			return end < target && target - end <= 2 ? target - offset : full;
		}

		bool create_render_target( IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format,
		                           com_ptr< IDirect3DTexture9 >& texture ) {
			return SUCCEEDED( device->CreateTexture( width, height, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT,
			                                         texture.put( ), nullptr ) );
		}

		com_ptr< IDirect3DSurface9 > surface_of( const com_ptr< IDirect3DTexture9 >& texture ) {
			com_ptr< IDirect3DSurface9 > surface;
			if( texture )
				texture->GetSurfaceLevel( 0, surface.put( ) );

			return surface;
		}
	}

	DisplayAdjustments* DisplayAdjustments::m_instance{ };

	// outlives remove( ), as the render hook's originals do: a hook installed on top of ours
	// keeps ours in the chain.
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

	bool viewport_commit_patch( const std::uint8_t* code, const char* signature, std::vector< std::uint8_t >& expected,
	                            std::vector< std::uint8_t >& patched ) {
		if( !code || !signature )
			return false;

		const pattern::bytes_t bytes = pattern::parse( signature );
		std::size_t            branches[ 2 ]{ };
		std::size_t            count = 0;
		for( std::size_t index = 0; index + 1 < bytes.size( ); ++index ) {
			if( bytes[ index ].m_wildcard || bytes[ index ].m_value != 0x74 || !bytes[ index + 1 ].m_wildcard )
				continue;

			if( count == 2 )
				return false;

			branches[ count++ ] = index;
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
		const float gamma            = std::clamp( monitor_gamma, 1.6f, 2.6f );
		const float multiplier       = std::clamp( intensity, min_intensity, max_intensity );
		const bool  gamma_active     = windowed && std::fabs( gamma - neutral_monitor_gamma ) > gamma_epsilon;
		const bool  intensity_active = std::fabs( multiplier - 1.0f ) > gamma_epsilon;
		if( !gamma_active && !intensity_active )
			return false;

		pass.m_curve     = gamma_active ? monitor_gamma_curve( gamma ) : 1.0f;
		pass.m_intensity = multiplier;

		return true;
	}

	bool scaled_viewport_rect( const D3DVIEWPORT9& viewport, const D3DSURFACE_DESC& target, float scale,
	                           viewport_scale_t& result ) noexcept {
		const bool scaled = scale > 0.0f && viewport_scale_active( scale );
		if( !scaled || viewport.Width < min_scaled_side || viewport.Height < min_scaled_side )
			return false;

		const DWORD width  = expanded_side( viewport.X, viewport.Width, target.Width, scale );
		const DWORD height = expanded_side( viewport.Y, viewport.Height, target.Height, scale );
		if( !width || !height )
			return false;

		result.m_source      = rect_at( viewport.X, viewport.Y, viewport.Width, viewport.Height );
		result.m_destination = rect_at( viewport.X, viewport.Y, width, height );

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

		// the Video page's row runs it.
		m_commands.add( "r_intensity", "Scale final-frame RGB brightness (0.0 to 2.0, 1.0 neutral).",
		                &IntensityCommand );

		// it only changes how the picture is drawn. remove( ) restores the flag.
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
		D3DPRESENT_PARAMETERS parameters{ };
		if( present_parameters( device, parameters ) )
			m_windowed.store( parameters.Windowed != FALSE, std::memory_order_relaxed );

		// published before the slot changes, so a hooked call never finds it unset.
		void** const set_viewport = vmt_slot( device, set_viewport_slot );
		if( set_viewport && *set_viewport != reinterpret_cast< void* >( &SetViewport ) )
			m_original_set_viewport.store( reinterpret_cast< set_viewport_fn_t >( *set_viewport ),
			                               std::memory_order_release );

		m_device = device;
		if( !m_set_viewport.install( set_viewport, reinterpret_cast< void* >( &SetViewport ) ) ) {
			m_device = nullptr;
			return false;
		}

		find_viewport_commit( modules );
		m_attached.store( true, std::memory_order_release );

		return true;
	}

	void DisplayAdjustments::find_viewport_commit( const portal2_modules_t& modules ) {
		// CommitSetViewports guards both dimensions with a je each (cmp [esi+8],0 and
		// cmp [esi+0xc],0 on Windows, test edx,edx and test eax,eax on Linux). without both the
		// hidden slot's 0-size viewport reaches the device, where SetViewport clamps it.
		const char*   signature = game::portal2_platform_signatures( ).viewport_commit_skip;
		const Address commit    = modules.m_shader_api.find( signature );
		if( !commit )
			return;

		if( viewport_commit_patch( commit.as< const std::uint8_t* >( ), signature, m_viewport_commit_expected,
		                           m_viewport_commit_patched ) )
			m_viewport_commit_address = commit.as< void* >( );
	}

	void DisplayAdjustments::sync_viewport_commit( ) {
		// between frames on the thread that commits viewports: none is running through the
		// patched bytes now.
		const bool wanted = m_viewport_commit_address && viewport_scale_active( m_viewport_scale->GetFloat( ) );
		if( wanted == m_viewport_commit.installed( ) )
			return;

		const bool done = wanted ? m_viewport_commit.install( m_viewport_commit_address, m_viewport_commit_expected,
		                                                      m_viewport_commit_patched )
		                         : m_viewport_commit.remove( );

		// the bytes changed under us; stop trying.
		if( !done )
			m_viewport_commit_address = nullptr;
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

		// a NaN is in no range.
		char*       end    = nullptr;
		const float value  = std::strtof( command.Arg( 1 ), &end );
		const bool  number = command.ArgC( ) == 2 && end != command.Arg( 1 ) && *end == '\0';
		if( !number || !( value >= min_intensity && value <= max_intensity ) ) {
			console_print( "[p2sr] usage: r_intensity <0.0..2.0>\n" );
			return;
		}

		instance->set_intensity( value );
		console_print( "[p2sr] r_intensity = %g\n", instance->intensity( ) );
	}

	bool DisplayAdjustments::ensure_copy_target( IDirect3DDevice9* device, const D3DSURFACE_DESC& description ) {
		const bool same_size = m_copy_width == description.Width && m_copy_height == description.Height;
		if( m_copy_texture && same_size && m_copy_format == description.Format )
			return true;

		release_resources( );

		if( !create_render_target( device, description.Width, description.Height, description.Format, m_copy_texture ) )
			return false;

		m_copy_width  = description.Width;
		m_copy_height = description.Height;
		m_copy_format = description.Format;

		return true;
	}

	// one pixel of black on every side: the linear expansion then samples only the scene or
	// black. outside the scene's rect it is cleared here once and never written again, so the
	// border stays black even when the scale changes mid-frame.
	bool DisplayAdjustments::ensure_upscale_target( IDirect3DDevice9* device, LONG width, LONG height ) {
		const unsigned int padded_width  = static_cast< unsigned int >( width + 2 );
		const unsigned int padded_height = static_cast< unsigned int >( height + 2 );
		if( m_upscale_texture && m_upscale_width == padded_width && m_upscale_height == padded_height )
			return true;

		m_upscale_texture.reset( );

		D3DSURFACE_DESC description{ };
		if( !back_buffer_description( device, description ) ||
		    !create_render_target( device, padded_width, padded_height, description.Format, m_upscale_texture ) )
			return false;

		m_upscale_width  = padded_width;
		m_upscale_height = padded_height;
		clear_upscale_target( device );

		return true;
	}

	void DisplayAdjustments::clear_upscale_target( IDirect3DDevice9* device ) {
		const com_ptr< IDirect3DSurface9 > surface = surface_of( m_upscale_texture );
		com_ptr< IDirect3DSurface9 >       previous_target;
		if( !surface || FAILED( device->GetRenderTarget( 0, previous_target.put( ) ) ) )
			return;

		// the engine's render target comes back, so its next draw is safe.
		const D3DVIEWPORT9 padded_viewport{ 0, 0, m_upscale_width, m_upscale_height, 0.0f, 1.0f };
		m_internal_viewport = true;
		device->SetViewport( &padded_viewport );
		device->SetRenderTarget( 0, surface.get( ) );
		device->Clear( 0, nullptr, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0 );
		device->SetRenderTarget( 0, previous_target.get( ) );
		m_internal_viewport = false;
	}

	bool DisplayAdjustments::ensure_gamma_resources( IDirect3DDevice9* device ) {
		const auto* const code = reinterpret_cast< const DWORD* >( monitor_gamma_shader );
		if( !m_gamma_shader && FAILED( device->CreatePixelShader( code, m_gamma_shader.put( ) ) ) )
			return false;

		return m_state_block || SUCCEEDED( device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) );
	}

	bool DisplayAdjustments::copy_back_buffer( IDirect3DDevice9* device ) {
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		D3DSURFACE_DESC                    description{ };
		if( !surface || FAILED( surface->GetDesc( &description ) ) || !ensure_copy_target( device, description ) )
			return false;

		const com_ptr< IDirect3DSurface9 > copy = surface_of( m_copy_texture );
		return copy && SUCCEEDED( device->StretchRect( surface.get( ), nullptr, copy.get( ), nullptr, D3DTEXF_NONE ) );
	}

	bool DisplayAdjustments::apply_viewport_scale( IDirect3DDevice9* device, const viewport_scale_t& view ) {
		// read once: remove( ) may clear it on another thread.
		const ConVar* scale = m_viewport_scale;
		if( !scale || !viewport_scale_active( scale->GetFloat( ) ) )
			return false;

		// the scaled scene goes through a texture of its size, so the expansion never samples
		// what the back buffer holds beside it.
		const LONG width  = view.m_source.right - view.m_source.left;
		const LONG height = view.m_source.bottom - view.m_source.top;
		if( !ensure_upscale_target( device, width, height ) )
			return false;

		const com_ptr< IDirect3DSurface9 > stage   = surface_of( m_upscale_texture );
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		if( !surface || !stage )
			return false;

		const RECT inside{ 1, 1, width + 1, height + 1 };
		return SUCCEEDED(
		           device->StretchRect( surface.get( ), &view.m_source, stage.get( ), &inside, D3DTEXF_NONE ) ) &&
		       SUCCEEDED(
		           device->StretchRect( stage.get( ), &inside, surface.get( ), &view.m_destination, D3DTEXF_LINEAR ) );
	}

	void DisplayAdjustments::expand_scaled_view( IDirect3DDevice9* device ) {
		if( apply_viewport_scale( device, m_scaled_view ) )
			m_viewport_passes.fetch_add( 1, std::memory_order_relaxed );

		m_scaled_view_pending = false;
	}

	// D3D9 clears within the current viewport, which is still the scaled view (or one of the
	// engine's 1px border clears) here: the full back buffer's for the clear.
	void DisplayAdjustments::clear_back_buffer( IDirect3DDevice9* device, const RECT& area ) {
		D3DSURFACE_DESC description{ };
		if( !back_buffer_description( device, description ) )
			return;

		D3DVIEWPORT9       previous{ };
		const bool         has_previous = SUCCEEDED( device->GetViewport( &previous ) );
		const D3DVIEWPORT9 fullscreen{ 0, 0, description.Width, description.Height, 0.0f, 1.0f };
		const D3DRECT      cleared{ area.left, area.top, area.right, area.bottom };
		m_internal_viewport = true;
		device->SetViewport( &fullscreen );
		device->Clear( 1, &cleared, D3DCLEAR_TARGET, 0x00000000, 1.0f, 0 );
		if( has_previous )
			device->SetViewport( &previous );

		m_internal_viewport = false;
	}

	bool DisplayAdjustments::draw_fullscreen_copy( IDirect3DDevice9* device, float curve_value, float intensity ) {
		if( !m_copy_texture || !m_gamma_shader || !m_state_block || FAILED( m_state_block->Capture( ) ) )
			return false;

		const D3DVIEWPORT9 viewport{ 0, 0, m_copy_width, m_copy_height, 0.0f, 1.0f };
		m_internal_viewport = true;
		device->SetViewport( &viewport );
		m_internal_viewport = false;

		const float curve[ 4 ]{ curve_value, intensity, 0.0f, 0.0f };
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
		const bool drawn = draw_screen_quad( device, screen_quad( 0.0f, 0.0f, static_cast< float >( m_copy_width ),
		                                                          static_cast< float >( m_copy_height ) ) );

		// the game's state comes back after a failed draw too.
		m_state_block->Apply( );
		return drawn;
	}

	bool DisplayAdjustments::draw_final_pass( IDirect3DDevice9* device ) {
		if( !available( ) )
			return false;

		// neutral values (and, in exclusive fullscreen, any Brightness) end
		// here: one comparison per frame, nothing created or copied.
		final_pass_t pass{ };
		if( !final_pass( m_windowed.load( std::memory_order_relaxed ), m_monitor_gamma->GetFloat( ),
		                 m_intensity.load( std::memory_order_relaxed ), pass ) )
			return false;

		if( !copy_back_buffer( device ) || !ensure_gamma_resources( device ) ||
		    !draw_fullscreen_copy( device, pass.m_curve, pass.m_intensity ) )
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
		if( back_buffer_description( device, description ) &&
		    !same_rect( m_scaled_view.m_destination, rect_at( 0, 0, description.Width, description.Height ) ) )
			expand_scaled_view( device );

		m_scaled_view_pending = false;
	}

	void DisplayAdjustments::end_present( IDirect3DDevice9* device ) {
		const com_ptr< IDirect3DSurface9 > copy    = surface_of( m_copy_texture );
		const com_ptr< IDirect3DSurface9 > surface = back_buffer( device );
		if( copy && surface &&
		    SUCCEEDED( device->StretchRect( copy.get( ), nullptr, surface.get( ), nullptr, D3DTEXF_NONE ) ) )
			return;

		// a driver may refuse to copy back, onto a multisampled back buffer
		// above all: a draw that changes nothing restores the same picture.
		draw_fullscreen_copy( device, 1.0f, 1.0f );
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
		if( m_scaled_view_pending && same_rect( destination, m_scaled_view.m_destination ) )
			expand_scaled_view( device );
	}

	HRESULT P2SR_STDCALL DisplayAdjustments::SetViewport( IDirect3DDevice9* device, const D3DVIEWPORT9* viewport ) {
		DisplayAdjustments* instance = m_instance;
		const auto          next     = m_original_set_viewport.load( std::memory_order_acquire );
		const bool          ours     = instance && instance->available( ) && device == instance->m_device;
		if( !ours || !viewport || instance->m_internal_viewport )
			return next( device, viewport );

		// read once: remove( ) may clear it on another thread.
		const ConVar* setting = instance->m_viewport_scale;
		if( !setting )
			return next( device, viewport );

		// ordinary gameplay ends here at the default 1.0, before any COM call,
		// and the viewport reaches the device exactly as the game set it.
		const float scale = std::clamp( setting->GetFloat( ), 1.0f / 640.0f, 1.0f );
		if( !viewport_scale_active( scale ) )
			return next( device, viewport );

		// with ss_force_primary_fullscreen the hidden second slot is a 1x1 box
		// in the corner, 0-size once scaled: it draws into one pixel.
		const D3DVIEWPORT9 clamped = clamp_degenerate_viewport( *viewport );
		instance->track_view( device, clamped, scale );

		return next( device, &clamped );
	}

	// a scaled 3D view of the game's, or the unscaled one that ends it.
	void DisplayAdjustments::track_view( IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, float scale ) {
		D3DSURFACE_DESC description{ };
		if( !back_buffer_is_target( device, description ) )
			return;

		viewport_scale_t view{ };
		if( scaled_viewport_rect( viewport, description, scale, view ) ) {
			// Source never clears color: the whole slot goes black once per frame before its
			// scene paints. what the scene leaves unpainted would otherwise keep an earlier
			// frame, beside the scaled view or fed into the expansion.
			if( !m_scaled_view_pending )
				clear_back_buffer( device, view.m_destination );

			m_scaled_view         = view;
			m_scaled_view_pending = true;
		}

		// the next unscaled viewport is where the slot's 3D ends and its HUD,
		// at full resolution, begins.
		finish_scaled_view( device, rect_at( viewport.X, viewport.Y, viewport.Width, viewport.Height ) );
	}
}
