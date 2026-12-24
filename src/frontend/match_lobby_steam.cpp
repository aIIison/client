#include "match_lobby.h"

#include "console.h"
#include "text.h"

#include <algorithm>
#include <cstring>

// the coop lobby's Steam side: the invites friends send, the friends list and their pictures.
namespace p2sr {
	namespace {
		// the callback Steam sends a LobbyInvite_t with (k_iSteamMatchmakingCallbacks + 3).
		constexpr std::int32_t lobby_invite_callback{ 503 };
		static_assert( sizeof( MatchLobby::steam_invite_t ) == 24, "Steam's LobbyInvite_t is three 64-bit IDs" );

		// the account type of a lobby's Steam ID (k_EAccountTypeChat), which is in bits 52 to 55.
		constexpr std::uint64_t account_type_chat{ 8 };

		// only real friends (k_EFriendFlagImmediate).
		constexpr int friend_flag_immediate{ 0x04 };

		// one of Steam's interfaces, or null. the finish screen compares times with friends even with the
		// lobby disabled, so not everything here waits for connect_steam( ).
		template < typename interface_t >
		interface_t* steam_interface( const Exported< Free< interface_t*( ) > >& exported ) {
			const auto get = &exported;
			return get ? get( ) : nullptr;
		}

		// how many friends there are, or -1 without Steam, and the function that gives each one's ID.
		struct friend_list_t {
			int                                               m_count;
			decltype( &sdk::ISteamFriends::GetFriendByIndex ) m_index;
		};

		friend_list_t friend_list( sdk::ISteamFriends* friends ) {
			const auto count = &sdk::ISteamFriends::GetFriendCount;
			const auto index = &sdk::ISteamFriends::GetFriendByIndex;

			if( !friends || !count || !index )
				return { -1, index };

			return { count( friends, friend_flag_immediate ), index };
		}

		// whether the friend plays Portal 2 now.
		bool plays_portal2( decltype( &sdk::ISteamFriends::GetFriendGamePlayed ) played, sdk::ISteamFriends* friends,
		                    std::uint64_t id ) {
			// Steam's FriendGameInfo_t starts with the game's ID.
			std::uint8_t  info[ 32 ]{ };
			std::uint64_t game{ };
			const bool    playing = played( friends, id, info );
			std::memcpy( &game, info, sizeof( game ) );

			return playing && MatchLobby::portal2_game( game );
		}

		// the players of Portal 2 first, then by name, in any case.
		bool friend_before( const lobby_friend_t& left, const lobby_friend_t& right ) noexcept {
			if( left.m_in_game != right.m_in_game )
				return left.m_in_game;

			const char* left_name  = left.m_name;
			const char* right_name = right.m_name;

			while( *left_name && lowercase( *left_name ) == lowercase( *right_name ) ) {
				++left_name;
				++right_name;
			}

			return lowercase( *left_name ) < lowercase( *right_name );
		}

	}

	// -- connecting --

	void MatchLobby::connect_steam( ) {
		const auto friends     = &sdk::SteamFriends;
		const auto matchmaking = &sdk::SteamMatchmaking;
		const auto utils       = &sdk::SteamUtils;
		const auto add         = &sdk::SteamAPI_RegisterCallback;

		// is everything there?
		const bool found = friends && matchmaking && utils && add;
		if( !found ) {
			console_print( "[p2sr] coop_lobby: the Steam API's friends and invites weren't found; invite through the "
			               "Steam overlay\n" );

			return;
		}

		// all three interfaces or none.
		m_friends     = friends( );
		m_matchmaking = matchmaking( );
		m_utils       = utils( );

		if( !m_friends || !m_matchmaking || !m_utils ) {
			m_friends     = nullptr;
			m_matchmaking = nullptr;
			m_utils       = nullptr;

			return;
		}

		// from here on every invite comes to on_invite( ). Steam sets the callback's flag and its event itself.
		add( &m_invite_callback, lobby_invite_callback );
	}

	void MatchLobby::disconnect_steam( ) {
		if( ( m_invite_callback.m_nCallbackFlags & sdk::CCallbackBase::k_ECallbackFlagsRegistered ) == 0 )
			return;

		if( const auto unregister = &sdk::SteamAPI_UnregisterCallback )
			unregister( &m_invite_callback );

		m_invite_callback.m_nCallbackFlags = 0;
	}

	// -- the invites that come in --

	void MatchLobby::InviteCallback::Run( void* data ) {
		if( !data )
			return;

		steam_invite_t invite{ };
		std::memcpy( &invite, data, sizeof( invite ) );
		m_lobby.on_invite( invite );
	}

	// Steam calls this one only for the results of calls, and an invite isn't one.
	void MatchLobby::InviteCallback::Run( void* data, bool, std::uint64_t ) {
		Run( data );
	}

	int MatchLobby::InviteCallback::GetCallbackSizeBytes( ) {
		return static_cast< int >( sizeof( steam_invite_t ) );
	}

	bool MatchLobby::portal2_game( std::uint64_t game ) noexcept {
		// the app is in the low 24 bits.
		return ( game & 0xffffff ) == portal2_app_id;
	}

	const char* MatchLobby::invite_refusal( const steam_invite_t& invite, int relationship ) noexcept {
		if( !portal2_game( invite.m_game ) )
			return "it is for another game";

		if( ( ( invite.m_lobby >> 52 ) & 0xf ) != account_type_chat )
			return "it isn't for a Steam lobby";

		if( relationship != friend_relationship )
			return "the sender isn't a friend";

		return nullptr;
	}

	// Steam tells the game of every lobby invite, for other games too, and strangers and bots send those.
	void MatchLobby::on_invite( const steam_invite_t& steam_invite ) {
		const auto relation = &sdk::ISteamFriends::GetFriendRelationship;
		const int  known    = m_friends && relation ? relation( m_friends, steam_invite.m_from ) : -1;

		// is it one to show?
		const char* refusal = invite_refusal( steam_invite, known );
		if( refusal ) {
			console_detail( "[p2sr] coop_lobby: an invite was dropped: %s\n", refusal );
			return;
		}

		// a new invite to the same lobby takes the old one's place, and a full list loses its oldest.
		forget_invite( steam_invite.m_lobby );

		if( m_invite_count == max_invites ) {
			std::memmove( m_invites, m_invites + 1, sizeof( lobby_invite_t ) * ( max_invites - 1 ) );
			--m_invite_count;
		}

		lobby_invite_t& invite = m_invites[ m_invite_count++ ];
		invite                 = { };
		invite.m_from          = steam_invite.m_from;
		invite.m_lobby         = steam_invite.m_lobby;

		const auto  name_of = &sdk::ISteamFriends::GetFriendPersonaName;
		const char* name    = m_friends && name_of ? name_of( m_friends, invite.m_from ) : nullptr;
		copy_text( invite.m_name, name && *name ? name : "A friend" );

		// tell the client.
		if( m_sources.m_changed )
			m_sources.m_changed( m_sources.m_context );
	}

	void MatchLobby::forget_invite( std::uint64_t lobby ) noexcept {
		for( std::size_t index = 0; index < m_invite_count; ++index ) {
			if( m_invites[ index ].m_lobby != lobby )
				continue;

			std::memmove( m_invites + index, m_invites + index + 1,
			              sizeof( lobby_invite_t ) * ( m_invite_count - index - 1 ) );
			--m_invite_count;

			return;
		}
	}

	std::size_t MatchLobby::invites( lobby_invite_t* out, std::size_t capacity ) const {
		const std::size_t count = std::min( capacity, m_invite_count );
		if( out && count )
			std::memcpy( out, m_invites + ( m_invite_count - count ), sizeof( lobby_invite_t ) * count );

		return out ? count : 0;
	}

	// -- friends --

	bool MatchLobby::invite_overlay( ) {
		const auto enabled = &sdk::ISteamUtils::IsOverlayEnabled;
		const auto dialog  = &sdk::ISteamFriends::ActivateGameOverlayInviteDialog;

		// only a hosted lobby can invite, and the overlay has to be on.
		if( !can_invite( ) || !m_friends )
			return false;

		if( !enabled || !dialog || !enabled( m_utils ) )
			return false;

		dialog( m_friends, m_state.m_lobby );
		return true;
	}

	bool MatchLobby::invite( std::uint64_t friend_id ) {
		const auto send = &sdk::ISteamMatchmaking::InviteUserToLobby;
		if( !can_invite( ) || !friend_id )
			return false;

		if( !m_matchmaking || !send )
			return false;

		return send( m_matchmaking, m_state.m_lobby, friend_id );
	}

	bool MatchLobby::friend_ids( std::vector< std::uint64_t >& ids ) const {
		ids.clear( );

		// this works without the lobby's own connection too.
		sdk::ISteamFriends* const friends = m_friends ? m_friends : steam_interface( sdk::SteamFriends );
		const friend_list_t       list    = friend_list( friends );
		if( list.m_count < 0 )
			return false;

		// every one, whatever they do now.
		ids.reserve( static_cast< std::size_t >( list.m_count ) );

		for( int at = 0; at < list.m_count; ++at ) {
			const std::uint64_t id = list.m_index( friends, at, friend_flag_immediate );
			if( id )
				ids.push_back( id );
		}

		return true;
	}

	std::size_t MatchLobby::friends( lobby_friend_t* out, std::size_t capacity ) const {
		const friend_list_t list = friend_list( m_friends );
		if( !out || !capacity || list.m_count < 0 )
			return 0;

		const auto state  = &sdk::ISteamFriends::GetFriendPersonaState;
		const auto name   = &sdk::ISteamFriends::GetFriendPersonaName;
		const auto played = &sdk::ISteamFriends::GetFriendGamePlayed;
		if( !state || !name || !played )
			return 0;

		// only friends who are online: state 0 is offline. the players of Portal 2 come in the first pass,
		// so a full list keeps them.
		std::size_t found = 0;

		for( int pass = 0; pass < 2; ++pass ) {
			for( int at = 0; at < list.m_count && found < capacity; ++at ) {
				const std::uint64_t id = list.m_index( m_friends, at, friend_flag_immediate );
				if( !id || state( m_friends, id ) == 0 )
					continue;

				const bool in_game = plays_portal2( played, m_friends, id );
				if( in_game != ( pass == 0 ) )
					continue;

				lobby_friend_t& entry = out[ found++ ];
				entry                 = { };
				entry.m_id            = id;
				entry.m_in_game       = in_game;

				const char* persona = name( m_friends, id );
				copy_text( entry.m_name, persona && *persona ? persona : "Friend" );
			}
		}

		// in the order the player sees them.
		std::sort( out, out + found, friend_before );
		return found;
	}

	avatar_status_t MatchLobby::avatar( std::uint64_t id, avatar_t& out ) const {
		return find_avatar( id, false, out );
	}

	avatar_status_t MatchLobby::medium_avatar( std::uint64_t id, avatar_t& out ) const {
		return find_avatar( id, true, out );
	}

	avatar_status_t MatchLobby::find_avatar( std::uint64_t id, bool medium, avatar_t& out ) const {
		sdk::ISteamFriends* const friends = m_friends ? m_friends : steam_interface( sdk::SteamFriends );
		sdk::ISteamUtils* const   utils   = m_utils ? m_utils : steam_interface( sdk::SteamUtils );

		// is everything there?
		if( !id || !friends || !utils )
			return avatar_status_t::none;

		const auto ask     = &sdk::ISteamFriends::RequestUserInformation;
		const auto picture = medium ? &sdk::ISteamFriends::GetMediumFriendAvatar
		                            : &sdk::ISteamFriends::GetSmallFriendAvatar;
		const auto size    = &sdk::ISteamUtils::GetImageSize;
		const auto rgba    = &sdk::ISteamUtils::GetImageRGBA;
		if( !ask || !picture || !size || !rgba )
			return avatar_status_t::none;

		// Steam knows nothing of a user who isn't a friend until it is asked, for the picture and not only
		// the name. for a friend this does nothing.
		ask( friends, id, false );

		// 0 until Steam has the picture, which it fetches on this call.
		const int image = picture( friends, id );
		if( image <= 0 )
			return avatar_status_t::pending;

		// it has to fit.
		constexpr auto side = static_cast< std::uint32_t >( avatar_t::max_side );
		std::uint32_t  width{ };
		std::uint32_t  height{ };
		if( !size( utils, image, &width, &height ) || width == 0 || height == 0 )
			return avatar_status_t::none;

		if( width > side || height > side )
			return avatar_status_t::none;

		if( !rgba( utils, image, out.m_rgba, static_cast< int >( width * height * 4 ) ) )
			return avatar_status_t::none;

		out.m_width  = static_cast< std::int32_t >( width );
		out.m_height = static_cast< std::int32_t >( height );

		return avatar_status_t::ready;
	}

}
