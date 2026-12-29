#include "steam/steam_ugc.h"
#include "steam_call.h"
#include "tests.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		using answer_t = sdk::SteamUGCQueryCompleted_t;
		using call_t   = SteamCall< answer_t >;

		constexpr std::uint64_t first_call{ 41 };
		constexpr std::uint64_t second_call{ 42 };

		// Steam's list of who waits for which call. like Steam's it takes an entry off only once its Run is over.
		struct fake_steam_t {
			std::vector< std::pair< sdk::CCallbackBase*, std::uint64_t > > m_waiting;
			bool                                                           m_broken{ };  // an entry was taken off twice

			void remove( sdk::CCallbackBase* callback, std::uint64_t call ) {
				const auto entry = std::find( m_waiting.begin( ), m_waiting.end( ), std::make_pair( callback, call ) );
				if( entry == m_waiting.end( ) )
					m_broken = true;
				else
					m_waiting.erase( entry );
			}

			void answer( std::uint64_t call, answer_t* data, bool failed ) {
				const auto waits = [ call ]( const auto& entry ) { return entry.second == call; };
				const auto entry = std::find_if( m_waiting.begin( ), m_waiting.end( ), waits );
				if( entry == m_waiting.end( ) )
					return;

				sdk::CCallbackBase* const callback = entry->first;
				callback->Run( data, failed, call );
				remove( callback, call );
			}
		};

		fake_steam_t g_steam;

		void add( sdk::CCallbackBase* callback, std::uint64_t call ) {
			g_steam.m_waiting.emplace_back( callback, call );
		}

		void remove( sdk::CCallbackBase* callback, std::uint64_t call ) {
			g_steam.remove( callback, call );
		}

		// who asked, and what it does when the answer comes.
		struct asker_t {
			call_t        m_call;
			int           m_answers{ };
			std::uint32_t m_results{ };
			bool          m_failed{ };
			bool          m_cancels{ };
			std::uint64_t m_next{ };

			asker_t( ) {
				g_steam = { };
				m_call.connect( &add, &remove );
			}

			static void answered( void* context, const answer_t* answer ) {
				asker_t& self = *static_cast< asker_t* >( context );
				++self.m_answers;
				self.m_failed  = !answer;
				self.m_results = answer ? answer->m_unNumResultsReturned : 0;

				if( self.m_cancels )
					self.m_call.cancel( );

				if( const std::uint64_t next = std::exchange( self.m_next, 0 ) )
					self.ask( next );
			}

			bool ask( std::uint64_t call ) {
				return m_call.wait( call, &answered, this );
			}
		};

		// an answer comes once, with its data, and a broken call says so.
		bool test_answer( ) {
			asker_t  asker;
			answer_t data{ };
			data.m_unNumResultsReturned = 7;

			// what Steam reads of the object to fetch the answer.
			if( asker.m_call.m_iCallback != 3401 || asker.m_call.GetCallbackSizeBytes( ) != 280 )
				return false;

			if( asker.ask( 0 ) || !asker.ask( first_call ) || !asker.m_call.waiting( ) )
				return false;

			g_steam.answer( first_call, &data, false );
			g_steam.answer( first_call, &data, false );
			if( asker.m_answers != 1 || asker.m_results != 7 || asker.m_failed || asker.m_call.waiting( ) )
				return false;

			asker.ask( second_call );
			g_steam.answer( second_call, &data, true );

			return asker.m_answers == 2 && asker.m_failed && g_steam.m_waiting.empty( ) && !g_steam.m_broken;
		}

		// a cancelled or replaced call's answer goes nowhere, and an object that goes waits for nothing.
		bool test_cancel( ) {
			answer_t data{ };
			{
				asker_t asker;
				asker.ask( first_call );
				asker.ask( second_call );
				if( g_steam.m_waiting.size( ) != 1 )
					return false;

				g_steam.answer( first_call, &data, false );
				if( asker.m_answers != 0 )
					return false;

				asker.m_call.cancel( );
				asker.m_call.cancel( );
				g_steam.answer( second_call, &data, false );
				if( asker.m_answers != 0 || !g_steam.m_waiting.empty( ) )
					return false;

				asker.ask( first_call );
			}

			return g_steam.m_waiting.empty( ) && !g_steam.m_broken;
		}

		// whoever gets the answer may cancel or ask again at once: Steam's entry still goes only once.
		bool test_inside_answer( ) {
			asker_t  asker;
			answer_t data{ };
			asker.m_cancels = true;
			asker.m_next    = second_call;
			asker.ask( first_call );
			g_steam.answer( first_call, &data, false );
			if( asker.m_answers != 1 || !asker.m_call.waiting( ) || g_steam.m_waiting.size( ) != 1 )
				return false;

			g_steam.answer( second_call, &data, false );

			return asker.m_answers == 2 && g_steam.m_waiting.empty( ) && !g_steam.m_broken;
		}

		// without Steam's functions nothing waits.
		bool test_not_connected( ) {
			asker_t asker;
			if( asker.m_call.connect( &add, nullptr ) || asker.ask( first_call ) )
				return false;

			// the tests run without Steam's library.
			if( asker.m_call.connect( ) || asker.ask( first_call ) )
				return false;

			asker.m_call.cancel( );

			return !asker.m_call.waiting( ) && g_steam.m_waiting.empty( );
		}

		constexpr test_t tests[]{
		    { "steam call answer", test_answer },
		    { "steam call cancel", test_cancel },
		    { "steam call inside the answer", test_inside_answer },
		    { "steam call not connected", test_not_connected },
		};
	}

	test_table_t steam_call_tests( ) noexcept {
		return make_table( tests );
	}
}
