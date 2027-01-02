#pragma once

#include "steam/steam_api.h"

#include "../private_member.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace p2sr::tests {
	// where a function that Steam exports is kept once it was found.
	template < typename pointer_t >
	inline std::atomic< pointer_t > ExportedFunction< pointer_t >::* g_found{ };

	using get_steam_friends_t = sdk::ISteamFriends* (*)( );
	using count_friends_t     = int ( * )( sdk::ISteamFriends* friends, int flags );
	using friend_at_t         = std::uint64_t ( * )( sdk::ISteamFriends* friends, int index, int flags );

	template struct private_member_t< g_found< get_steam_friends_t >, &ExportedFunction< get_steam_friends_t >::m_function >;
	template struct private_member_t< g_found< count_friends_t >, &ExportedFunction< count_friends_t >::m_function >;
	template struct private_member_t< g_found< friend_at_t >, &ExportedFunction< friend_at_t >::m_function >;

	// a Steam whose player has those friends, for programs without the game's. while it isn't there, there is no Steam.
	class FakeFriends {
	public:
		explicit FakeFriends( std::vector< std::uint64_t > friends ) {
			s_friends = std::move( friends );
			answer_with( &get_steam_friends, &count_friends, &friend_at );
		}

		~FakeFriends( ) {
			answer_with( nullptr, nullptr, nullptr );
		}

		FakeFriends( const FakeFriends& )            = delete;
		FakeFriends& operator=( const FakeFriends& ) = delete;

	private:
		static void answer_with( get_steam_friends_t get, count_friends_t count, friend_at_t at ) {
			sdk::SteamFriends.*g_found< get_steam_friends_t >              = get;
			sdk::ISteamFriends::GetFriendCount.*g_found< count_friends_t > = count;
			sdk::ISteamFriends::GetFriendByIndex.*g_found< friend_at_t >   = at;
		}

		static sdk::ISteamFriends* get_steam_friends( ) {
			static sdk::ISteamFriends steam{ };
			return &steam;
		}

		static int count_friends( sdk::ISteamFriends*, int ) {
			return static_cast< int >( s_friends.size( ) );
		}

		static std::uint64_t friend_at( sdk::ISteamFriends*, int index, int ) {
			return s_friends[ static_cast< std::size_t >( index ) ];
		}

		static inline std::vector< std::uint64_t > s_friends;
	};
}
