#include "bridge/unsaved_marks.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "coop/coop_lobby_screen.h"
#include "coop/invite_card.h"
#include "coop/partner_return.h"
#include "coop_lobby_test_support.h"
#include "events.h"
#include "fake_object.h"
#include "frontend_interface.h"
#include "game_state.h"
#include "key_values.h"
#include "match_lobby.h"
#include "render/avatar_cache.h"
#include "render/ui_images.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a KeyValues symbol table like the game's: one case-insensitive symbol per name, one case-sensitive
		// per spelling. those start above 255, so both of their parts in a node are used.
		struct symbol_table_t {
			std::vector< std::string > m_lower;
			std::vector< std::string > m_exact;

			// the game's key name table, faked.
			static std::int32_t find( void* context, const char* name, bool create, std::int32_t& case_sensitive ) {
				auto&       table = *static_cast< symbol_table_t* >( context );
				std::string lower = name;
				for( char& c : lower )
					c = lowercase( c );

				case_sensitive = sdk::INVALID_KEY_SYMBOL;
				std::int32_t symbol{ sdk::INVALID_KEY_SYMBOL };

				for( std::size_t at = 0; at < table.m_lower.size( ); ++at ) {
					if( table.m_lower[ at ] == lower )
						symbol = static_cast< std::int32_t >( at );
				}

				if( !create )
					return symbol;

				if( symbol == sdk::INVALID_KEY_SYMBOL ) {
					symbol = static_cast< std::int32_t >( table.m_lower.size( ) );
					table.m_lower.push_back( lower );
				}

				for( std::size_t at = 0; at < table.m_exact.size( ); ++at ) {
					if( table.m_exact[ at ] == name )
						case_sensitive = static_cast< std::int32_t >( at + 300 );
				}

				if( case_sensitive == sdk::INVALID_KEY_SYMBOL ) {
					case_sensitive = static_cast< std::int32_t >( table.m_exact.size( ) + 300 );
					table.m_exact.emplace_back( name );
				}

				return symbol;
			}

			// and back from a symbol to its name.
			static const char* name( void* context, std::int32_t case_sensitive ) {
				auto&      table = *static_cast< symbol_table_t* >( context );
				const auto at    = static_cast< std::size_t >( case_sensitive - 300 );

				return case_sensitive >= 300 && at < table.m_exact.size( ) ? table.m_exact[ at ].c_str( ) : nullptr;
			}

			// as the client takes it.
			sdk::key_symbols_t symbols( ) {
				return { &find, &name, this };
			}
		};

		// a command is kept back only when it saves finished coop maps and nothing else.
		bool test_finished_map_commands( ) {
			struct case_t {
				const char* m_name;
				const char* m_values;
				saves_t     m_saves;
			};

			constexpr case_t cases[]{
			    { "write_stats", "MP.complete.mp_coop_start 1", saves_t::finished_maps },
			    { "write_stats", "MP.complete.mp_coop_doors 1 MP.complete.mp_coop_race_2 1", saves_t::finished_maps },
			    { "write_stats", "GAME.steps 5 MP.complete.mp_coop_doors 1", saves_t::both },
			    { "write_stats", "MP.taunt.own.laugh 1", saves_t::other },
			    { "write_stats", "", saves_t::other },
			    { "read_stats", "MP.complete.mp_coop_start 1", saves_t::other },
			    { "write_awards", "ACH.HUG_NAME 1", saves_t::other },
			};

			checks_t check;
			for( const case_t& expected : cases ) {
				symbol_table_t           table;
				sdk::KeyValuesBuilder    builder;
				const sdk::key_symbols_t symbols = table.symbols( );
				const sdk::KeyValues*    command = builder.build( symbols, expected.m_name, expected.m_values );

				check( command && what_saves( symbols, command ) == expected.m_saves );
			}

			check( what_saves( symbol_table_t{ }.symbols( ), nullptr ) == saves_t::other );
			return check.m_passed;
		}

		// KeyValues text becomes the tree KeyValues::FromString would make,
		// every value a string, both symbols in each node; paths find keys
		// without case; bad text builds nothing.
		bool test_key_values_build( ) {
			symbol_table_t           table;
			const sdk::key_symbols_t symbols = table.symbols( );
			sdk::KeyValuesBuilder    builder;

			// build a settings tree from text.
			const sdk::KeyValues* tree =
			    builder.build( symbols, "settings",
			                   "system { network LIVE access private } game { mode coop_challenge map mp_coop_doors } "
			                   "options { action \"create\" }" );
			if( !tree )
				return false;

			// its keys are found by path, without case.
			const sdk::KeyValues* system  = sdk::find_key( symbols, tree, "system" );
			const sdk::KeyValues* network = sdk::find_key( symbols, tree, "SYSTEM/Network" );
			const bool            shape   = system && system->m_iDataType == sdk::KeyValues::TYPE_NONE && network &&
			                   network->m_iDataType == sdk::KeyValues::TYPE_STRING &&
			                   text_is( sdk::key_name( symbols, tree ), "settings" ) &&
			                   text_is( sdk::key_name( symbols, network ), "network" ) &&
			                   sdk::find_key( symbols, system, "access" ) == network->m_pPeer &&
			                   !sdk::find_key( symbols, tree, "system/nothing" ) &&
			                   sdk::find_key( symbols, tree, "" ) == tree && tree->m_pChain == nullptr &&
			                   network->m_wsValue == nullptr;
			const bool values = text_is( sdk::key_text( symbols, tree, "game/map" ), "mp_coop_doors" ) &&
			                    text_is( sdk::key_text( symbols, tree, "options/action" ), "create" ) &&
			                    text_is( sdk::key_text( symbols, tree, "game", "none" ), "none" ) &&
			                    text_is( sdk::key_text( symbols, tree, "game/missing", "fallback" ), "fallback" );

			// the node keeps the case-insensitive symbol in 24 bits and the
			// case-sensitive one split around it.
			std::int32_t       case_sensitive{ };
			const std::int32_t symbol = symbol_table_t::find( &table, "network", false, case_sensitive );
			const bool         bits   = ( network->m_key & sdk::KeyValues::symbol_mask ) == static_cast< std::uint32_t >( symbol ) &&
			                  ( ( network->m_key >> 24 ) |
			                    ( static_cast< std::uint32_t >( network->m_iKeyNameCaseSensitive2 ) << 8 ) ) >= 300;

			// bad input is refused.
			sdk::KeyValuesBuilder bad;
			const bool            refused =
			    !bad.build( symbols, "settings", "system { network LIVE" ) &&
			    !bad.build( symbols, "settings", "system } network" ) && !bad.build( symbols, "settings", "network" ) &&
			    !bad.build( symbols, "settings", "a { b { c { d { e { f { g { h { i 1 } } } } } } } }" ) &&
			    !bad.build( { }, "settings", "a b" ) && bad.build( symbols, "Start", "" ) != nullptr;

			return shape && values && bits && refused;
		}

		// the game's own trees hold numbers as numbers: ints in place, 64-bit
		// IDs behind the string pointer. they read without being changed.
		bool test_key_values_read( ) {
			symbol_table_t           table;
			const sdk::key_symbols_t symbols = table.symbols( );
			sdk::KeyValuesBuilder    builder;

			// every value is text, as built.
			sdk::KeyValues* tree = builder.build( symbols, "data", "count 0 id 0 text 12 big 109775241234567890" );
			if( !tree )
				return false;

			// two become the game's number types, and read without being changed.
			sdk::KeyValues* count = const_cast< sdk::KeyValues* >( sdk::find_key( symbols, tree, "count" ) );
			sdk::KeyValues* id    = const_cast< sdk::KeyValues* >( sdk::find_key( symbols, tree, "id" ) );
			std::uint64_t   value = 0x0186000012345678ull;
			char*           text  = count->m_sValue;
			count->m_iDataType    = sdk::KeyValues::TYPE_INT;
			count->m_iValue       = 2;
			count->m_sValue       = nullptr;
			id->m_iDataType       = sdk::KeyValues::TYPE_UINT64;
			id->m_sValue          = reinterpret_cast< char* >( &value );
			const bool read       = sdk::key_integer( symbols, tree, "count" ) == 2 &&
			                  sdk::key_uint64( symbols, tree, "id" ) == value &&
			                  sdk::key_integer( symbols, tree, "text" ) == 12 &&
			                  sdk::key_uint64( symbols, tree, "big" ) == 109775241234567890ull &&
			                  text_is( sdk::key_text( symbols, tree, "count", "-" ), "-" ) &&
			                  sdk::key_integer( symbols, tree, "missing", 7 ) == 7 && count->m_sValue == nullptr &&
			                  count->m_iDataType == sdk::KeyValues::TYPE_INT;
			count->m_sValue = text;
			id->m_sValue    = nullptr;

			return read;
		}

		// a session's settings and system data, as the game keeps them, read
		// into the lobby's state: the role, the phase, the partner and the
		// chamber. offline and single-player sessions are no lobby.
		bool test_read_session( ) {
			symbol_table_t           table;
			const sdk::key_symbols_t symbols = table.symbols( );
			sdk::KeyValuesBuilder    settings_builder;
			sdk::KeyValuesBuilder    system_builder;
			const sdk::KeyValues*    settings = settings_builder.build(
                symbols, "settings",
                "system { network LIVE access private } game { mode coop_challenge map mp_coop_doors } members { "
			       "numMachines 2 machine0 { player0 { name Host xuid 76561190000000001 } } machine1 { player0 { name Guest } } }" );
			const sdk::KeyValues* system = system_builder.build(
			    symbols, "SysSessionData", "type host state lobby xuidReserve 109775241234567890" );
			lobby_state_t state{ };
			MatchLobby::read_session( symbols, system, settings, state );
			const bool host = state.m_role == lobby_role_t::host && state.m_phase == lobby_phase_t::lobby &&
			                  state.m_lobby == 109775241234567890ull && state.m_machines == 2 && state.m_partner &&
			                  !state.m_partner_ready && text_is( state.m_partner_name, "Guest" ) &&
			                  state.m_partner_id == unknown_partner &&
			                  text_is( state.m_map, "mp_coop_doors" ) && text_is( state.m_mode, "coop_challenge" );

			// the same session seen by the guest, in game.
			system = system_builder.build( symbols, "SysSessionData", "type client state game" );
			MatchLobby::read_session( symbols, system, settings, state );
			const bool guest = state.m_role == lobby_role_t::guest && state.m_phase == lobby_phase_t::game &&
			                   text_is( state.m_partner_name, "Host" ) && state.m_partner_id == 76561190000000001ull &&
			                   state.m_lobby == 0;

			// the challenge mode menu's offline session, and a lone host.
			settings = settings_builder.build( symbols, "settings",
			                                   "system { network offline } game { mode sp map sp_a1_intro2 }" );
			MatchLobby::read_session( symbols, system, settings, state );
			const bool offline = state.m_role == lobby_role_t::none && state.m_phase == lobby_phase_t::none &&
			                     !state.m_map[ 0 ];
			settings = settings_builder.build(
			    symbols, "settings",
			    "system { network LIVE } game { mode coop map mp_coop_lobby_3 } members { numMachines 1 }" );
			system = system_builder.build( symbols, "SysSessionData", "type host state lobby" );
			MatchLobby::read_session( symbols, system, settings, state );
			const bool alone = state.m_role == lobby_role_t::host && !state.m_partner && !state.m_partner_name[ 0 ] &&
			                   state.m_partner_id == no_partner;
			MatchLobby::read_session( symbols, nullptr, nullptr, state );

			return host && guest && offline && alone && state.m_role == lobby_role_t::none;
		}

		// what host( ) hands the game, read back as the game keeps it: a campaign run hosts coop on the
		// calibration course, a chamber coop_challenge, and an update changes both map and mode.
		bool test_session_text( ) {
			symbol_table_t           table;
			const sdk::key_symbols_t symbols = table.symbols( );
			sdk::KeyValuesBuilder    settings_builder;
			sdk::KeyValuesBuilder    system_builder;
			const sdk::KeyValues*    system = system_builder.build( symbols, "SysSessionData", "type host state lobby" );
			char                     text[ 192 ];
			lobby_state_t            state{ };

			// the settings of a campaign session.
			const bool campaign_text = MatchLobby::session_text( "mp_coop_start", lobby_mode_t::campaign, false, text,
			                                                     sizeof( text ) ) &&
			                           text_is( text, "system { network LIVE access private } game { mode coop map "
			                                          "mp_coop_start } options { action create }" );
			MatchLobby::read_session( symbols, system, settings_builder.build( symbols, "settings", text ), state );
			const bool campaign = campaign_text && state.m_role == lobby_role_t::host &&
			                      text_is( state.m_mode, "coop" ) && text_is( state.m_map, "mp_coop_start" ) &&
			                      campaign_session( state );

			// and of a chamber's.
			const bool chamber_text = MatchLobby::session_text( "mp_coop_doors", lobby_mode_t::challenge, false, text,
			                                                    sizeof( text ) );
			MatchLobby::read_session( symbols, system, settings_builder.build( symbols, "settings", text ), state );
			const bool chamber = chamber_text && text_is( state.m_mode, "coop_challenge" ) &&
			                     text_is( state.m_map, "mp_coop_doors" ) && !campaign_session( state );

			// the hosted chamber's session becomes the campaign run: one update
			// with the new map and mode.
			const bool update_text = MatchLobby::session_text( "mp_coop_start", lobby_mode_t::campaign, true, text,
			                                                   sizeof( text ) ) &&
			                         text_is( text, "update { game { mode coop map mp_coop_start } }" );
			const sdk::KeyValues* update  = settings_builder.build( symbols, "settings", text );
			const bool            changed = update_text &&
			                     text_is( sdk::key_text( symbols, update, "update/game/mode" ), "coop" ) &&
			                     text_is( sdk::key_text( symbols, update, "update/game/map" ), "mp_coop_start" );
			const bool back = MatchLobby::session_text( "mp_coop_doors", lobby_mode_t::challenge, true, text,
			                                            sizeof( text ) ) &&
			                  text_is( text, "update { game { mode coop_challenge map mp_coop_doors } }" );

			// a map that isn't one plain word, or no room, builds nothing.
			const bool refused =
			    !MatchLobby::session_text( "mp_coop_start }", lobby_mode_t::campaign, false, text, sizeof( text ) ) &&
			    !MatchLobby::session_text( nullptr, lobby_mode_t::campaign, false, text, sizeof( text ) ) &&
			    !MatchLobby::session_text( "mp_coop_start", lobby_mode_t::campaign, false, text, 16 );

			return campaign && chamber && changed && back && refused;
		}

		// the session's cheat mark: game/sv_cheats in the settings, whatever its value, is what the server's
		// level end looks for. the update that clears it names that one value under delete.
		bool test_cheat_mark( ) {
			symbol_table_t           table;
			const sdk::key_symbols_t symbols = table.symbols( );
			sdk::KeyValuesBuilder    settings_builder;
			sdk::KeyValuesBuilder    update_builder;
			const sdk::KeyValues*    marked = settings_builder.build(
                symbols, "settings",
                "system { network LIVE } game { mode coop_challenge map mp_coop_doors sv_cheats 1 }" );
			const bool            found   = MatchLobby::cheat_marked( symbols, marked );
			const sdk::KeyValues* zero    = settings_builder.build( symbols, "settings",
			                                                        "game { mode coop_challenge sv_cheats 0 }" );
			const bool            found_0 = MatchLobby::cheat_marked( symbols, zero );
			const sdk::KeyValues* clean   = settings_builder.build(
                symbols, "settings", "system { network LIVE } game { mode coop_challenge map mp_coop_doors }" );
			const bool unmarked = !MatchLobby::cheat_marked( symbols, clean ) &&
			                      !MatchLobby::cheat_marked( symbols, nullptr );

			// the update deletes just that value.
			const sdk::KeyValues* update = update_builder.build( symbols, "settings", MatchLobby::cheat_mark_delete );
			const sdk::KeyValues* game   = update ? sdk::find_key( symbols, update, "delete/game" ) : nullptr;
			const sdk::KeyValues* named  = game ? sdk::find_key( symbols, game, "sv_cheats" ) : nullptr;

			const bool shape = named && named->m_iDataType == sdk::KeyValues::TYPE_STRING && !named->m_pPeer &&
			                   !game->m_pPeer && !sdk::find_key( symbols, update, "update" );

			return found && found_0 && unmarked && shape;
		}

		// one invite against a relationship.
		const char* refusal( std::uint64_t from, std::uint64_t lobby, std::uint64_t game, int relationship ) {
			return MatchLobby::invite_refusal( { from, lobby, game }, relationship );
		}

		// Steam hands the game every lobby invite: only a friend's
		// Portal 2 invite to a lobby is listed.
		bool test_invite_filter( ) {
			// who and what an invite may name.
			constexpr std::uint64_t user{ sdk::player_steam_id( 1 ) };
			constexpr std::uint64_t lobby{ 0x0186000000000001ull };  // a lobby's (account type chat)
			constexpr int           friends{ sdk::k_EFriendRelationshipFriend };
			constexpr int           none{ 0 };  // k_EFriendRelationshipNone
			constexpr int           unknown{ -1 };

			// a good one, then each bad part.
			const bool valid      = refusal( user, lobby, sdk::portal2_app, friends ) == nullptr;
			const bool other_game = refusal( user, lobby, 730, friends ) != nullptr &&
			                        refusal( user, lobby, 0, friends ) != nullptr;
			const bool stranger = refusal( user, lobby, sdk::portal2_app, none ) != nullptr &&
			                      refusal( user, lobby, sdk::portal2_app, unknown ) != nullptr;
			const bool not_lobby = refusal( user, user, sdk::portal2_app, friends ) != nullptr &&
			                       refusal( user, 0, sdk::portal2_app, friends ) != nullptr;
			const bool both = refusal( user, lobby, 730, none ) != nullptr;

			return valid && other_game && stranger && not_lobby && both;
		}

		// without the game's matchmaking module (never loaded in a test) the
		// lobby waits, does nothing and leaves the game's auto start alone.
		bool test_match_lobby_waits( ) {
			Events                events;
			MatchLobby            lobby;
			std::string           commands;
			MatchLobby::sources_t sources{ };
			sources.m_events  = &events;
			sources.m_context = &commands;
			sources.m_command = log_command;

			// missing callbacks are refused.
			const bool   refused   = !lobby.install( MatchLobby::sources_t{ } );
			const bool   installed = lobby.install( sources ) && events.listener_count( event_t::frame ) == 1;
			game_state_t state{ };

			// without the game it keeps looking.
			for( std::uint32_t frame = 0; frame <= frontend::find_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );

			// and does nothing, not even a command.
			lobby_friend_t friends[ 4 ]{ };
			lobby_invite_t invites[ 4 ]{ };
			const bool     idle = !lobby.connected( ) && !lobby.steam( ) &&
			                  !lobby.host( "mp_coop_doors", lobby_mode_t::challenge ) && !lobby.start( ) &&
			                  !lobby.join( 1 ) && !lobby.leave( ) && !lobby.invite_overlay( ) && !lobby.invite( 1 ) &&
			                  lobby.friends( friends, 4 ) == 0 && lobby.invites( invites, 4 ) == 0 &&
			                  !lobby.cheat_marked( ) && !lobby.clear_cheat_mark( ) &&
			                  lobby.state( ).m_role == lobby_role_t::none && commands.empty( );

			// remove stops listening.
			lobby.remove( );
			return refused && installed && idle && events.listener_count( event_t::frame ) == 0;
		}

		// a lobby from nothing to the start, seen by the host and then the guest.
		bool view_lobby_to_start( ) {
			lobby_state_t            state{ };
			coop_lobby::lobby_view_t view{ };
			coop_lobby::build_view( state, false, view );
			if( !( !view.m_in_session && view.m_can_pick && !view.m_can_start && !view.m_can_invite &&
			       text_is( view.m_status, "Pick a chamber and create the lobby, or accept a friend's invite" ) ) )
				return false;

			// a host alone in a lobby.
			state.m_role  = lobby_role_t::host;
			state.m_phase = lobby_phase_t::lobby;
			copy_text( state.m_map, "mp_coop_doors" );
			coop_lobby::build_view( state, false, view );
			if( !( view.m_in_session && view.m_you_ready && !view.m_has_partner && !view.m_can_invite &&
			       text_is( view.m_map, "Doors" ) &&
			       text_is( view.m_status, "Invite a friend: the chamber starts once they're in and ready" ) ) )
				return false;

			// the partner joins.
			state.m_lobby   = 42;
			state.m_partner = true;
			copy_text( state.m_partner_name, "Wheatley" );
			coop_lobby::build_view( state, false, view );
			if( !( view.m_can_invite && view.m_has_partner && !view.m_partner_ready && !view.m_can_start &&
			       text_is( view.m_partner, "Wheatley" ) &&
			       text_is( view.m_status, "Wheatley joined: getting ready" ) ) )
				return false;

			// and readies up.
			state.m_partner_ready = true;
			coop_lobby::build_view( state, false, view );
			if( !( view.m_partner_ready && view.m_can_start &&
			       text_is( view.m_status, "Both ready: start when you are" ) ) )
				return false;

			// the guest's view.
			state.m_role = lobby_role_t::guest;
			coop_lobby::build_view( state, false, view );
			if( !( !view.m_can_pick && !view.m_can_start && !view.m_can_invite &&
			       text_is( view.m_status, "Waiting for Wheatley to start" ) ) )
				return false;

			// in the game.
			state.m_phase = lobby_phase_t::game;
			coop_lobby::build_view( state, false, view );
			if( !( text_is( view.m_status, "Starting the chamber" ) ) )
				return false;

			return true;
		}

		// joining, and failing to.
		bool view_joining( ) {
			lobby_state_t            state{ };
			coop_lobby::lobby_view_t view{ };

			// joining.

			state.m_phase = lobby_phase_t::joining;
			coop_lobby::build_view( state, false, view );
			if( !( !view.m_can_pick && text_is( view.m_status, "Joining your friend's lobby" ) ) )
				return false;

			// failed, with why.
			state.m_phase = lobby_phase_t::failed;
			copy_text( state.m_error, "Couldn't join the session: it may be full or gone" );
			coop_lobby::build_view( state, false, view );
			if( !( view.m_can_pick && text_is( view.m_status, "Couldn't join the session: it may be full or gone" ) ) )
				return false;

			return true;
		}

		// a campaign run.
		bool view_campaign_run( ) {
			lobby_state_t            state{ };
			coop_lobby::lobby_view_t view{ };

			// a campaign run: no chamber to pick, and the run is what starts.

			coop_lobby::build_view( state, true, view );
			if( !( view.m_campaign && !view.m_can_pick &&
			       text_is( view.m_status, "Create the lobby for the run, then invite a friend" ) ) )
				return false;

			state.m_role  = lobby_role_t::host;
			state.m_phase = lobby_phase_t::lobby;
			coop_lobby::build_view( state, true, view );
			if( !( view.m_campaign && !view.m_can_pick &&
			       text_is( view.m_status, "Invite a friend: the run starts once they're in and ready" ) ) )
				return false;

			state.m_phase = lobby_phase_t::game;
			coop_lobby::build_view( state, true, view );
			if( !( text_is( view.m_status, "Starting the run" ) ) )
				return false;

			// a guest follows the session's mode, whatever its screen thinks.
			state.m_role    = lobby_role_t::guest;
			state.m_phase   = lobby_phase_t::lobby;
			state.m_partner = true;
			copy_text( state.m_partner_name, "Wheatley" );
			copy_text( state.m_mode, "coop" );
			coop_lobby::build_view( state, false, view );
			if( !( view.m_campaign && text_is( view.m_status, "Waiting for Wheatley to start the run" ) ) )
				return false;

			copy_text( state.m_mode, "coop_challenge" );
			coop_lobby::build_view( state, true, view );

			return !view.m_campaign && text_is( view.m_status, "Waiting for Wheatley to start" );
		}

		// the status line and the buttons for each moment of a lobby.
		bool test_view( ) {
			return view_lobby_to_start( ) && view_joining( ) && view_campaign_run( );
		}

		// starred friends first (in Portal 2, then by name), the
		// rest in Steam's order.
		bool test_friend_order( ) {
			const lobby_friend_t friends[]{ { 1, "zed", false },
			                                { 2, "bob", false },
			                                { 3, "Amy", false },
			                                { 4, "cat", true },
			                                { 5, "dan", false } };
			const bool           starred[]{ true, false, true, true, false };
			std::int32_t         places[ 5 ]{ };
			coop_lobby::order_friends( friends, starred, 5, places );

			// cat (starred, in game), Amy, zed, then bob and dan as Steam has them.
			const bool sorted = places[ 3 ] == 0 && places[ 2 ] == 1 && places[ 0 ] == 2 && places[ 1 ] == 3 &&
			                    places[ 4 ] == 4;
			const bool none[]{ false, false, false, false, false };
			coop_lobby::order_friends( friends, none, 5, places );
			const bool steam = places[ 0 ] == 0 && places[ 1 ] == 1 && places[ 2 ] == 2 && places[ 3 ] == 3 &&
			                   places[ 4 ] == 4;

			return sorted && steam;
		}

		// F gives the friends list the keys; S stars the focused friend,
		// who moves to the top with the focus; the star outlives the screen.
		bool test_screen_stars( ) {
			Ui                          ui;
			Events                      events;
			Config                      config;
			game_state_t                game{ };
			lobby_log_t                 log;
			coop_lobby::CoopLobbyScreen screen;

			// the screen with a config for starred friends.
			screen.switch_to( true );
			if( !screen.install( { &ui, &events, &game, log.actions( ), &config } ) ||
			    !screen.open( "mp_coop_fling_1" ) )
				return false;

			// nothing starred yet; F, Down, S then star the second friend.
			const auto* rows  = screen.friends( );
			const bool  plain = rows[ 0 ].m_place == 0 && rows[ 1 ].m_place == 1 && !rows[ 1 ].m_starred &&
			                   screen.friend_focus( ) < 0;
			screen.key( ui_key::f );
			screen.key( ui_key::down );
			screen.key( ui_key::s );
			const bool starred = rows[ 1 ].m_starred && rows[ 1 ].m_place == 0 && rows[ 0 ].m_place == 1 &&
			                     screen.friend_focus( ) == 0;
			screen.key( ui_key::enter );
			const bool  invited = log.m_log.find( "invite:8 " ) != std::string::npos;
			const char* kept    = config.text( config.find( coop_lobby::CoopLobbyScreen::starred_setting ) );
			const bool  saved   = kept && std::strcmp( kept, "8" ) == 0;
			screen.key( ui_key::escape );
			const bool back = screen.friend_focus( ) < 0 && screen.showing( );

			// a new screen reads the star back; unstarring puts Steam's order back.
			screen.remove( );
			coop_lobby::CoopLobbyScreen again;
			again.switch_to( true );
			const bool restored = again.install( { &ui, &events, &game, log.actions( ), &config } ) &&
			                      again.open( "mp_coop_fling_1" ) && again.friends( )[ 1 ].m_starred &&
			                      again.friends( )[ 1 ].m_place == 0;
			again.toggle_star( 1 );
			const bool unstarred =
			    !again.friends( )[ 1 ].m_starred && again.friends( )[ 1 ].m_place == 1 &&
			    std::strcmp( config.text( config.find( coop_lobby::CoopLobbyScreen::starred_setting ) ), "" ) == 0;
			again.remove( );

			return plain && starred && invited && saved && back && restored && unstarred;
		}

		// opening hosts the chamber, and the keys move the pick.
		bool screen_opens_and_picks( screen_rig_t& rig, std::size_t images ) {
			Ui&                          ui     = rig.m_ui;
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// opening hosts the chamber and selects it.

			const bool opened = screen.open( "mp_coop_fling_1" ) && screen.showing( ) &&
			                    ui.showing( coop_lobby::CoopLobbyScreen::screen_id ) &&
			                    log.m_log == "host:mp_coop_fling_1 " && screen.course( ) == 1 &&
			                    screen.selected( ) >= 0 &&
			                    std::strcmp( cm_maps[ screen.selected( ) ].m_file, "mp_coop_fling_1" ) == 0 &&
			                    screen.friend_count( ) == 2 && screen.invite_count( ) == 1 &&
			                    events.listener_count( event_t::frame ) == 1;

			// the first frame asks Steam: the rows show Atlas's picture and P-body's placeholder.
			events.dispatch( frame_event_t{ 0, 0.0f, &game } );
			const bool pictures = std::strncmp( screen.friend_avatar( 0 ), "?p2sr/image/", 12 ) == 0 &&
			                      screen.friend_avatar( 1 )[ 0 ] == '\0' && ui_image_count( ) == images + 1;

			// a single player map is no coop chamber.
			const bool single = !screen.open( "sp_a1_intro2" ) && log.m_log == "host:mp_coop_fling_1 ";

			// Down picks the course's next chamber; Right a course, no pick.
			screen.key( ui_key::down );
			const bool next = log.m_log.find( "host:mp_coop_catapult_1 " ) != std::string::npos;
			screen.key( ui_key::right );
			const bool course = screen.course( ) == 2 && screen.chamber_count( ) > 0;

			return opened && pictures && single && next && course;
		}

		// starting waits for a ready partner; invites go out and are taken.
		bool screen_starts_and_invites( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// no partner: Enter doesn't start; a ready partner: it does.
			const std::size_t asked = log.m_log.size( );
			screen.key( ui_key::enter );
			const bool waited           = log.m_log.size( ) == asked;
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			screen.changed( );
			screen.key( ui_key::enter );
			const bool started = log.m_log.find( "start " ) == asked;

			// invites: a friend from the list, the overlay, a friend's invite.
			const bool invited = screen.invite( 0 ) && log.m_log.find( "invite:7 " ) != std::string::npos &&
			                     !screen.invite( 5 );
			screen.key( ui_key::i );
			const bool overlay  = log.m_log.find( "overlay " ) != std::string::npos;
			const bool accepted = screen.accept( 0 ) && log.m_log.find( "join:77 " ) != std::string::npos &&
			                      !screen.accept( 1 );

			// Tab asks for practice; the event moves the switch.
			screen.key( ui_key::tab );
			const bool mode = log.m_log.find( "practice " ) != std::string::npos;

			return waited && started && invited && overlay && accepted && mode;
		}

		// a map or Escape closes it, and it stays shut when it can't work.
		bool screen_closes( screen_rig_t& rig, std::size_t images ) {
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a map loading closes it; Escape leaves and closes.
			copy_text( game.m_map, "mp_coop_catapult_1" );
			events.dispatch( frame_event_t{ 1, 0.0f, &game } );
			const bool loaded = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;
			game.m_map[ 0 ]   = '\0';
			screen.open( );
			screen.key( ui_key::escape );
			const bool left = !screen.showing( ) && log.m_log.find( "leave " ) != std::string::npos &&
			                  screen.friend_avatar( 0 )[ 0 ] == '\0' && ui_image_count( ) == images;

			// off, or not connected to the game: it doesn't open.
			screen.switch_to( false );
			const bool off = !screen.open( "mp_coop_doors" );
			screen.switch_to( true );
			log.m_connected        = false;
			const bool unconnected = !screen.open( "mp_coop_doors" );

			screen.remove( );

			screen.remove( );
			return loaded && left && off && unconnected;
		}

		// opening on a coop chamber hosts it and selects its course; the
		// host's picks move the session; Start waits for a ready partner;
		// the friends list invites, an invite accepts, Escape leaves.
		bool test_screen_host( ) {
			screen_rig_t rig;

			// install it.
			if( !rig.install( ) )
				return false;

			// the pictures kept before it opens.
			const std::size_t images = ui_image_count( );

			return screen_opens_and_picks( rig, images ) && screen_starts_and_invites( rig ) &&
			       screen_closes( rig, images );
		}

		// a chamber picked without a session is only selected; in one, the session moves to it.
		bool test_screen_pick( ) {
			Ui                          ui;
			Events                      events;
			game_state_t                game{ };
			lobby_log_t                 log;
			coop_lobby::CoopLobbyScreen screen;

			screen.switch_to( true );
			if( !screen.install( { &ui, &events, &game, log.actions( ), nullptr } ) || !screen.open( ) )
				return false;

			const std::int32_t doors    = coop_lobby::coop_map_index( "mp_coop_doors" );
			const std::int32_t catapult = coop_lobby::coop_map_index( "mp_coop_catapult_1" );
			const bool         alone    = !screen.view( ).m_in_session && screen.pick( catapult ) &&
			                   screen.selected( ) == catapult && log.m_log.empty( );

			const bool hosting = screen.primary( ) && screen.view( ).m_in_session;
			log.m_log.clear( );
			const bool moved = screen.pick( doors ) && screen.selected( ) == doors &&
			                   log.m_log == "host:mp_coop_doors ";
			screen.remove( );

			return alone && hosting && moved;
		}

		// a guest follows the host's chamber and can't pick or start; a
		// friend's session joined from the Steam overlay opens it at the menu.
		bool test_screen_guest( ) {
			Ui                          ui;
			Events                      events;
			game_state_t                game{ };
			lobby_log_t                 log;
			coop_lobby::CoopLobbyScreen screen;

			// a screen for the guest.
			screen.switch_to( true );
			if( !screen.install( { &ui, &events, &game, log.actions( ), nullptr } ) )
				return false;

			// in a lobby as guest.
			log.m_state.m_role          = lobby_role_t::guest;
			log.m_state.m_phase         = lobby_phase_t::lobby;
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_map, "mp_coop_doors" );
			screen.changed( );
			const bool opened = screen.showing( ) &&
			                    std::strcmp( cm_maps[ screen.selected( ) ].m_file, "mp_coop_doors" ) == 0 &&
			                    screen.view( ).m_partner_ready;

			// a guest can't pick or start.
			const bool refused = !screen.pick( screen.selected( ) ) && !screen.primary( ) &&
			                     !screen.select_course( 2 ) && !screen.invite( 0 ) && log.m_log.empty( );

			// the host picks the mode: Tab asks for none.
			screen.key( ui_key::tab );
			const bool mode_locked = !screen.switch_mode( ) && log.m_log.empty( );

			// the host moves the session to another chamber.
			copy_text( log.m_state.m_map, "mp_coop_paint_come_along" );
			screen.changed( );
			const bool follows = std::strcmp( cm_maps[ screen.selected( ) ].m_file, "mp_coop_paint_come_along" ) == 0 &&
			                     screen.course( ) == 4;

			// a guest session in a level doesn't open it.
			screen.close( );
			log.m_state = { };
			screen.changed( );
			copy_text( game.m_map, "mp_coop_doors" );
			log.m_state.m_role = lobby_role_t::guest;
			screen.changed( );
			const bool in_level = !screen.showing( );

			screen.remove( );
			return opened && refused && mode_locked && follows && in_level;
		}

		// a campaign run: the lobby opens on a course's first map, hosts the campaign and shows the run, not
		// the chambers. it refuses a single player map, and Start starts the run for both.
		bool test_screen_campaign( ) {
			Ui                          ui;
			Events                      events;
			game_state_t                game{ };
			lobby_log_t                 log;
			coop_lobby::CoopLobbyScreen screen;

			// the screen, without a config.
			screen.switch_to( true );
			if( !screen.install( { &ui, &events, &game, log.actions( ), nullptr } ) )
				return false;

			// open it on the first course.
			const bool opened = screen.open( "mp_coop_start", "Cooperative: All Main Courses" ) && screen.showing( ) &&
			                    log.m_log == "host:mp_coop_start:campaign " && screen.view( ).m_campaign &&
			                    !screen.view( ).m_can_pick &&
			                    text_is( screen.campaign_label( ), "Campaign run: Cooperative: All Main Courses" ) &&
			                    text_is( screen.view( ).m_status,
			                             "Invite a friend: the run starts once they're in and ready" );

			// the chambers stay out of it: no pick, no course, no key moves the session.
			screen.key( ui_key::down );
			const bool kept = !screen.pick( static_cast< std::int32_t >( find_cm_map( "mp_coop_doors" ) - cm_maps ) ) &&
			                  !screen.select_course( 1 ) && log.m_log == "host:mp_coop_start:campaign ";

			// a single player map is refused, whatever the category.
			const bool single = !screen.open( "sp_a1_intro1", "Single Player: No SLA" ) &&
			                    log.m_log == "host:mp_coop_start:campaign ";

			// a ready partner: Start starts the run.
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			screen.changed( );
			const bool started = !screen.primary( ) && screen.start_anyway( ) &&
			                     log.m_log == "host:mp_coop_start:campaign start ";
			screen.leave( );

			// Chapter select's course 2 opens on its first map, a chamber,
			// still as a run; a hub has no challenge mode, so it is a run too.
			log.m_log         = "";
			const bool course = screen.open( "mp_coop_fling_3", "Cooperative: All Courses" ) &&
			                    log.m_log == "host:mp_coop_fling_3:campaign " &&
			                    text_is( screen.campaign_label( ), "Campaign run: Cooperative: All Courses" );
			screen.leave( );
			log.m_log      = "";
			const bool hub = screen.open( "mp_coop_lobby_3" ) && log.m_log == "host:mp_coop_lobby_3:campaign " &&
			                 text_is( screen.campaign_label( ), "Campaign run: Hub" );
			screen.leave( );

			// the same chamber without a category is challenge mode, as the browser asks.
			log.m_log          = "";
			const bool chamber = screen.open( "mp_coop_fling_3" ) && log.m_log == "host:mp_coop_fling_3 " &&
			                     !screen.view( ).m_campaign && screen.view( ).m_can_pick;
			screen.leave( );

			screen.remove( );
			return opened && kept && single && started && course && hub && chamber;
		}

		// what the browser launched, and whether there is a lobby.
		struct cm_log_t {
			std::string m_log;
			bool        m_lobby{ true };
		};

		// playing and practising are logged.
		bool log_play( void* context, const char* map ) {
			static_cast< cm_log_t* >( context )->m_log += std::string( "play:" ) + map + " ";
			return true;
		}

		bool log_practice( void* context, const char* map ) {
			static_cast< cm_log_t* >( context )->m_log += std::string( "practice:" ) + map + " ";
			return true;
		}

		bool log_lobby( void* context, const char* map ) {
			auto& log = *static_cast< cm_log_t* >( context );
			log.m_log += std::string( "lobby:" ) + map + " ";

			return log.m_lobby;
		}

		// Play on a coop chamber without a partner opens the lobby on it and
		// never starts the map; without the lobby the browser only says so.
		// Practice needs no partner.
		bool test_cm_opens_lobby( ) {
			cm_log_t log;

			// the browser lists a course's chambers from the store, empty here.
			TempFolder folder{ "coop_lobby" };
			Store      store;

			// a store for the chamber times.
			if( !store.open( folder.path( ) ) )
				return false;

			// the CM screen with coop maps.
			Ui               ui;
			Events           events;
			cm::CmScreen     screen;
			cm::cm_actions_t actions{ };
			actions.m_context = &log;
			actions.m_play    = log_play;

			actions.m_practice = log_practice;

			actions.m_coop_lobby = log_lobby;

			// install it.
			cm::CmScreen::sources_t sources{ };
			sources.m_store   = &store;
			sources.m_actions = actions;
			screen.use( { &events, nullptr, &store, &ui } );

			if( !screen.install( sources ) )
				return false;

			// playing a coop map asks for a partner.
			const bool played = screen.play_map( "mp_coop_doors" ) && screen.needs_partner( ) &&
			                    log.m_log == "lobby:mp_coop_doors ";
			const bool practiced = screen.practice( ) && log.m_log == "lobby:mp_coop_doors practice:mp_coop_doors ";
			log.m_lobby          = false;
			const bool refused   = !screen.play( ) && log.m_log.find( "play:" ) == std::string::npos;
			const bool single    = screen.play_map( "sp_a1_intro2" ) &&
			                    log.m_log.find( "play:sp_a1_intro2 " ) != std::string::npos;

			screen.remove( );
			store.close( );

			return played && practiced && refused && single;
		}

		// a pretend Steam behind the avatar cache, and a pretend image store.
		struct avatar_log_t {
			std::int32_t               m_asks[ 4 ]{ };    // per friend id 1..3
			std::int32_t               m_ready_after{ };  // friend 2's picture arrives on this ask
			std::vector< std::string > m_images;          // the names kept now
			std::int32_t               m_removed{ };

			// the log behind a callback's context.
			static avatar_log_t& of( void* context ) {
				return *static_cast< avatar_log_t* >( context );
			}

			// friend 1 has a picture at once, 2 after a few asks, 3 never.
			static avatar_status_t load( void* context, std::uint64_t id, avatar_t& out ) {
				avatar_log_t& log = of( context );

				if( id < 1 || id > 3 )
					return avatar_status_t::none;

				const std::int32_t ask = ++log.m_asks[ id ];
				if( id == 3 || ( id == 2 && ask < log.m_ready_after ) )
					return id == 3 ? avatar_status_t::none : avatar_status_t::pending;

				out.m_width  = 2;
				out.m_height = 2;

				return avatar_status_t::ready;
			}

			static bool add_image( void* context, const char* name, std::int32_t width, std::int32_t,
			                       const std::uint8_t* ) {
				of( context ).m_images.emplace_back( name );
				return width == 2;
			}

			static void remove_image( void* context, const char* name ) {
				avatar_log_t& log = of( context );
				for( auto at = log.m_images.begin( ); at != log.m_images.end( ); ++at ) {
					if( *at == name ) {
						log.m_images.erase( at );
						++log.m_removed;

						return;
					}
				}
			}

			// an image store that keeps the names.
			AvatarCache::images_t images( ) {
				AvatarCache::images_t out{ };
				out.m_context = this;
				out.m_add     = add_image;

				out.m_remove = remove_image;

				return out;
			}
		};

		// each friend is asked once, a pending picture again only when due.
		bool avatars_asked_when_due( avatar_log_t& log, AvatarCache& cache ) {
			const std::uint64_t friends[]{ 1, 2, 3 };

			// the first frame asks for all three: one ready, one pending, one with none.
			cache.request( friends, 3 );
			const bool first = log.m_asks[ 1 ] == 0 && cache.tick( 0.0f ) && log.m_asks[ 1 ] == 1 &&
			                   log.m_asks[ 2 ] == 1 && log.m_asks[ 3 ] == 1 && cache.ready( ) == 1 &&
			                   cache.pending( ) == 1 && log.m_images.size( ) == 1 &&
			                   std::strncmp( cache.source( 1 ), "?p2sr/image/", 12 ) == 0 &&
			                   cache.source( 2 )[ 0 ] == '\0' && cache.source( 3 )[ 0 ] == '\0';

			// the list built again (Refresh): nobody is asked again.
			cache.request( friends, 3 );
			const bool again = !cache.tick( 0.0f ) && log.m_asks[ 1 ] == 1 && log.m_asks[ 2 ] == 1 &&
			                   log.m_asks[ 3 ] == 1 && log.m_images.size( ) == 1;

			// frames: P-body's picture is asked for when due only.
			bool waited = true;

			// not before the retry time.
			for( int frame = 0; frame < 20; ++frame )
				waited = !cache.tick( AvatarCache::first_retry_seconds / 25.0f ) && waited;

			waited             = waited && log.m_asks[ 2 ] == 1;
			const bool retried = !cache.tick( AvatarCache::first_retry_seconds ) && log.m_asks[ 2 ] == 2 &&
			                     cache.tick( AvatarCache::retry_delay( 2 ) ) && log.m_asks[ 2 ] == 3 &&
			                     cache.pending( ) == 0 && cache.ready( ) == 2 && log.m_images.size( ) == 2 &&
			                     std::strncmp( cache.source( 2 ), "?p2sr/image/", 12 ) == 0 &&
			                     std::strcmp( cache.source( 1 ), cache.source( 2 ) ) != 0;
			const bool quiet = !cache.tick( AvatarCache::longest_retry_seconds ) && log.m_asks[ 1 ] == 1 &&
			                   log.m_asks[ 2 ] == 3 && log.m_asks[ 3 ] == 1;

			return first && again && waited && retried && quiet;
		}

		// a friend who left keeps the picture until the lobby closes.
		bool avatars_kept_and_released( avatar_log_t& log, AvatarCache& cache ) {
			const std::uint64_t rest[]{ 2, 3 };

			// Atlas leaves the list: his picture stays while there is room.
			cache.request( rest, 2 );
			const bool left = !cache.tick( 0.0f ) && log.m_images.size( ) == 2 && log.m_removed == 0 &&
			                  cache.source( 1 )[ 0 ] == '?' && cache.ready( ) == 2;

			// the lobby closes: every image goes.
			cache.release( );
			const bool released = log.m_images.empty( ) && log.m_removed == 2 && cache.ready( ) == 0 &&
			                      cache.source( 2 )[ 0 ] == '\0';

			return left && released;
		}

		// a picture that never comes, or no Steam, leaves the placeholder.
		bool avatars_give_up( avatar_log_t& log, AvatarCache& cache ) {
			const std::uint64_t friends[]{ 1, 2, 3 };
			const std::uint64_t rest[]{ 2, 3 };

			// a picture that never arrives stops being asked for.
			log               = { };
			log.m_ready_after = 1000;
			cache.request( rest, 1 );
			const bool asked = !cache.tick( 0.0f ) && log.m_asks[ 2 ] == 1;

			// until none is pending.
			std::int32_t ticks = 0;
			for( ; ticks < 100 && cache.pending( ) > 0; ++ticks )
				cache.tick( AvatarCache::longest_retry_seconds );

			const bool gave_up = cache.pending( ) == 0 && log.m_asks[ 2 ] == AvatarCache::max_tries &&
			                     cache.source( 2 )[ 0 ] == '\0';

			// no Steam: placeholders, nothing kept.
			AvatarCache plain;
			plain.set_images( log.images( ) );
			plain.request( friends, 3 );
			const bool none = !plain.tick( 0.0f ) && plain.pending( ) == 0 && plain.ready( ) == 0 &&
			                  log.m_images.empty( );

			return asked && gave_up && none;
		}

		// Steam is asked once per friend; a pending picture is asked for again when due, and one that never
		// comes is given up on. closing the lobby frees every image.
		bool test_avatar_cache( ) {
			avatar_log_t log;
			log.m_ready_after = 3;

			AvatarCache cache;
			cache.set_source( &avatar_log_t::load, &log );
			cache.set_images( log.images( ) );

			return avatars_asked_when_due( log, cache ) && avatars_kept_and_released( log, cache ) &&
			       avatars_give_up( log, cache );
		}

		// a stranger's picture: Steam has nothing until asked, then takes 12 seconds (past the old limit).
		// the cache keeps asking, sparingly, and shows it when it comes.
		struct stranger_t {
			float        m_now{ };
			float        m_asked_at{ -1.0f };
			std::int32_t m_asks{ };

			// pending until 12 s after the first ask.
			static avatar_status_t load( void* context, std::uint64_t, avatar_t& out ) {
				auto& fake = *static_cast< stranger_t* >( context );
				++fake.m_asks;

				if( fake.m_asked_at < 0.0f ) {
					fake.m_asked_at = fake.m_now;
					return avatar_status_t::pending;
				}

				if( fake.m_now - fake.m_asked_at < 12.0f )
					return avatar_status_t::pending;

				out.m_width  = 2;
				out.m_height = 2;

				return avatar_status_t::ready;
			}
		};

		bool test_avatar_stranger( ) {
			stranger_t   fake;
			avatar_log_t log;
			AvatarCache  cache;
			cache.set_source( &stranger_t::load, &fake );
			cache.set_images( log.images( ) );
			const std::uint64_t stranger[]{ 9 };
			cache.request( stranger, 1 );
			bool arrived = false;

			// frames of a sixtieth of a second: nothing is asked between the due times.
			for( int frame = 0; frame < 60 * 30 && !arrived; ++frame ) {
				fake.m_now += 1.0f / 60.0f;
				arrived = cache.tick( 1.0f / 60.0f );
			}

			// 12 s of waiting costs a handful of asks, not one per frame.
			return arrived && fake.m_now >= 12.0f && fake.m_now < 17.0f && fake.m_asks >= 4 && fake.m_asks <= 9 &&
			       cache.ready( ) == 1 && std::strncmp( cache.source( 9 ), "?p2sr/image/", 12 ) == 0;
		}

		// a fake of each of the game's interfaces, and what their calls return.
		struct fake_match_t {
			fake_object_t  m_framework{ };
			fake_object_t  m_subscription{ };
			fake_object_t  m_session{ };
			fake_object_t  m_keys{ };
			char           m_name[ 5 ]{ "coop" };
			sdk::KeyValues m_tree{ };
		};

		// every slot notes its call; the getters hand out the other fakes.
		void install_fake_match( fake_match_t& fake ) {
			fake.m_framework.m_table[ 10 ]   = reinterpret_cast< void* >( &note0< 10 > );
			fake.m_framework.m_table[ 11 ]   = reinterpret_cast< void* >( &note0< 11 > );
			fake.m_framework.m_table[ 14 ]   = reinterpret_cast< void* >( &note0< 14 > );
			fake.m_session.m_table[ 6 ]      = reinterpret_cast< void* >( &note0< 6 > );
			fake.m_framework.m_table[ 12 ]   = reinterpret_cast< void* >( &note0< 12 > );
			fake.m_framework.m_table[ 15 ]   = reinterpret_cast< void* >( &note1< 15 > );
			fake.m_framework.m_table[ 16 ]   = reinterpret_cast< void* >( &note1< 16 > );
			fake.m_framework.m_table[ 18 ]   = reinterpret_cast< void* >( &note0< 18 > );
			fake.m_subscription.m_table[ 0 ] = reinterpret_cast< void* >( &note1< 0 > );
			fake.m_subscription.m_table[ 1 ] = reinterpret_cast< void* >( &note1< 1 > );
			fake.m_session.m_table[ 0 ]      = reinterpret_cast< void* >( &note0< 0 > );
			fake.m_session.m_table[ 1 ]      = reinterpret_cast< void* >( &note0< 1 > );
			fake.m_session.m_table[ 2 ]      = reinterpret_cast< void* >( &note1< 2 > );
			fake.m_session.m_table[ 3 ]      = reinterpret_cast< void* >( &note1< 3 > );
			fake.m_keys.m_table[ 3 ]         = reinterpret_cast< void* >( &note2< 3 > );
			fake.m_keys.m_table[ 4 ]         = reinterpret_cast< void* >( &note1< 4 > );
			fake.m_keys.m_table[ 9 ]         = reinterpret_cast< void* >( &note3< 9 > );

			// a fake match framework.
			fake.m_framework.m_results[ 10 ] = &fake.m_subscription;
			fake.m_framework.m_results[ 11 ] = &fake.m_session;
			fake.m_framework.m_results[ 12 ] = &fake.m_session;
			fake.m_framework.m_results[ 14 ] = &fake.m_session;
			fake.m_session.m_results[ 0 ]    = &fake.m_tree;
			fake.m_session.m_results[ 1 ]    = &fake.m_tree;
			fake.m_keys.m_results[ 3 ]       = reinterpret_cast< void* >( static_cast< std::uintptr_t >( 42 ) );
			fake.m_keys.m_results[ 4 ]       = fake.m_name;
			fake.m_keys.m_results[ 9 ]       = reinterpret_cast< void* >( static_cast< std::uintptr_t >( 43 ) );
		}

		// the getters of the framework, the title and the system.
		bool match_getters_land( fake_match_t& rig ) {
			fake_object_t&  framework       = rig.m_framework;
			fake_object_t&  subscription    = rig.m_subscription;
			fake_object_t&  session         = rig.m_session;
			sdk::KeyValues& tree            = rig.m_tree;
			auto*           match_framework = reinterpret_cast< sdk::IMatchFramework* >( &rig.m_framework );
			auto*           match_events    = reinterpret_cast< sdk::IMatchEventsSubscription* >( &rig.m_subscription );
			auto*           match_session   = reinterpret_cast< sdk::IMatchSession* >( &rig.m_session );

			const bool got_events  = match_framework->GetEventsSubscription( ) == match_events && framework.m_slot == 10;
			const bool got_session = match_framework->GetMatchSession( ) == match_session && framework.m_slot == 12;
			const bool got_players = static_cast< void* >( match_framework->GetMatchTitle( ) ) == &session &&
			                         framework.m_slot == 11 &&
			                         static_cast< void* >( match_framework->GetMatchSystem( ) ) == &session &&
			                         framework.m_slot == 14;

			// the title's description, and the way to a player.
			const bool got_title = !match_framework->GetMatchTitle( )->DescribeTitleDataStorage( ) &&
			                       session.m_slot == 6;
			const bool got_system = static_cast< void* >( match_framework->GetMatchSystem( )->GetPlayerManager( ) ) ==
			                            &tree &&
			                        session.m_slot == 0;
			const bool got_player = !reinterpret_cast< sdk::IPlayerManager* >( &subscription )->GetLocalPlayer( 2 ) &&
			                        subscription.m_slot == 1 &&
			                        subscription.m_argument ==
			                            reinterpret_cast< void* >( static_cast< std::uintptr_t >( 2 ) );

			return got_events && got_session && got_players && got_title && got_system && got_player;
		}

		// creating, matching, closing and subscribing.
		bool match_session_calls_land( fake_match_t& rig ) {
			fake_object_t&  framework       = rig.m_framework;
			fake_object_t&  subscription    = rig.m_subscription;
			sdk::KeyValues& tree            = rig.m_tree;
			auto*           match_framework = reinterpret_cast< sdk::IMatchFramework* >( &rig.m_framework );
			auto*           match_events    = reinterpret_cast< sdk::IMatchEventsSubscription* >( &rig.m_subscription );

			match_framework->CreateSession( &tree );
			const bool created = framework.m_slot == 15 && framework.m_argument == &tree;
			match_framework->MatchSession( &tree );
			const bool matched = framework.m_slot == 16 && framework.m_argument == &tree;
			match_framework->CloseSession( );
			const bool closed = framework.m_slot == 18;

			// the framework only keeps the sink, so any address will do.
			auto* const sink = reinterpret_cast< sdk::IMatchEventsSink* >( &tree );
			match_events->Subscribe( sink );
			const bool subscribed = subscription.m_slot == 0 && subscription.m_argument == sink;
			match_events->Unsubscribe( sink );
			const bool unsubscribed = subscription.m_slot == 1 && subscription.m_argument == sink;

			return created && matched && closed && subscribed && unsubscribed;
		}

		// the session's data and the key names.
		bool match_data_calls_land( fake_match_t& rig ) {
			fake_object_t&  session       = rig.m_session;
			fake_object_t&  keys          = rig.m_keys;
			sdk::KeyValues& tree          = rig.m_tree;
			char*           name          = rig.m_name;
			auto*           match_session = reinterpret_cast< sdk::IMatchSession* >( &rig.m_session );
			auto*           symbols       = reinterpret_cast< sdk::IKeyValuesSystem* >( &rig.m_keys );

			const bool data_holds    = match_session->GetSessionSystemData( ) == &tree && session.m_slot == 0;
			const bool settings_hold = match_session->GetSessionSettings( ) == &tree && session.m_slot == 1;
			match_session->UpdateSessionSettings( &tree );
			const bool updated = session.m_slot == 2 && session.m_argument == &tree;
			match_session->Command( &tree );
			const bool commanded  = session.m_slot == 3 && session.m_argument == &tree;
			const bool text_holds = symbols->GetStringForSymbol( 7 ) == name && keys.m_slot == 4 &&
			                        keys.m_argument == reinterpret_cast< void* >( static_cast< std::uintptr_t >( 7 ) );
			const bool symbol_holds = symbols->GetSymbolForString( name, true ) == 42 && keys.m_slot == 3 &&
			                          keys.m_argument == name;
			std::int32_t case_insensitive{ };
			const bool   case_holds = symbols->GetSymbolForStringCaseSensitive( case_insensitive, name, true ) == 43 &&
			                        keys.m_slot == 9 && keys.m_argument == &case_insensitive;

			return data_holds && settings_hold && updated && commanded && text_holds && symbol_holds && case_holds;
		}

		// the lobby's wrappers make the game's calls: each one lands on its slot with its argument.
		bool test_match_slots( ) {
			fake_match_t fake;
			install_fake_match( fake );

			return match_getters_land( fake ) && match_session_calls_land( fake ) && match_data_calls_land( fake );
		}

		// the invites waiting and the lobbies joined.
		struct steam_log_t {
			std::vector< lobby_invite_t > m_invites;
			std::vector< std::uint64_t >  m_joined;
		};

		// the newest invites that fit.
		std::size_t newest_invites( void* context, lobby_invite_t* out, std::size_t capacity ) {
			const auto&       invites = static_cast< steam_log_t* >( context )->m_invites;
			const std::size_t count   = std::min( capacity, invites.size( ) );
			std::copy( invites.end( ) - static_cast< std::ptrdiff_t >( count ), invites.end( ), out );

			return count;
		}

		// joining is recorded and takes the invite.
		bool record_join( void* context, std::uint64_t lobby ) {
			auto& own = *static_cast< steam_log_t* >( context );
			own.m_joined.push_back( lobby );
			own.m_invites.erase(
			    std::remove_if( own.m_invites.begin( ), own.m_invites.end( ),
			                    [ & ]( const lobby_invite_t& invite ) { return invite.m_lobby == lobby; } ),
			    own.m_invites.end( ) );

			return true;
		}

		// the invite card: the newest invite of each friend, Accept
		// joins its lobby and takes it, Dismiss hides it until the friend
		// invites again; bound into a screen's model and let go of again.
		bool test_invite_card( ) {
			steam_log_t                       steam;
			coop_lobby::InviteCard::sources_t sources{ };
			sources.m_context = &steam;
			sources.m_invites = newest_invites;

			sources.m_join = record_join;

			// without sources the card does nothing.
			coop_lobby::InviteCard card;
			const bool             empty = !card.refresh( ) && !card.shown( ) && !card.accept( ) && !card.dismiss( );
			card.set_sources( sources );

			// bind it to a UI model.
			Ui               ui;
			const ui_model_t model = ui.create_model( "invite_test" );
			const bool       bound = card.bind( ui, model );

			// Ally's older invite never shows beside their newer one.
			steam.m_invites   = { { 1, 100, "Ally" }, { 2, 200, "Bee" }, { 1, 101, "Ally" } };
			const bool newest = card.refresh( ) && card.shown( ) && card.lobby( ) == 101 &&
			                    std::strcmp( card.name( ), "Ally" ) == 0 && !card.refresh( );

			// Dismiss: Ally's invites hide and Bee's shows; Accept joins it.
			const bool dismissed = card.dismiss( ) && card.lobby( ) == 200 && std::strcmp( card.name( ), "Bee" ) == 0;
			const bool accepted  = card.accept( ) && steam.m_joined == std::vector< std::uint64_t >{ 200 } &&
			                      !card.shown( );

			// Ally invites again: that one shows.
			steam.m_invites.push_back( { 1, 102, "Ally" } );
			const bool again = card.refresh( ) && card.lobby( ) == 102;

			// unbind from the model.
			card.unbind( model );
			ui.destroy_model( model );

			return empty && bound && newest && dismissed && accepted && again;
		}

		// the engine's disconnect reasons, as the engine, the server
		// and a disconnect command word them (docs/re/coop_lobby.md).
		bool test_disconnect_reason( ) {
			return MatchLobby::disconnect_reason( "Partner disconnected" ) == disconnect_reason_t::partner_left &&
			       MatchLobby::disconnect_reason( "partner disconnected.\n" ) == disconnect_reason_t::partner_left &&
			       MatchLobby::disconnect_reason( "Connection to server timed out." ) ==
			           disconnect_reason_t::connection_lost &&
			       MatchLobby::disconnect_reason( "Server shutting down.\n" ) == disconnect_reason_t::server_shutdown &&
			       MatchLobby::disconnect_reason( "Kicked by Console.\n" ) == disconnect_reason_t::other &&
			       MatchLobby::disconnect_reason( "" ) == disconnect_reason_t::other &&
			       MatchLobby::disconnect_reason( nullptr ) == disconnect_reason_t::other;
		}

		// only a partner gone or a lost connection goes to the lobby;
		// a choice to leave, a host that quit, a swap and no session don't.
		bool test_route_after_disconnect( ) {
			using coop_lobby::after_disconnect_t;
			using coop_lobby::route_after_disconnect;
			const auto route = []( disconnect_reason_t reason, lobby_role_t role, bool chose = false,
			                       bool swap = false ) {
				return route_after_disconnect( { reason, role, chose, swap } );
			};

			// which reasons lead to the lobby.
			const bool lobby =
			    route( disconnect_reason_t::partner_left, lobby_role_t::host ) == after_disconnect_t::lobby &&
			    route( disconnect_reason_t::connection_lost, lobby_role_t::host ) == after_disconnect_t::lobby &&
			    route( disconnect_reason_t::connection_lost, lobby_role_t::guest ) == after_disconnect_t::lobby &&
			    route( disconnect_reason_t::partner_left, lobby_role_t::guest ) == after_disconnect_t::lobby;
			const bool menu =
			    route( disconnect_reason_t::server_shutdown, lobby_role_t::guest ) == after_disconnect_t::menu &&
			    route( disconnect_reason_t::other, lobby_role_t::host ) == after_disconnect_t::menu &&
			    route( disconnect_reason_t::partner_left, lobby_role_t::none ) == after_disconnect_t::menu &&
			    route( disconnect_reason_t::partner_left, lobby_role_t::host, true ) == after_disconnect_t::menu &&
			    route( disconnect_reason_t::connection_lost, lobby_role_t::guest, true ) == after_disconnect_t::menu &&
			    route( disconnect_reason_t::partner_left, lobby_role_t::host, false, true ) == after_disconnect_t::menu;

			return lobby && menu;
		}

		// the game as if playing on a chamber in that role.
		void play_as( screen_rig_t& rig, lobby_role_t role ) {
			lobby_log_t&  log  = rig.m_log;
			game_state_t& game = rig.m_game;

			log.m_state           = { };
			log.m_state.m_role    = role;
			log.m_state.m_phase   = lobby_phase_t::game;
			log.m_state.m_partner = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			copy_text( log.m_state.m_map, "mp_coop_doors" );
			copy_text( log.m_state.m_mode, "coop_challenge" );
			copy_text( game.m_map, "mp_coop_doors" );
			log.m_log.clear( );
		}

		// a host is back in its lobby, hosting the same chamber again.
		bool host_returns_to_lobby( screen_rig_t& rig ) {
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the host: the map ends, the menu shows, then the lobby; the
			// session of the map goes and a new one hosts the same chamber.
			play_as( rig, lobby_role_t::host );
			const bool routed = screen.disconnected( disconnect_reason_t::partner_left, log.m_state, false ) &&
			                    screen.returning( );
			rig.frame( );
			const bool waits = !screen.showing( ) && log.m_log.empty( );
			game.m_map[ 0 ]  = '\0';
			rig.frame( );
			const bool menu_first = !screen.showing( );
			rig.frame( );
			rig.frame( );
			const bool hosted = screen.showing( ) && !screen.returning( ) && log.m_log == "leave host:mp_coop_doors " &&
			                    log.m_state.m_role == lobby_role_t::host && screen.view( ).m_can_invite;
			screen.close( );

			return routed && waits && menu_first && hosted;
		}

		// a guest that lost its host sees the lobby without a session.
		bool guest_returns_to_lobby( screen_rig_t& rig ) {
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a guest that lost its host: the lobby, no session, nothing hosted.
			play_as( rig, lobby_role_t::guest );
			const bool guest_routed = screen.disconnected( disconnect_reason_t::connection_lost, log.m_state, false );
			game.m_map[ 0 ]         = '\0';
			rig.frame( );
			rig.frame( );
			rig.frame( );
			const bool guest = guest_routed && screen.showing( ) && log.m_log == "leave " &&
			                   log.m_state.m_role == lobby_role_t::none;
			screen.close( );

			return guest;
		}

		// a host that quit, a player who left and a swap stay at the menu.
		bool left_by_choice_stays( screen_rig_t& rig ) {
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the host quit, the player left, a swap: the main menu.
			play_as( rig, lobby_role_t::guest );
			const bool quit = !screen.disconnected( disconnect_reason_t::server_shutdown, log.m_state, false );
			play_as( rig, lobby_role_t::host );
			screen.note_left( );
			const bool chose = !screen.disconnected( disconnect_reason_t::partner_left, log.m_state, false );
			const bool swap  = !screen.disconnected( disconnect_reason_t::partner_left, log.m_state, true );
			game.m_map[ 0 ]  = '\0';
			rig.frame( );
			rig.frame( );
			rig.frame( );
			const bool stayed = !screen.showing( ) && log.m_log.empty( );

			return quit && chose && swap && stayed;
		}

		// a lobby that doesn't come back is given up on.
		bool return_gives_up( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// it gives up when the lobby doesn't come back: the main menu stays.
			play_as( rig, lobby_role_t::host );
			const bool late_routed = screen.disconnected( disconnect_reason_t::partner_left, log.m_state, false );
			rig.frame( coop_lobby::CoopLobbyScreen::return_seconds );
			const bool gave_up = late_routed && !screen.returning( ) && !screen.showing( ) && log.m_log.empty( );

			screen.remove( );
			return gave_up;
		}

		// a host whose partner left is back in its lobby, hosting the same chamber; a guest who lost the host
		// sees it without a session; a host that quit and a player who left stay at the main menu.
		bool test_screen_partner_left( ) {
			screen_rig_t rig;

			// install it.
			if( !rig.install( ) )
				return false;

			return host_returns_to_lobby( rig ) && guest_returns_to_lobby( rig ) && left_by_choice_stays( rig ) &&
			       return_gives_up( rig );
		}

		constexpr test_t tests[]{
		    { "commands that save finished coop maps", &test_finished_map_commands },
		    { "key values build", &test_key_values_build },
		    { "key values read", &test_key_values_read },
		    { "match lobby reads a session", &test_read_session },
		    { "match lobby hosts a campaign or a chamber", &test_session_text },
		    { "match lobby clears the cheat mark", &test_cheat_mark },
		    { "match lobby waits for the game", &test_match_lobby_waits },
		    { "match lobby lists only friends' Portal 2 invites", &test_invite_filter },
		    { "match lobby calls the game's slots", &test_match_slots },
		    { "coop lobby view", &test_view },
		    { "coop lobby screen hosts", &test_screen_host },
		    { "coop lobby screen picks a chamber", &test_screen_pick },
		    { "coop lobby friend order", &test_friend_order },
		    { "coop lobby friend stars", &test_screen_stars },
		    { "coop lobby screen as a guest", &test_screen_guest },
		    { "coop lobby screen for a campaign run", &test_screen_campaign },
		    { "cm browser opens the coop lobby", &test_cm_opens_lobby },
		    { "coop lobby avatar cache", &test_avatar_cache },
		    { "avatar cache stranger", &test_avatar_stranger },
		    { "coop invite card", &test_invite_card },
		    { "match lobby disconnect reasons", &test_disconnect_reason },
		    { "coop lobby route after a disconnect", &test_route_after_disconnect },
		    { "coop lobby after the partner left", &test_screen_partner_left },
		};
	}

	const add_tests_t add{ tests };
}
