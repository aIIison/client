#include "frame_recorder.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

namespace p2sr {
	namespace {
		double now_seconds( ) noexcept {
			return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
		}
	}

	void encode_qoi( const void* pixels, std::uint32_t width, std::uint32_t height, std::int32_t pitch,
	                 std::vector< std::uint8_t >& out ) {
		const auto put32 = [ &out ]( std::uint32_t value ) {
			for( int shift = 24; shift >= 0; shift -= 8 )
				out.push_back( static_cast< std::uint8_t >( value >> shift ) );
		};

		out.reserve( out.size( ) + 22 + static_cast< std::size_t >( width ) * height * 4 );
		out.insert( out.end( ), { 'q', 'o', 'i', 'f' } );
		put32( width );
		put32( height );
		out.push_back( 3 );  // RGB
		out.push_back( 0 );  // sRGB with linear alpha

		struct rgb_t {
			std::uint8_t m_r, m_g, m_b;
			bool         operator==( const rgb_t& other ) const noexcept {
                return m_r == other.m_r && m_g == other.m_g && m_b == other.m_b;
			}
		};

		rgb_t        seen[ 64 ]{ };
		bool         seen_set[ 64 ]{ };
		rgb_t        previous{ 0, 0, 0 };
		std::uint8_t run = 0;

		for( std::uint32_t y = 0; y < height; ++y ) {
			const auto* row = static_cast< const std::uint8_t* >( pixels ) +
			                  static_cast< std::size_t >( y ) * static_cast< std::size_t >( pitch );

			for( std::uint32_t x = 0; x < width; ++x ) {
				const rgb_t pixel{ row[ x * 4 + 2 ], row[ x * 4 + 1 ], row[ x * 4 ] };
				const bool  last = y + 1 == height && x + 1 == width;

				if( pixel == previous ) {
					++run;

					if( run == 62 || last ) {
						out.push_back( static_cast< std::uint8_t >( 0xc0 | ( run - 1 ) ) );
						run = 0;
					}

					continue;
				}

				if( run > 0 ) {
					out.push_back( static_cast< std::uint8_t >( 0xc0 | ( run - 1 ) ) );
					run = 0;
				}

				// the index hash, alpha always 255.
				const std::size_t hash = ( pixel.m_r * 3u + pixel.m_g * 5u + pixel.m_b * 7u + 255u * 11u ) % 64u;
				if( seen_set[ hash ] && seen[ hash ] == pixel )
					out.push_back( static_cast< std::uint8_t >( hash ) );
				else {
					seen[ hash ]      = pixel;
					seen_set[ hash ]  = true;
					const auto red    = static_cast< std::int8_t >( pixel.m_r - previous.m_r );
					const auto green  = static_cast< std::int8_t >( pixel.m_g - previous.m_g );
					const auto blue   = static_cast< std::int8_t >( pixel.m_b - previous.m_b );
					const int  red_g  = red - green;
					const int  blue_g = blue - green;

					if( red >= -2 && red <= 1 && green >= -2 && green <= 1 && blue >= -2 && blue <= 1 )
						out.push_back( static_cast< std::uint8_t >( 0x40 | ( red + 2 ) << 4 | ( green + 2 ) << 2 |
						                                            ( blue + 2 ) ) );
					else if( green >= -32 && green <= 31 && red_g >= -8 && red_g <= 7 && blue_g >= -8 && blue_g <= 7 ) {
						out.push_back( static_cast< std::uint8_t >( 0x80 | ( green + 32 ) ) );
						out.push_back( static_cast< std::uint8_t >( ( red_g + 8 ) << 4 | ( blue_g + 8 ) ) );
					}
					else
						out.insert( out.end( ), { 0xfe, pixel.m_r, pixel.m_g, pixel.m_b } );
				}

				previous = pixel;
			}
		}

		out.insert( out.end( ), { 0, 0, 0, 0, 0, 0, 0, 1 } );
	}

	bool FrameRecorder::start( const std::string& prefix, double fps, double seconds ) {
		const std::lock_guard lock{ m_mutex };

		if( m_active.load( std::memory_order_acquire ) || prefix.empty( ) || !( fps > 0.0 ) || seconds < 0.0 )
			return false;

		m_next_prefix  = prefix;
		m_next_fps     = fps;
		m_next_seconds = seconds;
		m_stop         = false;
		m_active.store( true, std::memory_order_release );
		m_requested.store( true, std::memory_order_release );

		return true;
	}

	void FrameRecorder::stop( ) noexcept {
		const std::lock_guard lock{ m_mutex };

		if( !m_active.load( std::memory_order_acquire ) )
			return;

		m_stop = true;
		m_requested.store( true, std::memory_order_release );
	}

	bool FrameRecorder::busy( ) const noexcept {
		return m_active.load( std::memory_order_acquire );
	}

	void FrameRecorder::frame( IDirect3DDevice9* device ) {
		if( !m_active.load( std::memory_order_acquire ) || !device )
			return;

		++m_frame;

		if( m_requested.load( std::memory_order_acquire ) ) {
			const std::unique_lock lock{ m_mutex, std::try_to_lock };
			if( lock.owns_lock( ) ) {
				m_requested.store( false, std::memory_order_relaxed );

				if( !m_shared && !m_recording ) {
					m_fps     = m_next_fps;
					m_seconds = m_next_seconds;
					begin( device );
				}

				if( m_stop && m_recording ) {
					m_recording = false;
					m_ended     = now_seconds( );
				}

				m_stop = false;
			}
		}

		if( m_recording ) {
			const double now     = now_seconds( );
			const double elapsed = now - m_started;
			if( m_seconds > 0.0 && elapsed >= m_seconds ) {
				m_recording = false;
				m_ended     = now;
			}
			else {
				++m_frames_recorded;

				if( m_frames_recorded > 1 && now - m_last_frame > m_longest )
					m_longest = now - m_last_frame;

				m_last_frame            = now;
				const std::int64_t step = record_step( elapsed, m_fps );
				if( step > m_last_step ) {
					// a step skipped while the game was slower than fps is no frame.
					m_skipped += static_cast< std::uint64_t >( step - m_last_step - 1 );
					m_last_step = step;
					capture( device, step );
				}
			}
		}

		service( );

		if( !m_recording )
			finish( );
	}

	void FrameRecorder::release( ) noexcept {
		if( m_resolve )
			m_resolve->Release( );

		m_resolve = nullptr;
	}

	void FrameRecorder::begin( IDirect3DDevice9* device ) {
		IDirect3DSurface9* back_buffer{ };
		D3DSURFACE_DESC    description{ };
		const bool         read = SUCCEEDED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &back_buffer ) ) &&
		                  SUCCEEDED( back_buffer->GetDesc( &description ) );

		if( back_buffer )
			back_buffer->Release( );

		auto shared      = std::make_shared< shared_t >( );
		shared->m_prefix = m_next_prefix;
		shared->m_width  = description.Width;
		shared->m_height = description.Height;
		bool ok          = read && ( description.Format == D3DFMT_X8R8G8B8 || description.Format == D3DFMT_A8R8G8B8 );

		for( slot_t& slot : shared->m_slots )
			ok = ok && SUCCEEDED( device->CreateOffscreenPlainSurface( description.Width, description.Height,
			                                                           description.Format, D3DPOOL_SYSTEMMEM,
			                                                           &slot.m_surface, nullptr ) );

		if( ok && description.MultiSampleType != D3DMULTISAMPLE_NONE && !m_resolve )
			ok = SUCCEEDED( device->CreateRenderTarget( description.Width, description.Height, description.Format,
			                                            D3DMULTISAMPLE_NONE, 0, FALSE, &m_resolve, nullptr ) );

		m_shared          = shared;
		m_last_step       = -1;
		m_frames_recorded = 0;
		m_saved           = 0;
		m_dropped         = 0;
		m_skipped         = 0;
		m_longest         = 0.0;
		m_started         = now_seconds( );
		m_ended           = m_started;
		m_recording       = ok;

		if( !ok ) {
			char summary[ 160 ];
			std::snprintf( summary, sizeof( summary ),
			               "not recorded: the back buffer (%ux%u, format %d) can't be copied\n", description.Width,
			               description.Height, static_cast< int >( description.Format ) );
			shared->m_summary = summary;
		}

		for( std::size_t writer = 0; writer < writer_count; ++writer )
			std::thread( &FrameRecorder::write_frames, shared ).detach( );
	}

	void FrameRecorder::capture( IDirect3DDevice9* device, std::int64_t step ) {
		slot_t* free_slot{ };

		for( slot_t& slot : m_shared->m_slots ) {
			if( slot.m_state.load( std::memory_order_acquire ) == slot_state_t::free ) {
				free_slot = &slot;
				break;
			}
		}

		IDirect3DSurface9* back_buffer{ };
		bool copied = free_slot && SUCCEEDED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &back_buffer ) );
		IDirect3DSurface9* source = back_buffer;

		if( copied && m_resolve ) {
			copied = SUCCEEDED( device->StretchRect( back_buffer, nullptr, m_resolve, nullptr, D3DTEXF_NONE ) );
			source = m_resolve;
		}

		// queued behind the frame's drawing; nothing waits for it here.
		copied = copied && SUCCEEDED( device->GetRenderTargetData( source, free_slot->m_surface ) );

		if( back_buffer )
			back_buffer->Release( );

		if( !copied ) {
			++m_dropped;
			return;
		}

		free_slot->m_frame = m_frame;
		free_slot->m_step  = step;
		free_slot->m_state.store( slot_state_t::copying, std::memory_order_release );
		++m_saved;
	}

	void FrameRecorder::service( ) {
		if( !m_shared )
			return;

		for( slot_t& slot : m_shared->m_slots ) {
			const slot_state_t state = slot.m_state.load( std::memory_order_acquire );
			if( state == slot_state_t::copying && m_frame - slot.m_frame >= map_after ) {
				// the copy is frames old; if the GPU is still behind, try again next frame.
				D3DLOCKED_RECT locked{ };
				if( SUCCEEDED( slot.m_surface->LockRect( &locked, nullptr, D3DLOCK_READONLY | D3DLOCK_DONOTWAIT ) ) ) {
					slot.m_bits  = locked.pBits;
					slot.m_pitch = locked.Pitch;
					slot.m_state.store( slot_state_t::ready, std::memory_order_release );
				}
			}
			else if( state == slot_state_t::written ) {
				slot.m_surface->UnlockRect( );
				slot.m_state.store( slot_state_t::free, std::memory_order_release );
			}
		}
	}

	void FrameRecorder::finish( ) {
		if( !m_shared )
			return;

		for( const slot_t& slot : m_shared->m_slots ) {
			if( slot.m_state.load( std::memory_order_acquire ) != slot_state_t::free )
				return;
		}

		for( slot_t& slot : m_shared->m_slots ) {
			if( slot.m_surface )
				slot.m_surface->Release( );

			slot.m_surface = nullptr;
		}

		if( m_shared->m_summary.empty( ) ) {
			const double seconds = m_ended - m_started;
			char         summary[ 320 ];
			std::snprintf(
			    summary, sizeof( summary ),
			    "fps %.3f\nsize %ux%u\nsaved %llu\ndropped %llu\nskipped %llu\ngame frames %llu\nseconds %.3f\ngame "
			    "fps %.1f\nlongest frame ms %.1f\n",
			    m_fps, m_shared->m_width, m_shared->m_height, static_cast< unsigned long long >( m_saved ),
			    static_cast< unsigned long long >( m_dropped ), static_cast< unsigned long long >( m_skipped ),
			    static_cast< unsigned long long >( m_frames_recorded ), seconds,
			    seconds > 0.0 ? static_cast< double >( m_frames_recorded ) / seconds : 0.0, m_longest * 1000.0 );
			m_shared->m_summary = summary;
		}

		m_shared->m_done.store( true, std::memory_order_release );
		m_shared.reset( );
		m_active.store( false, std::memory_order_release );
	}

	void FrameRecorder::write_frames( std::shared_ptr< shared_t > shared ) {
		std::vector< std::uint8_t > image;

		for( ;; ) {
			bool wrote = false;

			for( slot_t& slot : shared->m_slots ) {
				// one writer takes each frame.
				slot_state_t ready = slot_state_t::ready;
				if( !slot.m_state.compare_exchange_strong( ready, slot_state_t::writing, std::memory_order_acq_rel ) )
					continue;

				image.clear( );
				encode_qoi( slot.m_bits, shared->m_width, shared->m_height, slot.m_pitch, image );
				char path_suffix[ 32 ];
				std::snprintf( path_suffix, sizeof( path_suffix ), "_%05lld.qoi",
				               static_cast< long long >( slot.m_step ) );
				std::ofstream file{ std::filesystem::u8path( shared->m_prefix + path_suffix ),
				                    std::ios::binary | std::ios::trunc };
				file.write( reinterpret_cast< const char* >( image.data( ) ),
				            static_cast< std::streamsize >( image.size( ) ) );
				file.close( );
				slot.m_state.store( slot_state_t::written, std::memory_order_release );
				wrote = true;
			}

			if( shared->m_done.load( std::memory_order_acquire ) ) {
				if( shared->m_writers.fetch_sub( 1, std::memory_order_acq_rel ) == 1 ) {
					std::ofstream summary{ std::filesystem::u8path( shared->m_prefix + ".txt" ),
					                       std::ios::binary | std::ios::trunc };
					summary << shared->m_summary;
				}

				return;
			}

			if( !wrote )
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
		}
	}
}
