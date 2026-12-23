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

		// -- the QOI image --

		struct rgb_t {
			std::uint8_t m_r;
			std::uint8_t m_g;
			std::uint8_t m_b;

			bool operator==( const rgb_t& other ) const noexcept {
				return m_r == other.m_r && m_g == other.m_g && m_b == other.m_b;
			}
		};

		void put_be32( std::vector< std::uint8_t >& out, std::uint32_t value ) {
			for( int shift = 24; shift >= 0; shift -= 8 )
				out.push_back( static_cast< std::uint8_t >( value >> shift ) );
		}

		// writes pixels as QOI chunks, each the shortest that says how it
		// follows from the ones before it.
		class QoiWriter {
		public:
			explicit QoiWriter( std::vector< std::uint8_t >& out ) noexcept : m_out( out ) {
			}

			void add( rgb_t pixel ) {
				// the same as the last one: a longer run.
				if( pixel == m_previous ) {
					if( ++m_run == longest_run )
						end_run( );

					return;
				}

				end_run( );

				// seen a while ago: its place in the table. the hash counts alpha as 255.
				const std::size_t hash = ( pixel.m_r * 3u + pixel.m_g * 5u + pixel.m_b * 7u + 255u * 11u ) % 64u;
				if( m_seen_set[ hash ] && m_seen[ hash ] == pixel ) {
					m_out.push_back( static_cast< std::uint8_t >( hash ) );
				}
				else {
					m_seen[ hash ]     = pixel;
					m_seen_set[ hash ] = true;
					put_new( pixel );
				}

				m_previous = pixel;
			}

			void end_run( ) {
				if( m_run == 0 )
					return;

				m_out.push_back( static_cast< std::uint8_t >( 0xc0 | ( m_run - 1 ) ) );
				m_run = 0;
			}

		private:
			static constexpr std::uint8_t longest_run{ 62 };

			static bool within( int value, int low, int high ) noexcept {
				return value >= low && value <= high;
			}

			// a pixel that isn't in the table: its difference to the last one
			// when that is small, else the whole colour.
			void put_new( rgb_t pixel ) {
				const auto red   = static_cast< std::int8_t >( pixel.m_r - m_previous.m_r );
				const auto green = static_cast< std::int8_t >( pixel.m_g - m_previous.m_g );
				const auto blue  = static_cast< std::int8_t >( pixel.m_b - m_previous.m_b );

				// one byte: two bits a channel.
				if( within( red, -2, 1 ) && within( green, -2, 1 ) && within( blue, -2, 1 ) ) {
					m_out.push_back(
					    static_cast< std::uint8_t >( 0x40 | ( red + 2 ) << 4 | ( green + 2 ) << 2 | ( blue + 2 ) ) );

					return;
				}

				// two bytes: green, then red and blue as they differ from it.
				const int red_green  = red - green;
				const int blue_green = blue - green;
				if( within( green, -32, 31 ) && within( red_green, -8, 7 ) && within( blue_green, -8, 7 ) ) {
					m_out.push_back( static_cast< std::uint8_t >( 0x80 | ( green + 32 ) ) );
					m_out.push_back( static_cast< std::uint8_t >( ( red_green + 8 ) << 4 | ( blue_green + 8 ) ) );

					return;
				}

				m_out.insert( m_out.end( ), { 0xfe, pixel.m_r, pixel.m_g, pixel.m_b } );
			}

			std::vector< std::uint8_t >& m_out;
			rgb_t                        m_seen[ 64 ]{ };
			bool                         m_seen_set[ 64 ]{ };
			rgb_t                        m_previous{ };
			std::uint8_t                 m_run{ };
		};
	}

	void encode_qoi( const void* pixels, std::uint32_t width, std::uint32_t height, std::int32_t pitch,
	                 std::vector< std::uint8_t >& out ) {
		// the header, and room for the worst case.
		out.reserve( out.size( ) + 22 + static_cast< std::size_t >( width ) * height * 4 );
		out.insert( out.end( ), { 'q', 'o', 'i', 'f' } );
		put_be32( out, width );
		put_be32( out, height );
		out.push_back( 3 );  // RGB
		out.push_back( 0 );  // sRGB with linear alpha

		// the pixels, row by row.
		QoiWriter writer{ out };

		for( std::uint32_t y = 0; y < height; ++y ) {
			const auto* row = static_cast< const std::uint8_t* >( pixels ) +
			                  static_cast< std::size_t >( y ) * static_cast< std::size_t >( pitch );

			for( std::uint32_t x = 0; x < width; ++x )
				writer.add( { row[ x * 4 + 2 ], row[ x * 4 + 1 ], row[ x * 4 ] } );
		}

		writer.end_run( );

		// QOI's end mark.
		out.insert( out.end( ), { 0, 0, 0, 0, 0, 0, 0, 1 } );
	}

	// -- requests, from any thread --

	bool FrameRecorder::start( const std::string& prefix, double fps, double seconds ) {
		const std::lock_guard lock{ m_mutex };

		if( m_active.load( std::memory_order_acquire ) )
			return false;

		if( prefix.empty( ) || !( fps > 0.0 ) || seconds < 0.0 )
			return false;

		// the thread that presents takes it from here.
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

	// -- the presenting thread --

	void FrameRecorder::frame( IDirect3DDevice9* device ) {
		if( !m_active.load( std::memory_order_acquire ) || !device )
			return;

		++m_frame;

		if( m_requested.load( std::memory_order_acquire ) )
			take_requests( device );

		if( m_recording )
			record( device );

		service( );

		if( !m_recording )
			finish( );
	}

	void FrameRecorder::take_requests( IDirect3DDevice9* device ) {
		// a frame never waits for the lock: the next one tries again.
		const std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return;

		m_requested.store( false, std::memory_order_relaxed );

		// a start waits until the last recording is done with.
		if( !m_shared && !m_recording ) {
			m_fps     = m_next_fps;
			m_seconds = m_next_seconds;
			begin( device );
		}

		if( m_stop && m_recording )
			end( now_seconds( ) );

		m_stop = false;
	}

	void FrameRecorder::end( double now ) noexcept {
		m_recording = false;
		m_ended     = now;
	}

	void FrameRecorder::record( IDirect3DDevice9* device ) {
		// was that the last of the seconds asked for?
		const double now     = now_seconds( );
		const double elapsed = now - m_started;
		if( m_seconds > 0.0 && elapsed >= m_seconds ) {
			end( now );
			return;
		}

		// the game's own frames, whether they are copied or not.
		++m_frames_recorded;

		if( m_frames_recorded > 1 && now - m_last_frame > m_longest )
			m_longest = now - m_last_frame;

		m_last_frame = now;

		const std::int64_t step = record_step( elapsed, m_fps );
		if( step <= m_last_step )
			return;

		// the steps passed over had no frame: the game was slower than fps.
		m_skipped += static_cast< std::uint64_t >( step - m_last_step - 1 );
		m_last_step = step;
		capture( device, step );
	}

	void FrameRecorder::release( ) noexcept {
		if( m_resolve )
			m_resolve->Release( );

		m_resolve = nullptr;
	}

	void FrameRecorder::begin( IDirect3DDevice9* device ) {
		// what does the back buffer look like?
		IDirect3DSurface9* back_buffer{ };
		D3DSURFACE_DESC    description{ };
		const bool         read = SUCCEEDED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &back_buffer ) ) &&
		                  SUCCEEDED( back_buffer->GetDesc( &description ) );

		if( back_buffer )
			back_buffer->Release( );

		// what the writers get to see.
		auto shared      = std::make_shared< shared_t >( );
		shared->m_prefix = m_next_prefix;
		shared->m_width  = description.Width;
		shared->m_height = description.Height;

		// a new recording, from now on.
		m_shared          = shared;
		m_recording       = read && create_surfaces( device, description, *shared );
		m_last_step       = -1;
		m_frames_recorded = 0;
		m_saved           = 0;
		m_dropped         = 0;
		m_skipped         = 0;
		m_longest         = 0.0;
		m_started         = now_seconds( );
		m_ended           = m_started;

		if( !m_recording ) {
			char summary[ 160 ];
			std::snprintf( summary, sizeof( summary ),
			               "not recorded: the back buffer (%ux%u, format %d) can't be copied\n", description.Width,
			               description.Height, static_cast< int >( description.Format ) );
			shared->m_summary = summary;
		}

		for( std::size_t writer = 0; writer < writer_count; ++writer )
			std::thread( &FrameRecorder::write_frames, shared ).detach( );
	}

	bool FrameRecorder::create_surfaces( IDirect3DDevice9* device, const D3DSURFACE_DESC& description,
	                                     shared_t& shared ) {
		if( description.Format != D3DFMT_X8R8G8B8 && description.Format != D3DFMT_A8R8G8B8 )
			return false;

		// the copies in system memory.
		for( slot_t& slot : shared.m_slots ) {
			if( FAILED( device->CreateOffscreenPlainSurface( description.Width, description.Height, description.Format,
			                                                 D3DPOOL_SYSTEMMEM, &slot.m_surface, nullptr ) ) )
				return false;
		}

		// a multisampled back buffer can't be read, so it goes through a plain target.
		if( description.MultiSampleType == D3DMULTISAMPLE_NONE || m_resolve )
			return true;

		return SUCCEEDED( device->CreateRenderTarget( description.Width, description.Height, description.Format,
		                                              D3DMULTISAMPLE_NONE, 0, FALSE, &m_resolve, nullptr ) );
	}

	void FrameRecorder::capture( IDirect3DDevice9* device, std::int64_t step ) {
		// a surface nothing waits for any more.
		slot_t* free_slot{ };

		for( slot_t& slot : m_shared->m_slots ) {
			if( slot.m_state.load( std::memory_order_acquire ) == slot_state_t::free ) {
				free_slot = &slot;
				break;
			}
		}

		// without one the frame is lost, and counted.
		if( !free_slot || !copy_back_buffer( device, free_slot->m_surface ) ) {
			++m_dropped;
			return;
		}

		free_slot->m_frame = m_frame;
		free_slot->m_step  = step;
		free_slot->m_state.store( slot_state_t::copying, std::memory_order_release );
		++m_saved;
	}

	bool FrameRecorder::copy_back_buffer( IDirect3DDevice9* device, IDirect3DSurface9* target ) {
		com_ptr< IDirect3DSurface9 > back_buffer;

		if( FAILED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, back_buffer.put( ) ) ) )
			return false;

		IDirect3DSurface9* source = back_buffer.get( );

		// a multisampled back buffer is resolved first.
		if( m_resolve ) {
			if( FAILED( device->StretchRect( source, nullptr, m_resolve, nullptr, D3DTEXF_NONE ) ) )
				return false;

			source = m_resolve;
		}

		// queued behind the frame's drawing; nothing waits for it here.
		return SUCCEEDED( device->GetRenderTargetData( source, target ) );
	}

	void FrameRecorder::service( ) {
		if( !m_shared )
			return;

		for( slot_t& slot : m_shared->m_slots ) {
			// a copy is mapped once the GPU has made it, and unmapped once it is written.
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

			// the writers are done with this one.
			else if( state == slot_state_t::written ) {
				slot.m_surface->UnlockRect( );
				slot.m_state.store( slot_state_t::free, std::memory_order_release );
			}
		}
	}

	void FrameRecorder::finish( ) {
		if( !m_shared )
			return;

		// is a copy still on its way to the disk?
		for( const slot_t& slot : m_shared->m_slots ) {
			if( slot.m_state.load( std::memory_order_acquire ) != slot_state_t::free )
				return;
		}

		for( slot_t& slot : m_shared->m_slots ) {
			if( slot.m_surface )
				slot.m_surface->Release( );

			slot.m_surface = nullptr;
		}

		// a recording that couldn't start has said so already.
		if( m_shared->m_summary.empty( ) )
			m_shared->m_summary = summary( );

		// the writers see it and end.
		m_shared->m_done.store( true, std::memory_order_release );
		m_shared.reset( );
		m_active.store( false, std::memory_order_release );
	}

	std::string FrameRecorder::summary( ) const {
		const double seconds  = m_ended - m_started;
		const double game_fps = seconds > 0.0 ? static_cast< double >( m_frames_recorded ) / seconds : 0.0;

		// one value a line.
		char text[ 320 ];
		std::snprintf( text, sizeof( text ),
		               "fps %.3f\nsize %ux%u\nsaved %llu\ndropped %llu\nskipped %llu\ngame frames %llu\nseconds %.3f\n"
		               "game fps %.1f\nlongest frame ms %.1f\n",
		               m_fps, m_shared->m_width, m_shared->m_height, static_cast< unsigned long long >( m_saved ),
		               static_cast< unsigned long long >( m_dropped ), static_cast< unsigned long long >( m_skipped ),
		               static_cast< unsigned long long >( m_frames_recorded ), seconds, game_fps, m_longest * 1000.0 );

		return text;
	}

	// -- the writer threads --

	void FrameRecorder::write_frames( std::shared_ptr< shared_t > shared ) {
		std::vector< std::uint8_t > image;

		for( ;; ) {
			bool wrote = false;

			for( slot_t& slot : shared->m_slots ) {
				// one writer takes each frame.
				slot_state_t ready = slot_state_t::ready;
				if( !slot.m_state.compare_exchange_strong( ready, slot_state_t::writing, std::memory_order_acq_rel ) )
					continue;

				write_frame( *shared, slot, image );
				slot.m_state.store( slot_state_t::written, std::memory_order_release );
				wrote = true;
			}

			// the recording is over; the last writer out leaves its summary.
			if( shared->m_done.load( std::memory_order_acquire ) ) {
				if( shared->m_writers.fetch_sub( 1, std::memory_order_acq_rel ) == 1 ) {
					std::ofstream summary{ std::filesystem::u8path( shared->m_prefix + ".txt" ),
					                       std::ios::binary | std::ios::trunc };
					summary << shared->m_summary;
				}

				return;
			}

			// nothing to do yet.
			if( !wrote )
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
		}
	}

	void FrameRecorder::write_frame( const shared_t& shared, const slot_t& slot, std::vector< std::uint8_t >& image ) {
		image.clear( );
		encode_qoi( slot.m_bits, shared.m_width, shared.m_height, slot.m_pitch, image );

		char suffix[ 32 ];
		std::snprintf( suffix, sizeof( suffix ), "_%05lld.qoi", static_cast< long long >( slot.m_step ) );

		std::ofstream file{ std::filesystem::u8path( shared.m_prefix + suffix ), std::ios::binary | std::ios::trunc };
		file.write( reinterpret_cast< const char* >( image.data( ) ), static_cast< std::streamsize >( image.size( ) ) );
	}
}
