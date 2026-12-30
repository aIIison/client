#include "player_windows.h"

#include <mfapi.h>

#include <algorithm>

namespace p2sr::splash {
	namespace {
		// a picture, and below it what one sees through (splash.hlsl).
		constexpr UINT picture_width = 1920;
		constexpr UINT stored_height = 1620;

		// what one plane of the picture is read as.
		bool make_view( ID3D11Device* device, ID3D11Texture2D* texture, DXGI_FORMAT format,
		                ComPtr< ID3D11ShaderResourceView >& view ) {
			D3D11_SHADER_RESOURCE_VIEW_DESC description{ };
			description.Format              = format;
			description.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
			description.Texture2D.MipLevels = 1;

			return SUCCEEDED( device->CreateShaderResourceView( texture, &description, &view ) );
		}
	}

	Player::~Player( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_stopping = true;
		}

		m_changed.notify_all( );

		if( m_thread.joinable( ) )
			m_thread.join( );
	}

	void Player::open_files( const std::wstring& folder, float volume, const menu_sounds_t& menu ) {
		m_reader.open_file( folder + L"\\film.mp4" );
		m_sound.open( folder + L"\\sound.flac", volume, menu );
	}

	bool Player::open( ID3D11Device* device ) {
		device->GetImmediateContext( &m_context );

		// the decoder works on the screen's own device.
		UINT token{ };
		if( FAILED( MFCreateDXGIDeviceManager( &token, &m_manager ) ) || FAILED( m_manager->ResetDevice( device, token ) ) )
			return false;

		if( !make_slots( device ) || !m_reader.open( m_manager.Get( ), picture_width, stored_height ) )
			return false;

		m_sound.finish_opening( );
		m_thread = std::thread{ &Player::prepare, this };

		// start with a few pictures in hand.
		std::unique_lock lock{ m_mutex };
		m_changed.wait( lock, [ this ] { return m_ended || m_made >= static_cast< std::int32_t >( slots ) / 2; } );

		return m_made > 0;
	}

	bool Player::make_slots( ID3D11Device* device ) {
		D3D11_TEXTURE2D_DESC description{ };
		description.Width            = picture_width;
		description.Height           = stored_height;
		description.MipLevels        = 1;
		description.ArraySize        = 1;
		description.Format           = DXGI_FORMAT_NV12;
		description.SampleDesc.Count = 1;
		description.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

		for( picture_t& picture : m_pictures ) {
			if( FAILED( device->CreateTexture2D( &description, nullptr, &picture.m_texture ) ) )
				return false;

			if( !make_view( device, picture.m_texture.Get( ), DXGI_FORMAT_R8_UNORM, picture.m_luma ) ||
			    !make_view( device, picture.m_texture.Get( ), DXGI_FORMAT_R8G8_UNORM, picture.m_chroma ) )
				return false;
		}

		return true;
	}

	// -- the thread --

	void Player::prepare( ) {
		CoInitializeEx( nullptr, COINIT_MULTITHREADED );
		SetThreadPriority( GetCurrentThread( ), THREAD_PRIORITY_ABOVE_NORMAL );

		while( prepare_next( ) ) {
		}

		{
			const std::lock_guard lock{ m_mutex };
			m_ended = true;
		}

		m_changed.notify_all( );
		CoUninitialize( );
	}

	// false when there is no next one.
	bool Player::prepare_next( ) {
		std::unique_lock lock{ m_mutex };
		m_changed.wait( lock, [ this ] { return m_stopping || time_for_next( ); } );

		if( m_stopping || m_order.ended( ) )
			return false;

		const step_t step = m_order.next( m_progress );
		picture_t&   slot = m_pictures[ static_cast< std::size_t >( m_made ) % slots ];
		lock.unlock( );

		if( step.m_picture == 0 )
			m_sound.add( step );

		// nobody else uses the slot until it is counted as made.
		if( !m_reader.read( step.m_film_picture, m_context.Get( ), slot.m_texture.Get( ) ) )
			return false;

		slot.m_step = step;

		lock.lock( );
		++m_made;
		lock.unlock( );
		m_changed.notify_all( );

		return true;
	}

	bool Player::time_for_next( ) const noexcept {
		const std::int32_t ahead = m_made - m_taken;
		return ahead < ( m_order.open( m_progress ) ? least_ahead : static_cast< std::int32_t >( slots ) );
	}

	// -- the screen's side --

	const picture_t* Player::take( std::int32_t number ) {
		const std::lock_guard lock{ m_mutex };

		// the film has ended, and its last picture showed.
		if( m_ended && number >= m_made )
			return nullptr;

		m_taken = std::max( m_taken, std::min( number, m_made - 1 ) );
		m_changed.notify_all( );

		return &m_pictures[ static_cast< std::size_t >( m_taken ) % slots ];
	}

	void Player::set_progress( progress_t progress ) {
		const std::lock_guard lock{ m_mutex };
		m_progress = std::max( m_progress, progress );
		m_changed.notify_all( );
	}

	std::int32_t Player::through( ) {
		const std::lock_guard lock{ m_mutex };
		return m_order.through( );
	}
}
