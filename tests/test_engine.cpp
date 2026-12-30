#include "tests.h"
#include "abi.h"
#include "aliases.h"
#include "bridge/bridge_logic.h"
#include "console_commands.h"
#include "bridge/coop_logic.h"
#include "detour.h"
#include "fake_command.h"
#include "tier1/functor.h"
#include "savestates/arena.h"
#include "savestates/pin_set.h"
#include "mod_console.h"
#include "bridge/loaded_save.h"
#include "bridge/save_redirect.h"
#include "steam_user.h"
#include "test_support.h"
#include "text.h"
#include "world/world_draw.h"
#include "os.h"
#include "pattern.h"
#include "tier1/utl_containers.h"
#include "vmt.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the ABI other areas rely on.
		static_assert( sizeof( sdk::UtlLinkedListElem_t< int > ) == 8 );

		// the engine drives a functor only through vtable slots 0 (AddRef),
		// 1 (Release), and 3 (Run); the last Release must destroy it.
		bool test_functor_abi( ) {
			struct probe_t final : sdk::Functor< probe_t > {
				probe_t( int* runs, int* destroyed ) noexcept : m_runs{ runs }, m_destroyed{ destroyed } {
				}

				~probe_t( ) {
					++*m_destroyed;
				}

				void Run( ) override {
					++*m_runs;
				}

				int* m_runs;
				int* m_destroyed;
			};

			// two references: the one it starts with and one added.
			int   runs = 0, destroyed = 0;
			auto* probe = new probe_t( &runs, &destroyed );
			if( call_virtual< int >( probe, 0 ) != 2 )
				return false;

			// run it, then release both: the last release destroys it.
			call_virtual< void >( probe, 3 );

			if( call_virtual< int >( probe, 1 ) != 1 || destroyed != 0 )
				return false;

			return runs == 1 && call_virtual< int >( probe, 1 ) == 0 && destroyed == 1;
		}

		bool test_map_names( ) {
			char name[ max_map_name ];
			// a map path gives the bare name.
			copy_map_name( "maps/sp_a1_intro1.bsp", name, sizeof( name ) );

			if( std::strcmp( name, "sp_a1_intro1" ) != 0 )
				return false;

			// backslashes turn, a missing path gives nothing, a small buffer cuts.
			copy_map_name( "workshop\\123\\my_map", name, sizeof( name ) );

			if( std::strcmp( name, "workshop/123/my_map" ) != 0 )
				return false;

			copy_map_name( nullptr, name, sizeof( name ) );

			if( name[ 0 ] )
				return false;

			char small[ 4 ];
			copy_map_name( "mp_coop_lobby_3", small, sizeof( small ) );

			return std::strcmp( small, "mp_" ) == 0;
		}

		bool test_variant_text( ) {
			char           text[ 64 ];
			sdk::variant_t value{ };

			// each field type in turn, formatted as text.

			value.fieldType = sdk::FIELD_STRING;
			value.iszVal    = "!player";
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "!player" ) != 0 )
				return false;

			value.iszVal = nullptr;
			format_variant( value, text, sizeof( text ) );

			if( text[ 0 ] )
				return false;

			value.fieldType = sdk::FIELD_FLOAT;
			value.flVal     = 0.5f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "0.5" ) != 0 )
				return false;

			value.fieldType = sdk::FIELD_INTEGER;
			value.iVal      = -3;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "-3" ) != 0 )
				return false;

			value.fieldType   = sdk::FIELD_VECTOR;
			value.vecVal[ 0 ] = 1.0f;
			value.vecVal[ 1 ] = 2.5f;
			value.vecVal[ 2 ] = -4.0f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "1 2.5 -4" ) != 0 )
				return false;

			value.fieldType = sdk::FIELD_VOID;
			format_variant( value, text, sizeof( text ) );

			return text[ 0 ] == '\0';
		}

		// detour a hand-written cdecl add( a, b ) and check that the
		// replacement runs, the trampoline still adds, and remove restores it.
		using add_fn_t = int ( * )( int, int );
		add_fn_t g_add_original{ };

		int detoured_add( int a, int b ) {
			return g_add_original( a, b ) + 100;
		}

		bool test_detour( ) {
			// push ebp; mov ebp, esp; mov eax, [ebp+8]; add eax, [ebp+0xc]; pop ebp; ret
			const std::uint8_t code[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x03, 0x45, 0x0c, 0x5d, 0xc3 };
			const std::size_t  size = os::page_size( );

			auto* page =
			    static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );
			if( !page )
				return false;

			std::memcpy( page, code, sizeof( code ) );
			os::flush_instruction_cache( page, sizeof( code ) );
			const auto add = reinterpret_cast< add_fn_t >( page );

			// detoured, the replacement runs and a second install is refused.
			bool passed = false;
			{
				Detour detour;

				if( detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) ) ) {
					g_add_original = reinterpret_cast< add_fn_t >( detour.trampoline( ) );
					passed         = add( 2, 3 ) == 105 && g_add_original( 2, 3 ) == 5 &&
					         !detour.install( page, 6, reinterpret_cast< void* >( &detoured_add ) );
					passed = detour.remove( ) && passed;
				}

				// removed, the bytes and the result are the original's.
				passed = passed && std::memcmp( page, code, sizeof( code ) ) == 0 && add( 2, 3 ) == 5;

				// too few bytes for the jump: refused, nothing changed.
				passed = passed && !detour.install( page, 4, reinterpret_cast< void* >( &detoured_add ) ) &&
				         std::memcmp( page, code, sizeof( code ) ) == 0;
			}

			os::free_pages( page, size );
			return passed;
		}

		// GetSteamID's CSteamID as the boards know it: an individual
		// account in the public universe gives the same id as the local
		// player's info; anything else is 0.
		bool test_steam_id_conversion( ) {
			// one account, and the id its player info gives.
			const std::uint32_t account = 12345678;
			sdk::player_info_t  info{ };
			info.friendsID = account;

			// universe 1, individual (type 1), desktop instance 1.
			const std::uint64_t desktop = sdk::player_steam_id( account );
			if( individual_steam_id( desktop ) != 76561197972611406ull ||
			    individual_steam_id( desktop ) != steam_id_from_player_info( info ) )
				return false;

			// another instance is the same account.
			if( individual_steam_id( 0x0110000000000000ull | account ) != 76561197972611406ull )
				return false;

			// no account, another account type and another universe give 0.
			const std::uint64_t anonymous_server = 0x0140000000000000ull | account;  // type 4
			const std::uint64_t beta_universe    = 0x0210000100000000ull | account;  // universe 2

			return individual_steam_id( 0 ) == 0 && individual_steam_id( sdk::player_steam_id( 0 ) ) == 0 &&
			       individual_steam_id( anonymous_server ) == 0 && individual_steam_id( beta_universe ) == 0;
		}

		// the Steam API first, the local player's info only when Steam has no answer (not initialised, no exports, or a
		// non-individual id). nothing is called through a null pointer on the way.
		namespace steam_fakes {
			int           users_given{ };
			int           ids_asked{ };
			int           fallbacks{ };
			void*         user{ };
			std::uint64_t raw_id{ };

			sdk::ISteamUser* steam_user( ) {
				++users_given;
				return static_cast< sdk::ISteamUser* >( user );
			}

			std::uint64_t steam_id( sdk::ISteamUser* asked ) {
				++ids_asked;
				return asked == user ? raw_id : 0;
			}

			std::uint64_t player_info( const void* context ) {
				++fallbacks;
				return *static_cast< const std::uint64_t* >( context );
			}

			void reset( void* new_user, std::uint64_t new_raw_id ) {
				users_given = ids_asked = fallbacks = 0;
				user                                = new_user;
				raw_id                              = new_raw_id;
			}
		}

		bool test_steam_id_fallback( ) {
			namespace fake                      = steam_fakes;
			const std::uint64_t from_map        = 76561197960265729ull;
			const std::uint64_t signed_in       = sdk::player_steam_id( 12345678u );
			const std::uint64_t from_steam      = 76561197972611406ull;
			int                 steam_interface = 0;

			// no exports (the module isn't there): the player's info, and Steam is never called.
			SteamUser missing;
			fake::reset( &steam_interface, signed_in );

			if( missing.connect( "p2sr_no_such_steam_api.dll" ) || missing.connected( ) ||
			    missing.steam_id_or( &fake::player_info, &from_map ) != from_map || fake::users_given != 0 ||
			    fake::fallbacks != 1 )
				return false;

			// no fallback either: 0.
			if( missing.steam_id_or( nullptr, nullptr ) != 0 )
				return false;

			// before the game initialised Steam: no interface yet, the player's info answers.
			SteamUser user;
			user.connect( &fake::steam_user, &fake::steam_id );
			fake::reset( nullptr, signed_in );

			if( user.steam_id( ) != 0 || user.steam_id_or( &fake::player_info, &from_map ) != from_map ||
			    fake::ids_asked != 0 || fake::fallbacks != 1 )
				return false;

			// Steam is up: its account wins and the player's info isn't asked.
			fake::reset( &steam_interface, signed_in );

			if( user.steam_id_or( &fake::player_info, &from_map ) != from_steam || fake::fallbacks != 0 ||
			    fake::ids_asked != 1 )
				return false;

			// remembered: Steam isn't asked again.
			if( user.steam_id( ) != from_steam || fake::users_given != 1 || fake::ids_asked != 1 )
				return false;

			// an id that isn't an individual account counts as no answer.
			SteamUser odd;
			odd.connect( &fake::steam_user, &fake::steam_id );
			fake::reset( &steam_interface, 0x0140000000000000ull | 12345678u );

			if( odd.steam_id_or( &fake::player_info, &from_map ) != from_map || fake::fallbacks != 1 )
				return false;

			// disconnected: back to the fallback alone.
			user.disconnect( );
			fake::reset( &steam_interface, signed_in );

			return !user.connected( ) && user.steam_id_or( &fake::player_info, &from_map ) == from_map &&
			       fake::users_given == 0;
		}

		// the playdemo line for a demo path; names that aren't a demo or could end the command are refused.
		bool check_play_demo_command( ) {
			char        command[ 128 ];
			const char* problem{ };

			if( !play_demo_command( "C:/Users/a b/p2sr/demos/run.dem", command, sizeof( command ), problem ) || problem ||
			    std::strcmp( command, "playdemo \"C:/Users/a b/p2sr/demos/run.dem\"" ) != 0 )
				return false;

			// a name with another dot keeps its .dem, or playdemo would take ".83" as the extension.
			if( !play_demo_command( "C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem", command,
			                        sizeof( command ), problem ) ||
			    std::strcmp( command, "playdemo \"C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem\"" ) != 0 )
				return false;

			if( !play_demo_command( "/home/a/.local/share/p2sr-client/demos/RUN.DEM", command, sizeof( command ),
			                        problem ) )
				return false;

			// whether a path is refused for a reason with that text in it.
			const auto refused = [ & ]( const char* path, std::size_t size, const char* reason ) {
				return !play_demo_command( path, command, size, problem ) && problem && std::strstr( problem, reason );
			};

			for( const char* other : { "", ".dem", "run.txt", "run" } ) {
				if( !refused( other, sizeof( command ), "isn't a demo" ) )
					return false;
			}

			for( const char* bad : { "a;quit.dem", "a\"b.dem", "a\nb.dem" } ) {
				if( !refused( bad, sizeof( command ), "Rename the demo" ) )
					return false;
			}

			return refused( nullptr, sizeof( command ), "isn't a demo" ) && refused( "long_name.dem", 8, "too long" );
		}

		// whether no demo plays in that state, for a reason with that text in it.
		bool says( const demo_player_state_t& state, const char* reason ) {
			const char* const problem = demo_player_problem( state );
			return problem && std::strstr( problem, reason );
		}

		// when no demo can play, and what the player reads then.
		bool check_demo_player_problem( ) {
			demo_player_state_t state{ };
			state.m_recorder_found = true;

			const bool plays = !demo_player_problem( state );

			// a recording ends with the map that playdemo leaves; without a map nothing ends it.
			state.m_recording  = true;
			const bool refused = says( state, "records another" );

			state.m_in_map      = true;
			const bool from_map = !demo_player_problem( state );

			state                = { };
			const bool not_found = says( state, "wasn't found" );

			// the recorder is let go of with the hooks.
			state.m_closing    = true;
			const bool closing = says( state, "closing" );

			return plays && refused && from_map && not_found && closing;
		}

		// the second splitscreen player's name: quotes, semicolons
		// and control characters go; 31 bytes at most, never half a UTF-8
		// character.
		bool check_second_player_name( ) {
			char command[ 128 ];
			char tiny[ 8 ];

			if( !second_player_name_command( "Runner \"X\"; quit\n", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"Runner X quit\"" ) != 0 )
				return false;

			if( !second_player_name_command( "abcdefghijklmnopqrstuvwxyz01234567", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"abcdefghijklmnopqrstuvwxyz01234\"" ) != 0 )
				return false;

			// 29 bytes, then a 3-byte character that doesn't fit.
			if( !second_player_name_command( "abcdefghijklmnopqrstuvwxyz012\xE2\x9C\x93", command,
			                                 sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"abcdefghijklmnopqrstuvwxyz012\"" ) != 0 )
				return false;

			if( !second_player_name_command( "J\xC3\xA9r\xC3\xB4me", command, sizeof( command ) ) ||
			    std::strcmp( command, "name2 \"J\xC3\xA9r\xC3\xB4me\"" ) != 0 )
				return false;

			// nothing left of the name, no name, or no room.
			return !second_player_name_command( "\"\";", command, sizeof( command ) ) &&
			       !second_player_name_command( nullptr, command, sizeof( command ) ) &&
			       !second_player_name_command( "Runner", tiny, sizeof( tiny ) );
		}

		// the Steam ID from player_info_t's account id, the playdemo line
		// for a demo path and the second player's name command.
		bool test_player_info_and_demos( ) {
			sdk::player_info_t info{ };
			info.friendsID = 12345678;

			if( steam_id_from_player_info( info ) != 76561197972611406ull )
				return false;

			// no account, no id.
			if( steam_id_from_player_info( { } ) != 0 )
				return false;

			return check_play_demo_command( ) && check_demo_player_problem( ) && check_second_player_name( );
		}

		// the video mode from a material system config, beside another flag.
		bool test_video_mode_from_config( ) {
			constexpr std::uint32_t      other{ 0x10 };
			sdk::MaterialSystem_Config_t config{ };

			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };

			// an empty config has no size.
			if( video_mode_from_config( config, width, height, windowed, borderless ) )
				return false;

			// a fullscreen 1280 by 720.
			config.m_Width  = 1280;
			config.m_Height = 720;
			config.m_Flags  = other;

			if( !video_mode_from_config( config, width, height, windowed, borderless ) || width != 1280 ||
			    height != 720 || windowed || borderless )
				return false;

			// windowed, then without a border.
			config.m_Flags = other | sdk::MATSYS_VIDCFG_FLAGS_WINDOWED;

			if( !video_mode_from_config( config, width, height, windowed, borderless ) || !windowed || borderless )
				return false;

			config.m_Flags = other | sdk::MATSYS_VIDCFG_FLAGS_WINDOWED | sdk::MATSYS_VIDCFG_FLAGS_NO_WINDOW_BORDER;

			if( !video_mode_from_config( config, width, height, windowed, borderless ) || !windowed || !borderless )
				return false;

			// fullscreen keeps a no-border flag from before; it means nothing there.
			config.m_Flags = other | sdk::MATSYS_VIDCFG_FLAGS_NO_WINDOW_BORDER;
			return video_mode_from_config( config, width, height, windowed, borderless ) && !windowed && !borderless;
		}

		// a stand-in for the engine's ICvar: slots 9, 10 and 13 (RegisterConCommand,
		// UnregisterConCommand, FindCommandBase) over a list, and listdemo, whose
		// command VMT the registry borrows.
		struct fake_cvar_t {
			void**                                            m_vmt;
			static inline std::vector< sdk::ConCommandBase* > m_registered;
			static inline sdk::ConCommandBase                 m_listdemo{ "listdemo", "", 0 };
			static inline void*                               m_fake_vmt[ 1 ]{ };

			static void __fastcall Register( void*, __edx, void* command ) {
				m_registered.push_back( static_cast< sdk::ConCommandBase* >( command ) );
			}

			static void __fastcall Unregister( void*, __edx, void* command ) {
				m_registered.erase( std::remove( m_registered.begin( ), m_registered.end( ), command ), m_registered.end( ) );
			}

			static void* __fastcall Find( void*, __edx, const char* name ) {
				if( std::strcmp( name, "listdemo" ) == 0 )
					return &m_listdemo;

				for( sdk::ConCommandBase* command : m_registered ) {
					if( std::strcmp( command->m_pszName, name ) == 0 )
						return command;
				}

				return nullptr;
			}
		};

		struct mod_calls_t {
			int          m_calls{ };
			std::int32_t m_count{ };
			std::string  m_second;
		};

		// the mod command's callback: what it was called with.
		void record_mod_call( void* context, std::int32_t count, const char* const* arguments ) {
			auto* seen = static_cast< mod_calls_t* >( context );
			++seen->m_calls;
			seen->m_count  = count;
			seen->m_second = count > 1 ? arguments[ 1 ] : "";
		}

		// a mod adds a command and a cvar; duplicates, empty names and engine names are refused.
		bool add_mod_entries( EngineModConsole& console, mod_calls_t& calls ) {
			return console.add_command( "mymod_hello", "says hello", &record_mod_call, &calls ) &&
			       !console.add_command( "MYMOD_HELLO", "", &record_mod_call, &calls ) &&
			       !console.add_command( "listdemo", "", &record_mod_call, &calls ) &&
			       !console.add_command( "", "", &record_mod_call, &calls ) &&
			       console.add_cvar( "mymod_speed", "how fast", "1" ) && !console.add_cvar( "mymod_hello", "", "0" ) &&
			       fake_cvar_t::m_registered.size( ) == 2;
		}

		// the engine runs both, the API reads and sets the cvar, and the command is removed by name.
		bool use_mod_entries( EngineModConsole& console, const mod_calls_t& calls ) {
			// the engine calls the command's callback with its arguments.
			const fake_command_t hello{ "mymod_hello", "world" };
			static_cast< sdk::ConCommand* >( fake_cvar_t::m_registered[ 0 ] )->m_fnCommandCallback( hello.command( ) );

			if( !( calls.m_calls == 1 && calls.m_count == 2 && calls.m_second == "world" ) )
				return false;

			// the cvar's command sets it; the API reads and sets it too.
			const fake_command_t speed{ "mymod_speed", "5" };
			static_cast< sdk::ConCommand* >( fake_cvar_t::m_registered[ 1 ] )->m_fnCommandCallback( speed.command( ) );

			if( !( console.cvar_text( "mymod_speed" ) && std::strcmp( console.cvar_text( "mymod_speed" ), "5" ) == 0 &&
			       console.set_cvar_text( "mymod_speed", "7" ) &&
			       std::strcmp( console.cvar_text( "MYMOD_SPEED" ), "7" ) == 0 && !console.cvar_text( "mymod_hello" ) &&
			       !console.set_cvar_text( "nothing", "1" ) ) )
				return false;

			console.remove_command( "mymod_hello" );

			return fake_cvar_t::m_registered.size( ) == 1;
		}

		// a mod's command and cvar go through the registry and come out by
		// name; duplicates and engine names are refused; removing unregisters.
		bool test_mod_console( ) {
			// a fake engine console with listdemo.
			void* table[ 14 ]{ };
			table[ 9 ]                    = reinterpret_cast< void* >( &fake_cvar_t::Register );
			table[ 10 ]                   = reinterpret_cast< void* >( &fake_cvar_t::Unregister );
			table[ 13 ]                   = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::m_listdemo.m_vmt = fake_cvar_t::m_fake_vmt;
			fake_cvar_t::m_registered.clear( );
			fake_cvar_t cvar{ table };

			ConsoleCommandRegistry registry;

			if( !registry.connect( reinterpret_cast< sdk::ICvar* >( &cvar ) ) )
				return false;

			// a mod's console adds and uses its entries.
			mod_calls_t calls;
			bool        passed = false;
			{
				EngineModConsole console{ registry };

				passed = add_mod_entries( console, calls ) && use_mod_entries( console, calls );
			}

			// the console going away takes the rest with it.
			passed = passed && fake_cvar_t::m_registered.empty( );
			registry.disconnect( );

			return passed;
		}

		// a missing game command leaves the wrap out, so its event stays off.
		bool test_command_wrap_missing( ) {
			// an engine that has only listdemo.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::m_registered.clear( );
			fake_cvar_t cvar{ table };

			CommandWrap wrap;
			const auto  callback = []( const sdk::CCommand& ) {};

			// wrapping a command it lacks, or with no engine, fails.
			return !wrap.install( reinterpret_cast< sdk::ICvar* >( &cvar ), coop_transition_video_command, callback ) &&
			       !wrap.installed( ) && !wrap.install( nullptr, coop_transition_fadeout_command, callback );
		}

		// the engine's block for a loaded map (48 MB on Linux) once missed the
		// arena: it grew by less than its own search asks for.
		bool test_arena_big_blocks( ) {
			namespace arena = savestates::arena;

			if( !arena::initialize( std::size_t{ 256 } << 20 ) )
				return false;

			// blocks of the sizes a map load asks for all come from the arena.
			for( const std::size_t megabytes : { 1u, 16u, 33u, 48u, 65u } ) {
				void* const block = arena::allocate( ( megabytes << 20 ) + 19 );
				if( !block || !arena::contains( block ) )
					return false;

				arena::free( block );
			}

			// and the arena is still sound.
			char error[ 128 ]{ };
			return arena::check( error, sizeof( error ) );
		}

		// how many videos a set of them closed for good.
		int g_closed_videos{ };

		void close_video( void* ) {
			++g_closed_videos;
		}

		// slot 0 is saved, a video opens, slot 1 is saved.
		void open_between( savestates::PinSet< 4 >& videos, void* video ) {
			g_closed_videos = 0;
			videos.pin( 0 );
			videos.created( video );
			videos.pin( 1 );
		}

		// a video goes with its last savestate, but not after a load of one without it: its memory is another's then.
		bool test_pinned_videos( ) {
			int video{ };

			// still in the level that has it.
			savestates::PinSet< 4 > closed;
			open_between( closed, &video );
			if( closed.destroyed( &video ) )
				return false;

			closed.unpin( 1, &close_video );
			if( g_closed_videos != 1 )
				return false;

			savestates::PinSet< 4 > lost;
			open_between( lost, &video );
			lost.discard( 0, &close_video );
			lost.revive( 0 );
			lost.unpin( 1, &close_video );
			if( g_closed_videos != 0 )
				return false;

			// another one at the same address leaves the savestate its own.
			savestates::PinSet< 4 > shared;
			open_between( shared, &video );
			shared.discard( 0, &close_video );
			shared.revive( 0 );
			shared.created( &video );
			if( !shared.destroyed( &video ) )
				return false;

			shared.discard( 1, &close_video );
			shared.revive( 1 );

			return g_closed_videos == 0 && !shared.destroyed( &video );
		}

		// a save name that isn't moved leaves the output alone.
		bool name_kept( const char* name, const char* run_saves ) {
			char out[ 260 ];
			copy_text( out, "untouched" );
			return !redirect_save_name( name, run_saves, out, sizeof( out ) ) && std::strcmp( out, "untouched" ) == 0;
		}

		// only the Vault and Container Ride saves move to the run saves' folder, under exactly their names; the game's
		// own saves, level state files and anything else keep theirs.
		bool test_save_redirect_names( ) {
			const char* run_saves = "C:/data/saves";
			char        out[ SaveRedirect::max_path ];
			const auto  moved = [ & ]( const char* name, const char* expected ) {
                return redirect_save_name( name, run_saves, out, sizeof( out ) ) && std::strcmp( out, expected ) == 0;
			};

			// the run saves move, whatever the case, separators and search path prefix.
			const bool run = moved( "SAVE\\76561198000000000\\p2sr_vault.sav", "C:/data/saves/p2sr_vault.sav" ) &&
			                 moved( "save/76561198000000000/P2SR_VAULT.TGA", "C:/data/saves/P2SR_VAULT.TGA" ) &&
			                 moved( "//DEFAULT_WRITE_PATH/SAVE/76561198000000000/p2sr_containerride.sav",
			                        "C:/data/saves/p2sr_containerride.sav" ) &&
			                 moved( "//MOD\\Save\\p2sr_ContainerRide.sav", "C:/data/saves/p2sr_ContainerRide.sav" ) &&
			                 moved( "SAVE/1/p2sr_vault", "C:/data/saves/p2sr_vault" ) &&
			                 moved( "SAVE/p2sr_vault.sav", "C:/data/saves/p2sr_vault.sav" );

			// every other name and place keeps its own.
			const bool others = name_kept( "SAVE\\76561198000000000\\vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\containerridesave.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_vault2.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_vault_old.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\p2sr_savestate_1.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\quick.sav", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\sp_a1_intro1.HL1", run_saves ) &&
			                    name_kept( "SAVE\\76561198000000000\\*.HL?", run_saves ) &&
			                    name_kept( "maps/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\1\\2\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\steam\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVE\\\\p2sr_vault.sav", run_saves ) &&
			                    name_kept( "SAVEGAME/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "C:/data/saves/p2sr_vault.sav", run_saves ) &&
			                    name_kept( "//DEFAULT_WRITE_PATH", run_saves ) && name_kept( "", run_saves ) &&
			                    name_kept( nullptr, run_saves );

			// a name that wouldn't fit, or no folder, leaves it alone too.
			char       small[ 16 ];
			const bool fits = !redirect_save_name( "SAVE/1/p2sr_vault.sav", run_saves, small, sizeof( small ) );

			return run && others && fits && !redirect_save_name( "SAVE/1/p2sr_vault.sav", "", out, sizeof( out ) ) &&
			       !redirect_save_name( "SAVE/1/p2sr_vault.sav", nullptr, out, sizeof( out ) );
		}

		blake3_digest_t hash_of_file( const std::string& path ) {
			blake3_digest_t hash{ };
			file_blake3( path, hash );

			return hash;
		}

		// a level's save is the file as the game opened it for that load, whatever its path holds before and after.
		bool test_loaded_save( ) {
			const TempFolder  folder{ "loaded_save" };
			const std::string path = folder.file( "p2sr_vault.sav" );
			LoadedSave        save;

			const blake3_digest_t none{ };
			write_file( path, "save A" );
			const blake3_digest_t first = hash_of_file( path );

			// it is opened, but no level came from it yet.
			save.opened( path.c_str( ) );
			const bool before = save.hash_of( path ) == none;

			save.level_loaded( );
			const bool loaded = save.hash_of( path ) == first;

			// another file of the same length and name counts from its own load on.
			write_file( path, "save B" );
			const blake3_digest_t second = hash_of_file( path );
			const bool            kept   = first != second && save.hash_of( path ) == first;

			save.opened( path.c_str( ) );
			save.level_loaded( );
			const bool replaced = save.hash_of( path ) == second && save.hash_of( folder.file( "other.sav" ) ) == none;

			// a level from no run save, and a file that is gone.
			save.level_loaded( );
			const bool elsewhere = save.hash_of( path ) == none;

			std::filesystem::remove( std::filesystem::u8path( path ) );
			save.opened( path.c_str( ) );
			save.level_loaded( );

			return before && loaded && kept && replaced && elsewhere && save.hash_of( path ) == none;
		}

		// the alias's value, for expand_aliases.
		const char* alias_value( void* context, std::string_view name ) {
			return static_cast< const Aliases* >( context )->value( name );
		}

		// joins the commands expand_aliases hands over with a bar.
		void join_command( void* context, std::string_view part ) {
			auto& text = *static_cast< std::string* >( context );
			text += ( text.empty( ) ? "" : "|" ) + std::string{ part };
		}

		// the commands a line runs, through its aliases.
		std::string expanded_commands( Aliases& aliases, std::string_view command ) {
			std::string text;
			expand_aliases( command, &alias_value, &aliases, &join_command, &text );

			return text;
		}

		// the game's alias list, and a bind's commands through the aliases they run.
		bool test_aliases( ) {
			// a list of four aliases, one of them running itself and one with a quoted semicolon.
			char             both_text[]  = "+jump; +use\n";
			char             loop_text[]  = "loop; +duck\n";
			char             quote_text[] = "say \"a;b\"; outer\n";
			char             outer_text[] = "+both\n";
			sdk::cmdalias_t  both{ nullptr, "+both", both_text };
			sdk::cmdalias_t  loop{ &both, "loop", loop_text };
			sdk::cmdalias_t  quote{ &loop, "Quote", quote_text };
			sdk::cmdalias_t  outer{ &quote, "outer", outer_text };
			sdk::cmdalias_t* head{ &outer };

			// nothing is found before the list is attached; then names are found in any case.
			Aliases    aliases;
			const bool none = !aliases.value( "outer" );
			aliases.attach( &head );
			const bool found = aliases.value( "OUTER" ) == outer_text && aliases.value( "+both" ) == both_text &&
			                   !aliases.value( "-both" ) && !aliases.value( "" ) &&
			                   !aliases.value( "a_name_far_longer_than_any_alias_name" );

			// a command expands through its aliases, and one that runs itself stops at the depth limit.
			const std::string looped   = expanded_commands( aliases, "loop" );
			const bool        expanded = expanded_commands( aliases, "+both 57" ) == "+jump|+use" &&
			                      expanded_commands( aliases, "quote" ) == "say \"a;b\"|+jump|+use" &&
			                      expanded_commands( aliases, " +forward " ) == "+forward" &&
			                      looped.size( ) == std::string{ "|+duck" }.size( ) * max_alias_depth +
			                                            std::string{ "loop" }.size( ) &&
			                      looped.rfind( "loop|+duck", 0 ) == 0;

			// removed, the list is no longer read.
			aliases.remove( );

			return none && found && expanded && !aliases.value( "outer" );
		}

		// a command's completion: the first word of each of its choices that starts with what is typed.
		bool test_completion_lines( ) {
			constexpr const char* words{ "edit|zone [name]|pick <n>|<n>|view <0|1>|energy" };

			// every choice but the one the player makes up.
			char            all[ sdk::COMMAND_COMPLETION_MAXITEMS ][ sdk::COMMAND_COMPLETION_ITEM_LENGTH ]{ };
			CompletionLines every{ " p2sr_trigger ", all };
			every.offer_choices( words );

			const bool listed = every.count( ) == 5 && std::strcmp( all[ 0 ], "p2sr_trigger edit" ) == 0 &&
			                    std::strcmp( all[ 1 ], "p2sr_trigger zone" ) == 0 &&
			                    std::strcmp( all[ 3 ], "p2sr_trigger view" ) == 0;

			// those that start with it, in any case; none once a word is whole.
			char            some[ sdk::COMMAND_COMPLETION_MAXITEMS ][ sdk::COMMAND_COMPLETION_ITEM_LENGTH ]{ };
			CompletionLines typed{ "p2sr_trigger E", some };
			typed.offer_choices( words );

			CompletionLines whole{ "p2sr_trigger pick 2", all };
			whole.offer_choices( words );

			return listed && typed.count( ) == 2 && std::strcmp( some[ 1 ], "p2sr_trigger energy" ) == 0 &&
			       whole.count( ) == 0;
		}

		constexpr test_t tests[]{
		    { "save_redirect_names", test_save_redirect_names },
		    { "loaded_save", test_loaded_save },
		    { "functor_abi", test_functor_abi },
		    { "map_names", test_map_names },
		    { "variant_text", test_variant_text },
		    { "detour", test_detour },
		    { "player_info_and_demos", test_player_info_and_demos },
		    { "steam_id_conversion", test_steam_id_conversion },
		    { "steam_id_fallback", test_steam_id_fallback },
		    { "mod_console", test_mod_console },
		    { "completion_lines", test_completion_lines },
		    { "command_wrap_missing", test_command_wrap_missing },
		    { "video_mode_from_config", test_video_mode_from_config },
		    { "arena_big_blocks", test_arena_big_blocks },
		    { "pinned_videos", test_pinned_videos },
		    { "aliases", test_aliases },
		};
	}

	const add_tests_t add{ tests };
}
