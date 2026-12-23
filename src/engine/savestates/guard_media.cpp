// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "abi.h"
#include "engine_signatures.h"
#include "module.h"
#include "os.h"
#include "patches.h"
#include "pin_set.h"
#include "rtti.h"
#include "x86.h"

namespace p2sr::savestates::guards {

	// MP3 decoders. the engine mixes audio itself but decodes MP3 (voice
	// lines, music) through vaudio_miles: each decoder is a CMilesMP3 in the
	// arena wrapping a Miles stream whose state is on Miles' own heap. a
	// decoder destroyed after the save frees its stream, and a restore brings
	// back a channel pointing at it (a crash in mssmp3.asi), so destroying a
	// decoder a savestate refers to waits.
	namespace sound {

		namespace {

			using create_fn_t  = void*(P2SR_THISCALL*)( void* self, void* events );
			using destroy_fn_t = void( P2SR_THISCALL* )( void* self, void* decoder );

			create_fn_t    g_create{ };
			destroy_fn_t   g_destroy{ };
			void*          g_audio{ };  // the engine's CVAudio, learnt from the calls
			bool           g_hooked{ };
			PinSet< 512 >* g_decoders{ };

			void destroy( void* decoder ) {
				g_destroy( g_audio, decoder );
			}

			struct hooks_t {
				static void* P2SR_THISCALL_HOOK Create( void* self P2SR_EDX, void* events ) {
					g_audio       = self;
					void* decoder = g_create( self, events );
					if( decoder )
						g_decoders->created( decoder );

					return decoder;
				}

				static void P2SR_THISCALL_HOOK Destroy( void* self P2SR_EDX, void* decoder ) {
					g_audio = self;

					if( decoder && g_decoders->destroyed( decoder ) )
						g_destroy( self, decoder );
				}
			};

		}

		bool hook( std::uintptr_t base, std::size_t ) {
			if( g_hooked )
				return true;

			const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
			void** const vtable = rtti::find_vtable( Module{ Address{ base } }, signatures.audio_type );

			if( !vtable )
				return false;

			// both functions pop the expected bytes of arguments, or the layout changed.
			void* const create  = vtable[ signatures.audio_create_decoder_slot ];
			void* const destroy = vtable[ signatures.audio_destroy_decoder_slot ];
			const int   popped  = signatures.audio_decoder_popped_bytes;
			if( popped >= 0 && ( x86::popped_bytes( create ) != popped || x86::popped_bytes( destroy ) != popped ) )
				return false;

			static PinSet< 512 > decoders;
			g_decoders = &decoders;

			// destroy first: it must know the decoders before create tracks them.
			g_hooked = patch_slot( &vtable[ signatures.audio_destroy_decoder_slot ],
			                       reinterpret_cast< void* >( &hooks_t::Destroy ),
			                       reinterpret_cast< void** >( &g_destroy ) ) &&
			           patch_slot( &vtable[ signatures.audio_create_decoder_slot ],
			                       reinterpret_cast< void* >( &hooks_t::Create ),
			                       reinterpret_cast< void** >( &g_create ) );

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

	// Bink videos (elevator screens, video panels). each HBINK is in the
	// arena, but Bink's reader thread, file handle and globals are not: a
	// video open at the save and closed later (a level change closes them
	// all) would come back closed, and one opened after the save would stay
	// open in Bink while the restore frees its HBINK.
	namespace video {

		namespace {

			// Bink's exports, __stdcall on Windows: HBINK BinkOpen( name, flags ), void BinkClose( HBINK ).
			using open_fn_t  = void*(P2SR_STDCALL*)( const char* name, std::uint32_t flags );
			using close_fn_t = void( P2SR_STDCALL* )( void* video );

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

			const game::engine_signatures_t& signatures     = game::portal2_engine_signatures( );
			void* const                      open_function  = exported( base, signatures.bink_open_export );
			void* const                      close_function = exported( base, signatures.bink_close_export );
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
