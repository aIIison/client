#include "partner_view.h"

#include "address.h"
#include "callback.h"
#include "client.h"
#include "client/split_screen.h"
#include "fixes.h"
#include "game_display.h"
#include "report.h"
#include "tier1/functor.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>
#include <thread>

namespace p2sr {

	PartnerView* PartnerView::m_instance{ };

	namespace {
		using pixel_t = decltype( RECT::left );

		// a device call queued in render-thread order. pending counts the calls not yet destroyed, so remove( ) can
		// wait for them before unloading.
		class DeviceCall final : public sdk::Functor< DeviceCall > {
		public:
			DeviceCall( PartnerView* owner, bool save, const RECT& rect, std::atomic_int* pending ) noexcept
			    : m_owner{ owner }, m_save{ save }, m_rect{ rect }, m_pending{ pending } {
				m_pending->fetch_add( 1, std::memory_order_acq_rel );
			}

			~DeviceCall( ) {
				m_pending->fetch_sub( 1, std::memory_order_acq_rel );
			}

			void Run( ) override {
				m_owner->run_device_call( m_save, m_rect );
			}

		private:
			PartnerView*     m_owner;
			bool             m_save;
			RECT             m_rect;
			std::atomic_int* m_pending;
		};

		// where a slot's finished picture is: the unscaled rect, which with mat_viewportscale below 1 holds the
		// expanded scene under the HUD.
		RECT picture_rect( const sdk::CViewSetup& view ) noexcept {
			const auto left = static_cast< pixel_t >( view.m_nUnscaledX );
			const auto top  = static_cast< pixel_t >( view.m_nUnscaledY );

			return { left, top, left + view.m_nUnscaledWidth, top + view.m_nUnscaledHeight };
		}

		// the part of a rect that lies on the surface.
		RECT clip( const RECT& rect, const D3DSURFACE_DESC& surface ) noexcept {
			RECT clipped{ };
			clipped.left   = std::max< pixel_t >( rect.left, 0 );
			clipped.top    = std::max< pixel_t >( rect.top, 0 );
			clipped.right  = std::min< pixel_t >( rect.right, static_cast< pixel_t >( surface.Width ) );
			clipped.bottom = std::min< pixel_t >( rect.bottom, static_cast< pixel_t >( surface.Height ) );

			return clipped;
		}

		bool filled( const RECT& rect ) noexcept {
			return rect.right > rect.left && rect.bottom > rect.top;
		}

		UINT width_of( const RECT& rect ) noexcept {
			return static_cast< UINT >( rect.right - rect.left );
		}

		UINT height_of( const RECT& rect ) noexcept {
			return static_cast< UINT >( rect.bottom - rect.top );
		}
	}

	PartnerView::PartnerView( )
	    : Feature{ "partner_view_fps",
	               "co-op partner's view (+remote_view, or the split-screen player not in control) renders per second (0 "
	               "= every frame; Run mode needs 0 or 30 and more)" } {
		row( "Rendering", "Partner view rate",
		     "About how many times a second your partner's view is drawn. 0 draws it every frame. Runs: 0, or 30 and up." );
		performance( );
		range( 0, 1000, 120 );
		run_minimum( 30 );
		goes_in( stage_t::display );
		needs< Fixes >( );
	}

	PartnerView::~PartnerView( ) {
		remove( );
	}

	void PartnerView::install( ) {
		if( hook( ) ) {
			listen< &PartnerView::on_frame >( );
			listen< &PartnerView::on_map_loaded >( );
			return;
		}

		if( !sdk::GetSplitScreenViewPlayer.signature( ).ported( ) )
			fail( "not ported to this OS yet" );
		else if( get< GameDisplay >( ).handed_over( ) )
			fail( "optional partner-view hooks unavailable" );
		else
			fail( "needs the display adjustments, which didn't attach (see their own line)" );
	}

	bool PartnerView::hook( ) {
		Fixes&                   fixes   = get< Fixes >( );
		const portal2_modules_t& modules = fixes.modules( );

		// find the client's split-screen state.
		const auto    split_player = &sdk::GetSplitScreenViewPlayer;
		const Address local_mask   = split_player.mark( 1 ).lead( );
		const Address remote       = split_player.mark( 2 ).lead( );

		if( !modules.m_client.contains( local_mask, sizeof( std::uint32_t ) ) ||
		    !modules.m_client.contains( remote, 2 * sizeof( std::uint32_t ) ) )
			return false;

		m_local_slot_mask = local_mask.as< const std::uint32_t* >( );
		m_remote_players  = remote.as< const std::uint32_t* >( );
		m_force_user      = fixes.commands( ).find_variable( "in_forceuser" );

		// picture reuse records and redraws the partner's rect on the device, in render-thread order, through the
		// material system's call queue.
		m_material_system = fixes.interfaces( ).material_system( );
		m_device          = find_dxvk_device( modules );
		m_display         = get< GameDisplay >( ).handed_over( );

		if( !m_material_system || !m_device || !m_display )
			return false;

		// a device Reset takes the picture away.
		m_display->add_reset_listener( member_callback< &PartnerView::release_device_resources >, this );

		// where the client draws one slot's view.
		m_instance = this;
		return m_RenderView.install< &RenderView >( &sdk::CViewRender::vmt->RenderView, modules.m_client );
	}

	void PartnerView::remove( ) {
		m_RenderView.remove( );
		m_max_fps.store( 0, std::memory_order_relaxed );

		// queued calls execute on the render thread; let every pending one finish, for up to a second, before its code
		// and the device resources go away.
		for( int waited = 0; m_pending_calls.load( std::memory_order_acquire ) > 0 && waited < 1000; ++waited )
			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );

		if( m_display )
			m_display->remove_reset_listener( this );

		release_device_resources( );

		// forget the game's objects.
		m_display            = nullptr;
		m_device             = nullptr;
		m_material_system    = nullptr;
		m_local_slot_mask    = nullptr;
		m_remote_players     = nullptr;
		m_force_user         = nullptr;
		m_picture_rect_valid = false;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void PartnerView::follow( ) {
		m_max_fps.store( on( ) ? value( ) : 0, std::memory_order_relaxed );
		invalidate( );
	}

	std::string PartnerView::detail( ) const {
		return std::to_string( m_rendered.load( std::memory_order_relaxed ) ) + " rendered, " +
		       std::to_string( m_reused.load( std::memory_order_relaxed ) ) + " reused";
	}

	void PartnerView::report( Report& report ) const {
		const int  slot   = partner_slot( );
		const bool remote = slot >= 0 && slot_is_remote( slot );

		report.state( "partner_view_fps", state_word( ) );
		report.value( "fps", m_max_fps.load( std::memory_order_relaxed ) );
		report.value( "remote_view", remote );
		report.value( "split_view", slot >= 0 && !remote );
	}

	void PartnerView::on_frame( const frame_event_t& ) {
		m_pace.frame( Qpc::now( ) );
	}

	bool PartnerView::redraws_next( ) const noexcept {
		const int fps = m_max_fps.load( std::memory_order_relaxed );
		if( fps <= 0 || !m_picture_rect_valid )
			return false;

		const Qpc::tick_t interval = Qpc::frequency( ) / fps;
		return !m_pace.due( m_last_render, interval ) && m_pace.due( m_last_render, interval, true );
	}

	void PartnerView::on_map_loaded( const map_loaded_event_t& ) {
		invalidate( );
	}

	int PartnerView::view_slot( const sdk::CViewRender* render, const sdk::CViewSetup* view ) const noexcept {
		if( !render || !view )
			return -1;

		for( int slot = 0; slot < 2; ++slot )
			if( view == &render->m_UserView[ slot ] )
				return slot;

		return -1;
	}

	// a local split-screen player owns its slot outright; a remote slot is one the engine filled with a remote
	// (+remote_view) player.
	bool PartnerView::slot_is_remote( int slot ) const noexcept {
		return ( m_local_slot_mask[ 0 ] & ( 1u << slot ) ) == 0 && m_remote_players[ slot ] != 0;
	}

	int PartnerView::partner_slot( ) const noexcept {
		if( !m_local_slot_mask || !m_remote_players )
			return -1;

		// two local players: the one in_forceuser doesn't send input to.
		if( ( m_local_slot_mask[ 0 ] & 3u ) == 3u ) {
			const int controlled = m_force_user && m_force_user->GetInt( ) == 1 ? 1 : 0;
			return 1 - controlled;
		}

		// otherwise the remote view's slot.
		for( int slot = 0; slot <= 1; ++slot )
			if( slot_is_remote( slot ) )
				return slot;

		return -1;
	}

	bool PartnerView::queue_device_call( bool save, const RECT& rect ) {
		const sdk::RenderContextRef context{ m_material_system };
		if( !context )
			return false;

		auto* call = new( std::nothrow ) DeviceCall{ this, save, rect, &m_pending_calls };
		if( !call )
			return false;

		// with mat_queue_mode 0 there is no queue and rendering is immediate, so the call runs right here, at exactly
		// the same point.
		if( sdk::ICallQueue* queue = context->GetCallQueue( ) )
			queue->QueueFunctor( call );
		else {
			call->Run( );
			call->Release( );
		}

		return true;
	}

	void PartnerView::RenderView( sdk::CViewRender* render, const sdk::CViewSetup* view, const void* hud_view,
	                              int clear_flags, int what_to_draw ) {
		PartnerView* instance = m_instance;
		const int    slot     = instance ? instance->view_slot( render, view ) : -1;
		const int    fps      = instance ? instance->m_max_fps.load( std::memory_order_relaxed ) : 0;

		// only the partner's slot is ever capped; the controlled view renders.
		if( fps <= 0 || slot < 0 || slot != instance->partner_slot( ) ) {
			m_RenderView.original( render, view, hud_view, clear_flags, what_to_draw );
			return;
		}

		// is there a picture of this same place, and when is a new one due?
		const RECT rect      = picture_rect( *view );
		const bool reusable  = filled( rect );
		const bool same_rect = instance->m_picture_rect_valid &&
		                       std::memcmp( &instance->m_picture_rect, &rect, sizeof( rect ) ) == 0;

		const bool pictured = reusable && same_rect && instance->m_picture_ready.load( std::memory_order_acquire );

		// not due yet: draw the last picture again.
		const bool due = instance->m_pace.due( instance->m_last_render, Qpc::frequency( ) / fps );
		if( pictured && !due && instance->queue_device_call( false, rect ) ) {
			instance->m_reused.fetch_add( 1, std::memory_order_relaxed );
			return;
		}

		// render it for real.
		m_RenderView.original( render, view, hud_view, clear_flags, what_to_draw );
		instance->m_rendered.fetch_add( 1, std::memory_order_relaxed );

		// and keep the picture for the next frames.
		if( reusable && instance->queue_device_call( true, rect ) ) {
			instance->m_last_render        = instance->m_pace.start( );
			instance->m_picture_rect       = rect;
			instance->m_picture_rect_valid = true;
		}
	}

	void PartnerView::run_device_call( bool save, const RECT& requested ) {
		IDirect3DDevice9* device = m_device;
		if( !device )
			return;

		// only act on the back buffer: the partner's slot always finishes there.
		D3DSURFACE_DESC description{ };
		const bool      ready = back_buffer_is_target( device, description );

		const RECT rect       = clip( requested, description );
		const bool valid_rect = ready && filled( rect );

		if( save ) {
			const bool saved = valid_rect && save_picture( device, rect, description.Format );
			m_picture_ready.store( saved, std::memory_order_release );

			return;
		}

		// is there a picture to redraw, of this size?
		if( !valid_rect || !m_picture || !m_picture_ready.load( std::memory_order_acquire ) )
			return;

		// drawn instead of copied with StretchRect: copying into a multisampled back buffer is not portable D3D9.
		if( m_picture_width == width_of( rect ) && m_picture_height == height_of( rect ) )
			draw_picture( device, rect );
	}

	bool PartnerView::save_picture( IDirect3DDevice9* device, const RECT& rect, D3DFORMAT format ) {
		// the HUD normally sets the slot's unscaled viewport, which expands a scaled scene; a slot that drew no HUD
		// still has it pending here.
		if( m_display )
			m_display->finish_scaled_view( device, rect );

		if( !ensure_picture( device, width_of( rect ), height_of( rect ), format ) )
			return false;

		ComPtr< IDirect3DSurface9 > surface;
		if( FAILED( m_picture->GetSurfaceLevel( 0, surface.put( ) ) ) || !surface )
			return false;

		// a multisampled back buffer resolves into the single-sample copy.
		return SUCCEEDED(
		    device->StretchRect( back_buffer( device ).get( ), &rect, surface.get( ), nullptr, D3DTEXF_NONE ) );
	}

	bool PartnerView::ensure_picture( IDirect3DDevice9* device, UINT width, UINT height, D3DFORMAT format ) {
		// does the one we have fit?
		const bool same_size = m_picture_width == width && m_picture_height == height;
		if( m_picture && same_size && m_picture_format == format )
			return true;

		m_picture.reset( );
		m_picture_ready.store( false, std::memory_order_release );

		// make one that does.
		if( FAILED( device->CreateTexture( width, height, 1, D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT,
		                                   m_picture.put( ), nullptr ) ) ) {
			m_picture.reset( );
			return false;
		}

		m_picture_width  = width;
		m_picture_height = height;
		m_picture_format = format;

		return true;
	}

	void PartnerView::draw_picture( IDirect3DDevice9* device, const RECT& rect ) {
		// remember the device's state, to give it back after the draw.
		if( !m_state_block && FAILED( device->CreateStateBlock( D3DSBT_ALL, m_state_block.put( ) ) ) ) {
			m_state_block.reset( );
			return;
		}

		if( FAILED( m_state_block->Capture( ) ) )
			return;

		D3DSURFACE_DESC description{ };
		if( !back_buffer_description( device, description ) )
			return;

		// the whole back buffer, without shaders.
		const D3DVIEWPORT9 viewport{ 0, 0, description.Width, description.Height, 0.0f, 1.0f };
		device->SetViewport( &viewport );
		device->SetVertexShader( nullptr );
		device->SetPixelShader( nullptr );

		// the picture's own colours, from the first texture stage alone.
		device->SetTexture( 0, m_picture.get( ) );
		device->SetTexture( 1, nullptr );
		device->SetTextureStageState( 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1 );
		device->SetTextureStageState( 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE );
		device->SetTextureStageState( 0, D3DTSS_TEXCOORDINDEX, 0 );
		device->SetTextureStageState( 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE );
		device->SetTextureStageState( 1, D3DTSS_COLOROP, D3DTOP_DISABLE );
		device->SetTextureStageState( 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE );

		// written over what is there: no depth, blending, tests, fog or gamma.
		device->SetRenderState( D3DRS_ZENABLE, FALSE );
		device->SetRenderState( D3DRS_ZWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );
		device->SetRenderState( D3DRS_ALPHATESTENABLE, FALSE );
		device->SetRenderState( D3DRS_STENCILENABLE, FALSE );
		device->SetRenderState( D3DRS_SCISSORTESTENABLE, FALSE );
		device->SetRenderState( D3DRS_FOGENABLE, FALSE );
		device->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
		device->SetRenderState( D3DRS_SRGBWRITEENABLE, FALSE );
		device->SetRenderState( D3DRS_COLORWRITEENABLE, all_colours );

		// pixel for pixel.
		device->SetSamplerState( 0, D3DSAMP_SRGBTEXTURE, 0 );
		device->SetSamplerState( 0, D3DSAMP_MINFILTER, D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT );
		device->SetSamplerState( 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP );
		device->SetSamplerState( 0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP );

		// one quad over the partner's rect.
		const auto quad = screen_quad( static_cast< float >( rect.left ), static_cast< float >( rect.top ),
		                               static_cast< float >( rect.right ), static_cast< float >( rect.bottom ) );
		draw_screen_quad( device, quad );

		m_state_block->Apply( );
	}

	// also runs inside the device Reset hook, on the thread that owns the device.
	void PartnerView::release_device_resources( ) noexcept {
		m_picture_ready.store( false, std::memory_order_release );
		m_state_block.reset( );
		m_picture.reset( );
		m_picture_width  = 0;
		m_picture_height = 0;
		m_picture_format = D3DFMT_UNKNOWN;
	}

}
