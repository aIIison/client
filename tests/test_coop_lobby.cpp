#include "challenge_mode/cm_screen.h"
#include "render/avatar_cache.h"
#include "config.h"
#include "coop/coop_lobby_screen.h"
#include "coop/invite_card.h"
#include "coop/partner_return.h"
#include "events.h"
#include "fake_object.h"
#include "frontend_interface.h"
#include "game_state.h"
#include "key_values.h"
#include "match_lobby.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool text_is( const char* text, const char* expected ) {
			if( std::strcmp( text, expected ) == 0 )
				return true;

			std::printf( "  got \"%s\", expected \"%s\"\n", text, expected );
			return false;
		}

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

				case_sensitive = sdk::key_symbols_t::invalid_symbol;
				std::int32_t symbol{ sdk::key_symbols_t::invalid_symbol };

				for( std::size_t at = 0; at < table.m_lower.size( ); ++at ) {
					if( table.m_lower[ at ] == lower )
						symbol = static_cast< std::int32_t >( at );
				}

				if( !create )
					return symbol;

				if( symbol == sdk::key_symbols_t::invalid_symbol ) {
					symbol = static_cast< std::int32_t >( table.m_lower.size( ) );
					table.m_lower.push_back( lower );
				}

				for( std::size_t at = 0; at < table.m_exact.size( ); ++at ) {
					if( table.m_exact[ at ] == name )
						case_sensitive = static_cast< std::int32_t >( at + 300 );
				}

				if( case_sensitive == sdk::key_symbols_t::invalid_symbol ) {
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
			const bool            shape   = system && system->m_iDataType == sdk::KeyValues::type_none && network &&
			                   network->m_iDataType == sdk::KeyValues::type_string &&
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
			const bool         bits   = ( network->m_key & 0xffffff ) == static_cast< std::uint32_t >( symbol ) &&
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
			count->m_iDataType    = sdk::KeyValues::type_int;
			count->m_iValue       = 2;
			count->m_sValue       = nullptr;
			id->m_iDataType       = sdk::KeyValues::type_uint64;
			id->m_sValue          = reinterpret_cast< char* >( &value );
			const bool read       = sdk::key_integer( symbols, tree, "count" ) == 2 &&
			                  sdk::key_uint64( symbols, tree, "id" ) == value &&
			                  sdk::key_integer( symbols, tree, "text" ) == 12 &&
			                  sdk::key_uint64( symbols, tree, "big" ) == 109775241234567890ull &&
			                  text_is( sdk::key_text( symbols, tree, "count", "-" ), "-" ) &&
			                  sdk::key_integer( symbols, tree, "missing", 7 ) == 7 && count->m_sValue == nullptr &&
			                  count->m_iDataType == sdk::KeyValues::type_int;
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
			       "numMachines 2 machine0 { player0 { name Host } } machine1 { player0 { name Guest } } }" );
			const sdk::KeyValues* system = system_builder.build(
			    symbols, "SysSessionData", "type host state lobby xuidReserve 109775241234567890" );
			lobby_state_t state{ };
			MatchLobby::read_session( symbols, system, settings, state );
			const bool host = state.m_role == lobby_role_t::host && state.m_phase == lobby_phase_t::lobby &&
			                  state.m_lobby == 109775241234567890ull && state.m_machines == 2 && state.m_partner &&
			                  !state.m_partner_ready && text_is( state.m_partner_name, "Guest" ) &&
			                  text_is( state.m_map, "mp_coop_doors" ) && text_is( state.m_mode, "coop_challenge" );

			// the same session seen by the guest, in game.
			system = system_builder.build( symbols, "SysSessionData", "type client state game" );
			MatchLobby::read_session( symbols, system, settings, state );
			const bool guest = state.m_role == lobby_role_t::guest && state.m_phase == lobby_phase_t::game &&
			                   text_is( state.m_partner_name, "Host" ) && state.m_lobby == 0;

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
			const bool alone = state.m_role == lobby_role_t::host && !state.m_partner && !state.m_partner_name[ 0 ];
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
			const sdk::KeyValues* system = system_builder.build( symbols, "SysSessionData", "type host state lobby" );
			char                  text[ 192 ];
			lobby_state_t         state{ };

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
			const bool shape = named && named->m_iDataType == sdk::KeyValues::type_string && !named->m_pPeer &&
			                   !game->m_pPeer && !sdk::find_key( symbols, update, "update" );

			return found && found_0 && unmarked && shape;
		}

		// one LobbyInvite_t, its bytes as the callback gets them, against a relationship.
		const char* refusal( std::uint64_t from, std::uint64_t lobby, std::uint64_t game, int relationship ) {
			const std::uint64_t        raw[ 3 ]{ from, lobby, game };
			MatchLobby::steam_invite_t invite{ };
			std::memcpy( &invite, raw, sizeof( invite ) );

			return MatchLobby::invite_refusal( invite, relationship );
		}

		// Steam hands the game every lobby invite: only a friend's
		// Portal 2 invite to a lobby is listed. each case is LobbyInvite_t's
		// bytes as the callback gets them.
		bool test_invite_filter( ) {
			// who and what an invite may name.
			constexpr std::uint64_t user{ 0x0110000100000001ull };   // an individual's Steam ID
			constexpr std::uint64_t lobby{ 0x0186000000000001ull };  // a lobby's (account type chat)
			constexpr int           friends{ MatchLobby::friend_relationship };
			constexpr int           none{ 0 };  // k_EFriendRelationshipNone
			constexpr int           unknown{ -1 };

			// a good one, then each bad part.
			const bool valid      = refusal( user, lobby, MatchLobby::portal2_app_id, friends ) == nullptr;
			const bool other_game = refusal( user, lobby, 730, friends ) != nullptr &&
			                        refusal( user, lobby, 0, friends ) != nullptr;
			const bool stranger = refusal( user, lobby, MatchLobby::portal2_app_id, none ) != nullptr &&
			                      refusal( user, lobby, MatchLobby::portal2_app_id, unknown ) != nullptr;
			const bool not_lobby = refusal( user, user, MatchLobby::portal2_app_id, friends ) != nullptr &&
			                       refusal( user, 0, MatchLobby::portal2_app_id, friends ) != nullptr;
			const bool both = refusal( user, lobby, 730, none ) != nullptr;

			return valid && other_game && stranger && not_lobby && both;
		}

		// what a callback was asked to do, appended to a string.
		bool append_command( void* context, const char* command ) {
			*static_cast< std::string* >( context ) += command;
			return true;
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
			sources.m_command = append_command;

			// unsupported: installs nothing.
			if( !MatchLobby::supported( ) )
				return !lobby.install( sources ) && events.listener_count( event_t::frame ) == 0;

			// missing callbacks are refused.
			const bool   refused   = !lobby.install( { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr } );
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

		// a pretend match lobby behind the screen's actions: what was asked,
		// in order, and the state it answers with.
		struct lobby_log_t {
			std::string    m_log;
			lobby_state_t  m_state{ };
			bool           m_connected{ true };
			coop_partner_t m_partner{ coop_partner_t::p2sr };  // as the engine knows it, for the reset
			bool           m_confirmed{ };                     // the link's answer to the reset

			// the log behind a callback's context.
			static lobby_log_t& of( void* context ) {
				return *static_cast< lobby_log_t* >( context );
			}

			static const lobby_state_t* fake_state( void* context ) {
				lobby_log_t& log = of( context );
				return log.m_connected ? &log.m_state : nullptr;
			}

			static bool fake_host( void* context, const char* map, lobby_mode_t mode ) {
				lobby_log_t& log = of( context );
				log.m_log += std::string( "host:" ) + map + ( mode == lobby_mode_t::campaign ? ":campaign " : " " );

				if( log.m_state.m_role == lobby_role_t::none ) {
					log.m_state.m_role  = lobby_role_t::host;
					log.m_state.m_phase = lobby_phase_t::lobby;
					log.m_state.m_lobby = 42;
				}

				copy_text( log.m_state.m_map, map );
				copy_text( log.m_state.m_mode, mode == lobby_mode_t::campaign ? "coop" : "coop_challenge" );

				return true;
			}

			static bool fake_start( void* context ) {
				of( context ).m_log += "start ";
				return true;
			}

			static bool fake_leave( void* context ) {
				of( context ).m_log += "leave ";
				of( context ).m_state = { };

				return true;
			}

			static bool fake_join( void* context, std::uint64_t lobby ) {
				of( context ).m_log += "join:" + std::to_string( lobby ) + " ";
				return true;
			}

			static bool fake_overlay( void* context ) {
				of( context ).m_log += "overlay ";
				return true;
			}

			static bool fake_invite( void* context, std::uint64_t id ) {
				of( context ).m_log += "invite:" + std::to_string( id ) + " ";
				return true;
			}

			static std::size_t fake_friends( void*, lobby_friend_t* out, std::size_t capacity ) {
				if( capacity < 2 )
					return std::size_t{ 0 };

				out[ 0 ] = { 7, "Atlas", true };
				out[ 1 ] = { 8, "P-body", false };

				return std::size_t{ 2 };
			}

			// Atlas has a picture; P-body's is still on its way.
			static avatar_status_t fake_avatar( void*, std::uint64_t id, avatar_t& out ) {
				if( id != 7 )
					return avatar_status_t::pending;

				out.m_width  = 1;
				out.m_height = 1;

				return avatar_status_t::ready;
			}

			static std::size_t fake_invites( void*, lobby_invite_t* out, std::size_t capacity ) {
				if( capacity < 1 )
					return std::size_t{ 0 };

				out[ 0 ] = { 9, 77, "Chell" };
				return std::size_t{ 1 };
			}

			static void fake_set_mode( void* context, run_mode_t mode ) {
				of( context ).m_log += mode == run_mode_t::practice ? "practice " : "run ";
			}

			static bool fake_command( void* context, const char* line ) {
				of( context ).m_log += std::string( "cmd:" ) + line + " ";
				return true;
			}

			static bool fake_leave_map( void* context ) {
				of( context ).m_log += "menu ";
				return true;
			}

			static bool fake_send_reset( void* context, std::uint32_t request ) {
				of( context ).m_log += "ask:" + std::to_string( request ) + " ";
				return of( context ).m_partner == coop_partner_t::p2sr;
			}

			// actions that write to the log.
			coop_lobby::coop_lobby_actions_t actions( ) {
				coop_lobby::coop_lobby_actions_t out{ };
				out.m_context = this;
				out.m_state   = fake_state;

				out.m_host = fake_host;

				out.m_start = fake_start;

				out.m_leave = fake_leave;

				out.m_join = fake_join;

				out.m_invite_overlay = fake_overlay;

				out.m_invite = fake_invite;

				out.m_friends = fake_friends;

				out.m_avatar = fake_avatar;

				out.m_invites = fake_invites;

				out.m_set_mode = fake_set_mode;

				out.m_command = fake_command;

				out.m_leave_map = fake_leave_map;

				out.m_partner    = []( void* context ) { return of( context ).m_partner; };
				out.m_send_reset = fake_send_reset;

				out.m_reset_confirmed = []( void* context, std::uint32_t ) { return of( context ).m_confirmed; };
				return out;
			}
		};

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
			const bool                  restored = again.install( { &ui, &events, &game, log.actions( ), &config } ) &&
			                      again.open( "mp_coop_fling_1" ) && again.friends( )[ 1 ].m_starred &&
			                      again.friends( )[ 1 ].m_place == 0;
			again.toggle_star( 1 );
			const bool unstarred =
			    !again.friends( )[ 1 ].m_starred && again.friends( )[ 1 ].m_place == 1 &&
			    std::strcmp( config.text( config.find( coop_lobby::CoopLobbyScreen::starred_setting ) ), "" ) == 0;
			again.remove( );

			return plain && starred && invited && saved && back && restored && unstarred;
		}

		// the lobby screen and what it talks to.
		struct screen_rig_t {
			Ui                          m_ui;
			Events                      m_events;
			game_state_t                m_game{ };
			lobby_log_t                 m_log;
			coop_lobby::CoopLobbyScreen m_screen;

			bool install( ) {
				return m_screen.install( { &m_ui, &m_events, &m_game, m_log.actions( ), nullptr } );
			}

			// one frame of the game.
			void frame( float seconds = 0.0f ) {
				m_events.dispatch( frame_event_t{ 0, seconds, &m_game } );
			}
		};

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
			screen.set_enabled( false );
			const bool off = !screen.open( "mp_coop_doors" );
			screen.set_enabled( true );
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
			const bool started = screen.primary( ) && log.m_log == "host:mp_coop_start:campaign start ";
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

		// the game as the reset pass sees it: this game hosts a coop map with
		// its partner in it, or the menu.
		void host_map( game_state_t& game, const char* map, bool partner ) {
			copy_text( game.m_map, map );
			game.m_loading         = false;
			game.m_server_visible  = true;
			game.m_coop_role       = coop_role_t::host;
			game.m_partner.m_known = partner;
		}

		void at_menu( game_state_t& game ) {
			game             = { };
			game.m_coop_role = coop_role_t::none;
		}

		// frames of seconds each, as the game would send them.
		void run_frames( Events& events, game_state_t& game, std::size_t count, float seconds ) {
			for( std::size_t frame = 0; frame < count; ++frame )
				events.dispatch( frame_event_t{ frame + 1, seconds, &game } );
		}

		// logs a command and takes it.
		bool append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + " ";
			return true;
		}

		// records each flag set.
		bool log_global( void* context, const char* name, std::int32_t counter ) {
			*static_cast< std::string* >( context ) += std::string( name ) + "=" + std::to_string( counter ) + " ";
			return true;
		}

		// one flag fails to set.
		bool fail_one_global( void* context, const char* name, std::int32_t ) {
			*static_cast< std::string* >( context ) += "x";
			return std::string_view{ name } != "glados_spoken_flags1";
		}

		// no command runs.
		bool refuse_command( void* context, const char* ) {
			*static_cast< std::string* >( context ) += "refused ";
			return false;
		}

		// the reset on the host's server: the two commands, then every
		// dialogue flag back to 0; a missing or failing setter keeps them but
		// still resets progress; a refused command stops before the flags.
		bool test_reset_progress_calls( ) {
			std::string               log;
			coop_lobby::reset_calls_t calls{ };
			calls.m_context = &log;
			calls.m_command = append_line;

			// without the globals call the commands run, the dialogue is kept.
			const bool kept_without = coop_lobby::reset_progress( calls ) ==
			                              coop_lobby::reset_result_t::dialogue_kept &&
			                          log == "mp_mark_all_maps_incomplete mp_lock_all_taunts ";

			// with it, every flag goes back to 0.
			log.clear( );
			calls.m_set_global = log_global;

			const bool done =
			    coop_lobby::reset_progress( calls ) == coop_lobby::reset_result_t::done &&
			    log == "mp_mark_all_maps_incomplete mp_lock_all_taunts glados_spoken_flags0=0 glados_spoken_flags1=0 "
			           "glados_spoken_flags2=0 glados_spoken_flags3=0 have_seen_dlc_tubes_reveal=0 ";

			// one state missing: the rest still clear.
			log.clear( );
			calls.m_set_global = fail_one_global;

			// one fails: partly done.
			const bool partial = coop_lobby::reset_progress( calls ) == coop_lobby::reset_result_t::dialogue_kept &&
			                     log == "mp_mark_all_maps_incomplete mp_lock_all_taunts xxxxx";

			// a refused command stops before the flags.
			log.clear( );
			calls.m_command = refuse_command;

			const bool refused = coop_lobby::reset_progress( calls ) == coop_lobby::reset_result_t::refused &&
			                     log == "refused ";

			return kept_without && done && partial && refused;
		}

		// what the wait reads of the game.
		struct wait_game_t {
			coop_lobby::coop_progress_t m_progress{ coop_lobby::coop_progress_t::kept };
			std::uint32_t               m_asked{ };
			std::uint32_t               m_answered{ };
		};

		// asking the partner is recorded.
		bool ask_partner( void* context, std::uint32_t request ) {
			static_cast< wait_game_t* >( context )->m_asked = request;
			return true;
		}

		// frames of 1/64 s until the wait is over; -1 when it never is.
		std::int32_t frames_until_over( coop_lobby::ResetWait& wait, const coop_lobby::reset_wait_calls_t& calls,
		                                coop_partner_t partner, std::int32_t cleared_at, std::int32_t answer_at ) {
			wait_game_t& game = *static_cast< wait_game_t* >( calls.m_context );
			game              = { };
			wait.begin( );

			for( std::int32_t frame = 0; frame < 2000; ++frame ) {
				if( frame == cleared_at )
					game.m_progress = coop_lobby::coop_progress_t::cleared;

				if( frame == answer_at )
					game.m_answered = game.m_asked;

				if( wait.frame( calls, partner, 1.0f / 64.0f ) )
					return frame + 1;
			}

			return -1;
		}

		// the wait after the reset: over as soon as this player's
		// progress reads as cleared and a client partner confirmed; a fixed
		// time only where nothing can be read or nobody answers.
		bool test_reset_wait( ) {
			wait_game_t                    game;
			coop_lobby::reset_wait_calls_t calls{ };
			calls.m_progress  = []( void* context ) { return static_cast< wait_game_t* >( context )->m_progress; };
			calls.m_send      = ask_partner;
			calls.m_confirmed = []( void* context, std::uint32_t request ) {
				return static_cast< wait_game_t* >( context )->m_answered == request;
			};
			calls.m_context = &game;
			coop_lobby::ResetWait wait;

			// split screen: the frame the progress is cleared, but never
			// before the messages can be out, nor much later than a second.
			const bool split = frames_until_over( wait, calls, coop_partner_t::splitscreen, 20, -1 ) == 21 &&
			                   frames_until_over( wait, calls, coop_partner_t::splitscreen, 0, -1 ) == 7 &&
			                   frames_until_over( wait, calls, coop_partner_t::splitscreen, -1, -1 ) == 64;

			// a client partner: both, whichever is last; without an answer the limit.
			const bool client = frames_until_over( wait, calls, coop_partner_t::p2sr, 20, 30 ) == 31 &&
			                    wait.confirmed( ) &&
			                    frames_until_over( wait, calls, coop_partner_t::p2sr, 30, 20 ) == 31 &&
			                    frames_until_over( wait, calls, coop_partner_t::p2sr, 20, -1 ) == 12 * 64 &&
			                    !wait.confirmed( );

			// a stock partner can't answer, so its game gets the fixed time.
			const bool stock = frames_until_over( wait, calls, coop_partner_t::stock, 0, -1 ) == 64;

			// a late answer to the wait before this one doesn't count.
			const std::uint32_t old = wait.request( );
			wait.begin( );
			game.m_answered  = old;
			const bool fresh = wait.request( ) != old && !wait.frame( calls, coop_partner_t::p2sr, 2.0f ) &&
			                   !wait.confirmed( );

			return split && client && stock && fresh;
		}

		// the game's own MP.complete values: counted over the title's
		// description, other values skipped; -1 without them or a player.
		bool test_maps_complete( ) {
			fake_object_t player;
			player.m_table[ 5 ] = reinterpret_cast< void* >( &note1< 5 > );
			std::uint8_t block[ 4 ]{ };
			player.m_results[ 5 ] = block;
			auto* local           = reinterpret_cast< sdk::IPlayerLocal* >( &player );

			// save fields with the coop ones.
			const sdk::TitleDataFieldsDescription_t fields[]{ { "CFG.sys.volume", 0, 8, 0 },
			                                                  { "MP.complete.mp_coop_start", 1, 9, 8 },
			                                                  { "MP.complete.mp_coop_doors", 1, 9, 17 },
			                                                  { "MP.taunt", 1, 9, 9 },
			                                                  {} };
			const bool none = MatchLobby::maps_complete( fields, local ) == 0 && player.m_slot == 5 &&
			                  player.m_argument == reinterpret_cast< void* >( static_cast< std::uintptr_t >( 1 ) );
			block[ 1 ]       = 0x02;
			const bool other = MatchLobby::maps_complete( fields, local ) == 0;
			block[ 1 ]       = 0x01;
			block[ 2 ]       = 0x02;
			const bool both  = MatchLobby::maps_complete( fields, local ) == 2;

			// no description, player or fields: unknown.
			const sdk::TitleDataFieldsDescription_t without[]{ { "CFG.sys.volume", 0, 8, 0 }, {} };
			const sdk::TitleDataFieldsDescription_t wide[]{ { "MP.complete.mp_coop_start", 1, 8, 1 }, {} };
			const bool                              unknown = MatchLobby::maps_complete( nullptr, local ) == -1 &&
			                     MatchLobby::maps_complete( fields, nullptr ) == -1 &&
			                     MatchLobby::maps_complete( without, local ) == -1 &&
			                     MatchLobby::maps_complete( wide, local ) == -1;
			player.m_results[ 5 ] = nullptr;

			return none && other && both && unknown && MatchLobby::maps_complete( fields, local ) == -1;
		}

		// leaving and sending are logged.
		bool append_menu( void* context ) {
			*static_cast< std::string* >( context ) += "menu ";
			return true;
		}

		bool append_ask( void* context, std::uint32_t request ) {
			*static_cast< std::string* >( context ) += "ask:" + std::to_string( request ) + " ";
			return true;
		}

		// the first request a client partner was asked, which it then confirms.
		std::uint32_t first_request{ };

		bool confirms_first( void*, std::uint32_t request ) {
			return request == first_request;
		}

		// the reset pass and what it ran.
		struct reset_rig_t {
			std::string                 m_log;
			coop_lobby::reset_actions_t m_actions{ };
			coop_lobby::ProgressReset   m_reset;
		};

		// it waits for the map and the partner, then runs the commands.
		bool reset_waits_and_runs( reset_rig_t& rig, coop_lobby::reset_frame_t& frame ) {
			std::string&               log   = rig.m_log;
			coop_lobby::ProgressReset& reset = rig.m_reset;

			// loading, then the map without the partner, then with it.
			const bool begun = reset.begin( ) && !reset.begin( ) &&
			                   reset.phase( ) == coop_lobby::reset_phase_t::loading;
			reset.frame( frame );
			frame.m_host_in_map = true;
			reset.frame( frame );
			const bool waits        = log.empty( ) && reset.phase( ) == coop_lobby::reset_phase_t::loading;
			frame.m_partner_present = true;
			reset.frame( frame );
			const bool ran = log == "mp_mark_all_maps_incomplete mp_lock_all_taunts " &&
			                 reset.phase( ) == coop_lobby::reset_phase_t::settling &&
			                 reset.you( ) == coop_lobby::reset_mark_t::reset;

			return begun && waits && ran;
		}

		// a client partner is asked and waited for, then the menu.
		bool reset_asks_partner( reset_rig_t& rig, coop_lobby::reset_frame_t& frame ) {
			std::string&                 log     = rig.m_log;
			coop_lobby::reset_actions_t& actions = rig.m_actions;
			coop_lobby::ProgressReset&   reset   = rig.m_reset;

			// a client partner: asked once, waited for, then the menu.
			frame.m_partner = coop_partner_t::p2sr;
			reset.frame( frame );
			reset.frame( frame );
			reset.frame( frame );

			first_request           = reset.request( );
			const std::string ask   = "ask:" + std::to_string( first_request ) + " ";
			const bool        asked = first_request != 0 && log.find( ask ) != std::string::npos &&
			                   log.find( "ask:", log.find( ask ) + 1 ) == std::string::npos &&
			                   reset.phase( ) == coop_lobby::reset_phase_t::settling;
			actions.m_context   = &log;
			actions.m_confirmed = confirms_first;
			reset.set_actions( actions );
			reset.frame( frame );
			const bool left = reset.phase( ) == coop_lobby::reset_phase_t::leaving &&
			                  log.find( "menu " ) != std::string::npos &&
			                  reset.partner( ) == coop_lobby::reset_mark_t::reset;
			frame.m_host_in_map = false;
			frame.m_at_menu     = true;
			const bool done     = reset.frame( frame ) && !reset.active( ) && !reset.failure( )[ 0 ];

			return asked && left && done;
		}

		// a stock or silent partner stays unconfirmed.
		bool reset_without_answer( reset_rig_t& rig ) {
			std::string&                 log     = rig.m_log;
			coop_lobby::reset_actions_t& actions = rig.m_actions;
			coop_lobby::ProgressReset&   reset   = rig.m_reset;
			coop_lobby::reset_frame_t    frame{ };

			// a stock partner: no ask, unconfirmed after a moment.
			log.clear( );
			reset.begin( );
			frame = { true, true, false, coop_partner_t::stock, 0.6f };
			reset.frame( frame );
			reset.frame( frame );
			reset.frame( frame );
			const bool stock = log == "mp_mark_all_maps_incomplete mp_lock_all_taunts menu " &&
			                   reset.partner( ) == coop_lobby::reset_mark_t::unconfirmed &&
			                   reset.request( ) != first_request;
			frame.m_at_menu = true;
			reset.frame( frame );

			// a client partner that never answers: unconfirmed after the wait.
			log.clear( );
			actions.m_confirmed = nullptr;
			reset.set_actions( actions );
			reset.begin( );
			frame = { true, true, false, coop_partner_t::p2sr, 1.0f };

			// run until it leaves.
			for( int at = 0; at < 14 && reset.phase( ) != coop_lobby::reset_phase_t::leaving; ++at )
				reset.frame( frame );

			const bool silent = reset.partner( ) == coop_lobby::reset_mark_t::unconfirmed &&
			                    log.find( "menu " ) != std::string::npos;
			frame.m_at_menu = true;
			reset.frame( frame );

			return stock && silent;
		}

		// a map that never comes fails it.
		bool reset_fails_without_map( reset_rig_t& rig ) {
			std::string&               log   = rig.m_log;
			coop_lobby::ProgressReset& reset = rig.m_reset;
			coop_lobby::reset_frame_t  frame{ };

			// the map never loads: it fails and says why, nothing ran.
			log.clear( );
			reset.begin( );
			frame = { false, false, false, coop_partner_t::p2sr, 10.0f };

			// run until it ends.
			bool ended = false;
			for( int at = 0; at < 10 && !ended; ++at )
				ended = reset.frame( frame );

			const bool failed = ended && !reset.active( ) && reset.failure( )[ 0 ] && log.empty( );

			return failed;
		}

		// the marks, and what the screen says.
		bool reset_marks_and_words( reset_rig_t& rig ) {
			coop_lobby::ProgressReset& reset = rig.m_reset;

			// a guest's host reset it; a run starting clears the marks.
			reset.reset_by_host( );
			const bool guest = reset.you( ) == coop_lobby::reset_mark_t::reset &&
			                   reset.partner( ) == coop_lobby::reset_mark_t::reset;
			reset.clear( );
			const bool cleared = reset.you( ) == coop_lobby::reset_mark_t::none &&
			                     reset.partner( ) == coop_lobby::reset_mark_t::none;

			// the words: a stock partner's notice says their game can't confirm it.
			const bool words = text_is( coop_lobby::reset_notice( coop_lobby::reset_mark_t::unconfirmed, true ),
			                            "Coop progress reset. Your partner doesn't run the client: the game reset "
			                            "theirs too, but their game can't confirm it" ) &&
			                   text_is( coop_lobby::reset_notice( coop_lobby::reset_mark_t::reset, true ),
			                            "Coop progress reset for both of you" ) &&
			                   text_is( coop_lobby::reset_status_text( false, coop_lobby::reset_mark_t::none,
			                                                           coop_lobby::reset_mark_t::none, false ),
			                            "Not reset since the last run: online runs start from reset progress" ) &&
			                   text_is( coop_lobby::reset_status_text( false, coop_lobby::reset_mark_t::reset,
			                                                           coop_lobby::reset_mark_t::reset, true ),
			                            "Reset by the host, for both of you" );

			return guest && cleared && words;
		}

		// the reset pass alone: it waits for map and partner, runs the two commands, waits for a client
		// partner's answer, then goes to the menu. a map that never comes fails it.
		bool test_progress_reset( ) {
			reset_rig_t rig;
			rig.m_actions.m_context   = &rig.m_log;
			rig.m_actions.m_command   = append_line;
			rig.m_actions.m_leave_map = append_menu;
			rig.m_actions.m_send      = append_ask;

			// nothing to begin without actions.
			const bool bare = !rig.m_reset.begin( );
			rig.m_reset.set_actions( rig.m_actions );

			// the first two passes share the frame.
			coop_lobby::reset_frame_t frame{ false, false, false, coop_partner_t::unknown, 0.5f };

			return bare && reset_waits_and_runs( rig, frame ) && reset_asks_partner( rig, frame ) &&
			       reset_without_answer( rig ) && reset_fails_without_map( rig ) && reset_marks_and_words( rig );
		}

		// only a campaign run has the step.
		bool reset_step_offered( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a chamber has no reset step.
			const bool chamber = screen.open( "mp_coop_doors" ) && !screen.can_reset( ) && !screen.reset_progress( ) &&
			                     log.m_log == "host:mp_coop_doors ";
			screen.leave( );

			// a campaign run with a ready partner on the client.
			log.m_log           = "";
			const bool campaign = screen.open( "mp_coop_start", "Cooperative: All Main Courses" ) &&
			                      screen.can_reset( ) &&
			                      text_is( screen.reset_status( ),
			                               "Not reset since the last run: online runs start from reset progress" );
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );

			return chamber && campaign;
		}

		// the first press only asks; the second starts it.
		bool reset_asks_first( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the first press only asks: nothing runs until the second. Cancel
			// and Escape take the question back, and Escape doesn't leave then.
			log.m_log          = "";
			const bool confirm = !screen.reset_progress( ) && screen.confirming( ) && log.m_log.empty( ) &&
			                     !screen.progress( ).active( );
			screen.cancel_reset( );
			const bool cancelled = !screen.confirming( ) && log.m_log.empty( );
			screen.reset_progress( );
			screen.key( ui_key::escape );
			const bool escaped = !screen.confirming( ) && screen.showing( ) && log.m_log.empty( ) &&
			                     !screen.progress( ).active( );

			// asked again from the start: a cancelled question doesn't carry over.
			const bool asks_again = !screen.reset_progress( ) && screen.confirming( ) && log.m_log.empty( );
			const bool started    = screen.reset_progress( ) && !screen.confirming( ) && log.m_log == "start " &&
			                     !screen.can_reset( ) && screen.progress( ).active( ) &&
			                     text_is( screen.reset_status( ),
			                              "Resetting: the run's first map loads, then the lobby comes back" );
			const bool once = !screen.reset_progress( );

			return confirm && cancelled && escaped && asks_again && started && once;
		}

		// both are reset, the lobby comes back, and the next map clears the marks.
		bool reset_runs_for_both( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the map loads for both: the host's server resets them, the partner's client confirms.
			game.m_loading = true;
			run_frames( events, game, 2, 0.1f );
			host_map( game, "mp_coop_start", true );
			log.m_state.m_phase = lobby_phase_t::game;
			run_frames( events, game, 1, 0.1f );
			const bool ran  = log.m_log == "start cmd:mp_mark_all_maps_incomplete cmd:mp_lock_all_taunts ";
			log.m_confirmed = true;
			run_frames( events, game, 12, 0.1f );
			const bool asked = log.m_log.find( "ask:" + std::to_string( screen.progress( ).request( ) ) + " " ) !=
			                       std::string::npos &&
			                   log.m_log.find( "menu " ) != std::string::npos;

			// back at the menu: the run is hosted again and Atlas invited again.
			at_menu( game );
			log.m_state.m_phase = lobby_phase_t::lobby;
			run_frames( events, game, 1, 0.1f );
			const bool again =
			    log.m_log.find( "host:mp_coop_start:campaign ", log.m_log.find( "menu " ) ) != std::string::npos &&
			    log.m_log.find( "invite:7 " ) != std::string::npos && screen.showing( ) &&
			    !screen.progress( ).active( ) && screen.progress( ).you( ) == coop_lobby::reset_mark_t::reset &&
			    screen.progress( ).partner( ) == coop_lobby::reset_mark_t::reset &&
			    text_is( screen.reset_status( ), "Reset for both of you" ) &&
			    text_is( screen.campaign_label( ), "Campaign run: Cooperative: All Main Courses" );

			// Start then; the run's map loading clears the marks.
			log.m_log        = "";
			const bool start = screen.primary( ) && log.m_log == "start ";
			events.dispatch( map_loaded_event_t{ "mp_coop_start" } );
			const bool fresh = screen.progress( ).you( ) == coop_lobby::reset_mark_t::none;

			// without a reset, Start still starts.
			log.m_log         = "";
			const bool anyway = screen.primary( ) && log.m_log == "start ";
			screen.leave( );

			return ran && asked && again && start && fresh && anyway;
		}

		// alone it resets in a splitscreen game.
		bool reset_alone( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// alone: a splitscreen game of its own; nobody to invite again.
			log.m_log = "";
			screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
			log.m_log        = "";
			const bool alone = !screen.reset_progress( ) && log.m_log.empty( ) && screen.reset_progress( ) &&
			                   log.m_log == "leave cmd:ss_map mp_coop_start ";
			host_map( game, "mp_coop_start", false );
			run_frames( events, game, 15, 0.1f );
			at_menu( game );
			run_frames( events, game, 1, 0.1f );
			const bool own = log.m_log.find( "cmd:mp_lock_all_taunts menu " ) != std::string::npos &&
			                 log.m_log.find( "invite:" ) == std::string::npos &&
			                 screen.progress( ).you( ) == coop_lobby::reset_mark_t::reset &&
			                 screen.progress( ).partner( ) == coop_lobby::reset_mark_t::none &&
			                 text_is( screen.reset_status( ),
			                          "Yours is reset. Reset again once your partner is in, for both of you" );
			screen.leave( );

			return own && alone;
		}

		// a guest can't reset; its host's shows on it.
		bool reset_by_the_host( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a guest can't; its host's reset shows on it.
			log.m_state                 = { };
			log.m_state.m_role          = lobby_role_t::guest;
			log.m_state.m_phase         = lobby_phase_t::lobby;
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_mode, "coop" );
			copy_text( log.m_state.m_map, "mp_coop_start" );
			events.dispatch( map_loaded_event_t{ "mp_coop_start" } );
			screen.changed( );
			log.m_log        = "";
			const bool guest = screen.showing( ) && !screen.can_reset( ) && !screen.reset_progress( ) &&
			                   !screen.confirming( ) && log.m_log.empty( );
			screen.reset_by_host( );
			const bool by_host = text_is( screen.reset_status( ), "Reset by the host, for both of you" );

			screen.remove( );
			return guest && by_host;
		}

		// the lobby's Reset progress step, campaign runs only: it asks first, resets both on the run's first
		// map and brings the lobby back. alone it resets in splitscreen; a guest is reset by its host.
		bool test_screen_reset( ) {
			screen_rig_t rig;

			// install it.
			if( !rig.install( ) )
				return false;

			return reset_step_offered( rig ) && reset_asks_first( rig ) && reset_runs_for_both( rig ) &&
			       reset_alone( rig ) && reset_by_the_host( rig );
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

		bool log_lobby( void* context, const char* map, bool practice ) {
			auto& log = *static_cast< cm_log_t* >( context );
			log.m_log += std::string( "lobby:" ) + map + ( practice ? ":practice " : ":play " );

			return log.m_lobby;
		}

		// Play and Practice on a coop chamber without a partner open the
		// lobby on it and never start the map; without the lobby the browser
		// only says so.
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
			cm::CmScreen     screen;
			cm::cm_actions_t actions{ };
			actions.m_context = &log;
			actions.m_play    = log_play;

			actions.m_practice = log_practice;

			actions.m_coop_lobby = log_lobby;

			// install it.
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_actions = actions;

			if( !screen.install( sources ) )
				return false;

			// playing a coop map asks for a partner.
			const bool played = screen.play_map( "mp_coop_doors" ) && screen.needs_partner( ) &&
			                    log.m_log == "lobby:mp_coop_doors:play ";
			const bool practiced = screen.practice( ) &&
			                       log.m_log == "lobby:mp_coop_doors:play lobby:mp_coop_doors:practice ";
			log.m_lobby        = false;
			const bool refused = !screen.play( ) && log.m_log.find( "play:" ) == std::string::npos;
			const bool single  = screen.play_map( "sp_a1_intro2" ) &&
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

			const bool got_events = match_framework->GetEventsSubscription( ) == match_events && framework.m_slot == 10;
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
			match_events->Subscribe( &tree );
			const bool subscribed = subscription.m_slot == 0 && subscription.m_argument == &tree;
			match_events->Unsubscribe( &tree );
			const bool unsubscribed = subscription.m_slot == 1 && subscription.m_argument == &tree;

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

			const bool data_ok     = match_session->GetSessionSystemData( ) == &tree && session.m_slot == 0;
			const bool settings_ok = match_session->GetSessionSettings( ) == &tree && session.m_slot == 1;
			match_session->UpdateSessionSettings( &tree );
			const bool updated = session.m_slot == 2 && session.m_argument == &tree;
			match_session->Command( &tree );
			const bool commanded = session.m_slot == 3 && session.m_argument == &tree;
			const bool text_ok   = symbols->GetStringForSymbol( 7 ) == name && keys.m_slot == 4 &&
			                     keys.m_argument == reinterpret_cast< void* >( static_cast< std::uintptr_t >( 7 ) );
			const bool symbol_ok = symbols->GetSymbolForString( name, true ) == 42 && keys.m_slot == 3 &&
			                       keys.m_argument == name;
			std::int32_t case_insensitive{ };
			const bool   case_ok = symbols->GetSymbolForStringCaseSensitive( case_insensitive, name, true ) == 43 &&
			                     keys.m_slot == 9 && keys.m_argument == &case_insensitive;

			return data_ok && settings_ok && updated && commanded && text_ok && symbol_ok && case_ok;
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

		const test_t tests[]{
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
		    { "coop progress reset", &test_progress_reset },
		    { "coop progress reset wait", &test_reset_wait },
		    { "coop maps complete", &test_maps_complete },
		    { "coop progress reset calls", &test_reset_progress_calls },
		    { "coop lobby resets progress", &test_screen_reset },
		    { "cm browser opens the coop lobby", &test_cm_opens_lobby },
		    { "coop lobby avatar cache", &test_avatar_cache },
		    { "avatar cache stranger", &test_avatar_stranger },
		    { "coop invite card", &test_invite_card },
		    { "match lobby disconnect reasons", &test_disconnect_reason },
		    { "coop lobby route after a disconnect", &test_route_after_disconnect },
		    { "coop lobby after the partner left", &test_screen_partner_left },
		};
	}

	test_table_t coop_lobby_tests( ) noexcept {
		return make_table( tests );
	}
}
