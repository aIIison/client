#include "match_lobby.h"

#include "console.h"
#include "frontend_signatures.h"
#include "module.h"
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

		// the flag Steam's RegisterCallback sets in a CCallbackBase.
		constexpr std::uint8_t callback_registered{ 0x01 };

		// only real friends (k_EFriendFlagImmediate).
		constexpr int friend_flag_immediate{ 0x04 };

		// Steam's interfaces, by the exports that return them.
		constexpr const char* friends_interface{ "SteamAPI_SteamFriends_v017" };
		constexpr const char* utils_interface{ "SteamAPI_SteamUtils_v010" };

		// one of the Steam library's C functions, or null.
		template < typename function_t >
		function_t steam_export( const char* name ) noexcept {
			const char* module = game::portal2_frontend_signatures( ).steam_api_module;
			return module ? Module{ module }.export_function< function_t >( name ) : nullptr;
		}

		// one of Steam's interfaces, or null. the finish screen compares times with friends even with the
		// lobby disabled, so not everything here waits for connect_steam( ).
		void* steam_interface( const char* name ) {
			using interface_fn_t = void*(P2SR_CDECL*)( );
			const auto get       = steam_export< interface_fn_t >( name );

			return get ? get( ) : nullptr;
		}

		// how many friends there are, or -1 without Steam, and the function that gives each one's ID.
		struct friend_list_t {
			using index_fn_t = std::uint64_t( P2SR_CDECL* )( void* self, int index, int flags );

			int        m_count;
			index_fn_t m_index;
		};

		friend_list_t friend_list( void* friends ) {
			using count_fn_t = int( P2SR_CDECL* )( void* self, int flags );
			const auto count = steam_export< count_fn_t >( "SteamAPI_ISteamFriends_GetFriendCount" );
			const auto index = steam_export< friend_list_t::index_fn_t >( "SteamAPI_ISteamFriends_GetFriendByIndex" );

			if( !friends || !count || !index )
				return { -1, index };

			return { count( friends, friend_flag_immediate ), index };
		}

		using name_fn_t   = const char*(P2SR_CDECL*)( void* friends, std::uint64_t id );
		using played_fn_t = bool( P2SR_CDECL* )( void* friends, std::uint64_t id, void* info );

		constexpr const char* name_export{ "SteamAPI_ISteamFriends_GetFriendPersonaName" };

		// whether the friend plays Portal 2 now.
		bool plays_portal2( played_fn_t played, void* friends, std::uint64_t id ) {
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
		using interface_fn_t   = void*(P2SR_CDECL*)( );
		using register_fn_t    = void( P2SR_CDECL* )( void* callback, std::int32_t id );
		const auto friends     = steam_export< interface_fn_t >( friends_interface );
		const auto matchmaking = steam_export< interface_fn_t >( "SteamAPI_SteamMatchmaking_v009" );
		const auto utils       = steam_export< interface_fn_t >( utils_interface );
		const auto add         = steam_export< register_fn_t >( "SteamAPI_RegisterCallback" );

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

		// hear of invites. Steam sets the callback's registered flag and its ID itself.
		const game::frontend_signatures_t& names               = game::portal2_frontend_signatures( );
		m_callback_vmt[ names.steam_callback_run_slot ]        = reinterpret_cast< void* >( &RunInvite );
		m_callback_vmt[ names.steam_callback_run_result_slot ] = reinterpret_cast< void* >( &RunInviteResult );
		m_callback_vmt[ names.steam_callback_size_slot ]       = reinterpret_cast< void* >( &InviteSize );

		m_callback         = { };
		m_callback.m_vmt   = m_callback_vmt;
		m_callback.m_id    = lobby_invite_callback;
		m_callback.m_lobby = this;

		// from here on every invite comes to on_invite( ).
		add( &m_callback, lobby_invite_callback );
	}

	void MatchLobby::disconnect_steam( ) {
		if( ( m_callback.m_flags & callback_registered ) == 0 )
			return;

		using unregister_fn_t = void( P2SR_CDECL* )( void* callback );
		if( const auto unregister = steam_export< unregister_fn_t >( "SteamAPI_UnregisterCallback" ) )
			unregister( &m_callback );
	}

	// -- the invites that come in --

	void MatchLobby::run_invite( void* self, const void* data ) {
		auto* callback = static_cast< steam_callback_t* >( self );
		if( !callback || !callback->m_lobby || !data )
			return;

		steam_invite_t invite{ };
		std::memcpy( &invite, data, sizeof( invite ) );
		callback->m_lobby->on_invite( invite );
	}

	void P2SR_THISCALL_HOOK MatchLobby::RunInvite( void* self P2SR_EDX, void* data ) {
		run_invite( self, data );
	}

	// Steam calls this one only for the results of calls, and an invite isn't one.
	void P2SR_THISCALL_HOOK MatchLobby::RunInviteResult( void* self P2SR_EDX, void* data, bool, std::uint64_t ) {
		run_invite( self, data );
	}

	std::int32_t P2SR_THISCALL_HOOK MatchLobby::InviteSize( void* P2SR_EDX ) {
		return static_cast< std::int32_t >( sizeof( steam_invite_t ) );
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
		using relationship_fn_t = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		const auto relation     = steam_export< relationship_fn_t >( "SteamAPI_ISteamFriends_GetFriendRelationship" );
		const int  known        = m_friends && relation ? relation( m_friends, steam_invite.m_from ) : -1;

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

		const auto  name_of = steam_export< name_fn_t >( name_export );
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
		using enabled_fn_t = bool( P2SR_CDECL* )( void* self );
		using dialog_fn_t  = void( P2SR_CDECL* )( void* self, std::uint64_t lobby );
		const auto enabled = steam_export< enabled_fn_t >( "SteamAPI_ISteamUtils_IsOverlayEnabled" );
		const auto dialog  = steam_export< dialog_fn_t >( "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog" );

		// only a hosted lobby can invite, and the overlay has to be on.
		if( !can_invite( ) || !m_friends )
			return false;

		if( !enabled || !dialog || !enabled( m_utils ) )
			return false;

		dialog( m_friends, m_state.m_lobby );
		return true;
	}

	bool MatchLobby::invite( std::uint64_t friend_id ) {
		using invite_fn_t = bool( P2SR_CDECL* )( void* self, std::uint64_t lobby, std::uint64_t invitee );
		const auto send   = steam_export< invite_fn_t >( "SteamAPI_ISteamMatchmaking_InviteUserToLobby" );
		if( !can_invite( ) || !friend_id )
			return false;

		if( !m_matchmaking || !send )
			return false;

		return send( m_matchmaking, m_state.m_lobby, friend_id );
	}

	bool MatchLobby::friend_ids( std::vector< std::uint64_t >& ids ) const {
		ids.clear( );

		// this works without the lobby's own connection too.
		void*               friends = m_friends ? m_friends : steam_interface( friends_interface );
		const friend_list_t list    = friend_list( friends );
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
		using state_fn_t          = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		const auto          state = steam_export< state_fn_t >( "SteamAPI_ISteamFriends_GetFriendPersonaState" );
		const friend_list_t list  = friend_list( m_friends );

		if( !out || !capacity || list.m_count < 0 )
			return 0;

		const auto name   = steam_export< name_fn_t >( name_export );
		const auto played = steam_export< played_fn_t >( "SteamAPI_ISteamFriends_GetFriendGamePlayed" );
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
		using avatar_fn_t  = int( P2SR_CDECL* )( void* self, std::uint64_t id );
		using ask_fn_t     = bool( P2SR_CDECL* )( void* self, std::uint64_t id, bool name_only );
		using size_fn_t    = bool( P2SR_CDECL* )( void* self, int image, std::uint32_t* width, std::uint32_t* height );
		using rgba_fn_t    = bool( P2SR_CDECL* )( void* self, int image, std::uint8_t* buffer, int size );
		const auto ask     = steam_export< ask_fn_t >( "SteamAPI_ISteamFriends_RequestUserInformation" );
		const auto small   = steam_export< avatar_fn_t >( "SteamAPI_ISteamFriends_GetSmallFriendAvatar" );
		const auto size    = steam_export< size_fn_t >( "SteamAPI_ISteamUtils_GetImageSize" );
		const auto rgba    = steam_export< rgba_fn_t >( "SteamAPI_ISteamUtils_GetImageRGBA" );
		void*      friends = m_friends ? m_friends : steam_interface( friends_interface );
		void*      utils   = m_utils ? m_utils : steam_interface( utils_interface );

		// is everything there?
		if( !id || !friends || !utils )
			return avatar_status_t::none;

		if( !ask || !small || !size || !rgba )
			return avatar_status_t::none;

		// Steam knows nothing of a user who isn't a friend until it is asked, for the picture and not only
		// the name. for a friend this does nothing.
		ask( friends, id, false );

		// 0 until Steam has the picture, which it fetches on this call, and -1 while a large one loads.
		const int image = small( friends, id );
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
