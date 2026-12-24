// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "abi.h"
#include "linux_build.h"
#include "module.h"
#include "patches.h"
#include "pin_set.h"
#include "typed_hook.h"
#include "vaudio/vaudio.h"
#include "x86.h"

namespace p2sr::savestates::guards {

	// MP3 decoders. each is in the arena, but the Miles stream it wraps is not:
	// destroying a decoder that a savestate refers to waits.
	namespace sound {

		namespace {

			sdk::IVAudio*  g_audio{ };  // the engine's, learnt from the calls
			bool           g_hooked{ };
			PinSet< 512 >* g_decoders{ };

			struct hooks_t {
				static void* CreateMP3StreamDecoder( sdk::IVAudio* audio, void* events ) {
					g_audio       = audio;
					void* decoder = m_CreateMP3StreamDecoder.original( audio, events );
					if( decoder )
						g_decoders->created( decoder );

					return decoder;
				}

				static void DestroyMP3StreamDecoder( sdk::IVAudio* audio, void* decoder ) {
					g_audio = audio;

					if( decoder && g_decoders->destroyed( decoder ) )
						m_DestroyMP3StreamDecoder.original( audio, decoder );
				}

				// they stay in until the process ends.
				static inline Hook< void*( sdk::IVAudio* audio, void* events ) > m_CreateMP3StreamDecoder;
				static inline Hook< void( sdk::IVAudio* audio, void* decoder ) > m_DestroyMP3StreamDecoder;
			};

			void destroy( void* decoder ) {
				hooks_t::m_DestroyMP3StreamDecoder.original( g_audio, decoder );
			}

			// on Windows a function pops its arguments, so one that pops others has changed.
			template < typename function_t >
			bool takes_one_argument( const slot_address_t< function_t >& entry ) {
				return entry &&
				       ( os::linux_build || x86::popped_bytes( entry.function( ).template as< void* >( ) ) == 4 );
			}

		}

		bool hook( std::uintptr_t base, std::size_t ) {
			if( g_hooked )
				return true;

			const Module              module{ Address{ base } };
			const sdk::IVAudio* const audio = sdk::CVAudio.find( module );
			if( !takes_one_argument( &audio->CreateMP3StreamDecoder ) ||
			    !takes_one_argument( &audio->DestroyMP3StreamDecoder ) )
				return false;

			static PinSet< 512 > decoders;
			g_decoders = &decoders;

			// destroy first: it must know the decoders before create tracks them.
			g_hooked = hooks_t::m_DestroyMP3StreamDecoder.install_on_top< &hooks_t::DestroyMP3StreamDecoder >(
			               &audio->DestroyMP3StreamDecoder, module ) &&
			           hooks_t::m_CreateMP3StreamDecoder.install_on_top< &hooks_t::CreateMP3StreamDecoder >(
			               &audio->CreateMP3StreamDecoder, module );

			return g_hooked;
		}

		bool hooked( ) noexcept {
			return g_hooked && !g_decoders->overflowed( );
		}

		void on_save( std::size_t slot ) {
			if( g_hooked )
				g_decoders->pin( slot );
		}

		void before_restore( std::size_t slot ) {
			if( g_hooked )
				g_decoders->discard( slot, &destroy );
		}

		void after_restore( std::size_t slot ) {
			if( g_hooked )
				g_decoders->revive( slot );
		}

		void on_drop( std::size_t slot ) {
			if( g_hooked )
				g_decoders->unpin( slot, &destroy );
		}

	}

	// Bink videos (elevator screens, video panels). each is in the arena, but its
	// reader thread and file are Bink's own: closing one a savestate has waits.
	namespace video {

		namespace {

			// Bink's exports, __stdcall on Windows: HBINK BinkOpen( name, flags ), void BinkClose( HBINK ).
			using open_fn_t  = void*(P2SR_STDCALL*)( const char* name, std::uint32_t flags );
			using close_fn_t = void( P2SR_STDCALL* )( void* video );

			constexpr const char* open_export{ os::linux_build ? "BinkOpen" : "_BinkOpen@8" };
			constexpr const char* close_export{ os::linux_build ? "BinkClose" : "_BinkClose@4" };

			Detour         g_open;
			Detour         g_close;
			bool           g_hooked{ };
			PinSet< 256 >* g_videos{ };

			void close( void* video ) {
				reinterpret_cast< close_fn_t >( g_close.trampoline( ) )( video );
			}

			void* P2SR_STDCALL open( const char* name, std::uint32_t flags ) {
				void* video = reinterpret_cast< open_fn_t >( g_open.trampoline( ) )( name, flags );
				if( video )
					g_videos->created( video );

				return video;
			}

			void P2SR_STDCALL closing( void* video ) {
				if( video && g_videos->destroyed( video ) )
					close( video );
			}

		}

		bool hook( std::uintptr_t base ) {
			if( g_hooked )
				return true;

			void* const open_function  = exported( base, open_export );
			void* const close_function = exported( base, close_export );
			if( !open_function || !close_function )
				return false;

			static PinSet< 256 > videos;
			g_videos = &videos;

			// close first: it must know the videos before open tracks them.
			g_hooked = detour( g_close, close_function, reinterpret_cast< void* >( &closing ) ) &&
			           detour( g_open, open_function, reinterpret_cast< void* >( &open ) );

			return g_hooked;
		}

		bool hooked( ) noexcept {
			return g_hooked && !g_videos->overflowed( );
		}

		void on_save( std::size_t slot ) {
			if( g_hooked )
				g_videos->pin( slot );
		}

		void before_restore( std::size_t slot ) {
			if( g_hooked )
				g_videos->discard( slot, &close );
		}

		void after_restore( std::size_t slot ) {
			if( g_hooked )
				g_videos->revive( slot );
		}

		void on_drop( std::size_t slot ) {
			if( g_hooked )
				g_videos->unpin( slot, &close );
		}

	}

}
