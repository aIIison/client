#pragma once

#include "steam/steam_api.h"

#include <cstdint>
#include <utility>

namespace p2sr {
	// waits for the answer to one call at a time. it comes on the game thread, from the engine's frame, and never while a
	// level loads. answer_t is Steam's own struct for it, with its number as k_iCallback.
	template < typename answer_t >
	class SteamCall final : public sdk::CCallbackBase {
	public:
		using register_fn_t = void ( * )( sdk::CCallbackBase* callback, std::uint64_t call );

		// answer is null when the call broke, and gone once this returns.
		using answered_fn_t = void ( * )( void* context, const answer_t* answer );

		SteamCall( ) {
			m_iCallback = answer_t::k_iCallback;
		}

		~SteamCall( ) {
			cancel( );
		}

		SteamCall( const SteamCall& )            = delete;
		SteamCall& operator=( const SteamCall& ) = delete;

		// Steam's own two functions. false without them: then nothing waits.
		bool connect( ) {
			return connect( &sdk::SteamAPI_RegisterCallResult, &sdk::SteamAPI_UnregisterCallResult );
		}

		// others in their place; tests pass their own.
		bool connect( register_fn_t add, register_fn_t remove ) {
			cancel( );
			m_add    = add && remove ? add : nullptr;
			m_remove = m_add ? remove : nullptr;

			return m_add != nullptr;
		}

		// false for a call of 0, which Steam didn't take. an earlier call's answer isn't wanted any more.
		bool wait( std::uint64_t call, answered_fn_t answered, void* context ) {
			cancel( );
			if( !call || !m_add )
				return false;

			m_call     = call;
			m_answered = answered;
			m_context  = context;
			m_add( this, call );

			return true;
		}

		// the answer isn't wanted any more. what the call asked for still happens.
		void cancel( ) {
			if( const std::uint64_t call = std::exchange( m_call, 0 ) )
				m_remove( this, call );
		}

		bool waiting( ) const noexcept {
			return m_call != 0;
		}

		// only news comes this way, and nobody asked for any.
		void Run( void* ) override {
		}

		void Run( void* data, bool io_failure, std::uint64_t call ) override {
			if( !m_call || call != m_call )
				return;

			// Steam takes the call off its list once this returns. a cancel( ) on the way would free that entry
			// twice, so nothing waits from here on.
			m_call = 0;
			m_answered( m_context, io_failure ? nullptr : static_cast< const answer_t* >( data ) );
		}

		int GetCallbackSizeBytes( ) override {
			return static_cast< int >( sizeof( answer_t ) );
		}

	private:
		register_fn_t m_add{ };
		register_fn_t m_remove{ };
		std::uint64_t m_call{ };
		answered_fn_t m_answered{ };
		void*         m_context{ };
	};
}
