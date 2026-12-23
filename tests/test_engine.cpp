#include "tests.h"
#include "abi.h"
#include "aliases.h"
#include "bridge/bridge_logic.h"
#include "console_commands.h"
#include "bridge/coop_logic.h"
#include "detour.h"
#include "engine_signatures.h"
#include "fake_command.h"
#include "functor.h"
#include "savestates/arena.h"
#include "assets/mixgroup_mute.h"
#include "mod_console.h"
#include "bridge/save_redirect.h"
#include "steam_user.h"
#include "text.h"
#include "world/world_draw.h"
#include "game_profile.h"
#include "os.h"
#include "pattern.h"
#include "tier1.h"
#include "vmt.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace p2sr::tests {
	namespace {
		// the interface slots and console ABI other areas rely on, and a base
		// game profile whose signatures parse. a null field is unavailable on
		// this OS, so only filled fields are checked.
		bool test_interface_abi_contract( ) {
			static_assert( sdk::IVEngineClient::get_screen_size_slot == 5 );
			static_assert( sdk::IVEngineClient::get_max_clients_slot == 20 );
			static_assert( sdk::IEngineVGui::paint_slot == 14 );
			static_assert( sdk::ISurface::get_font_tall_slot == 72 );
			static_assert( sdk::ISurface::get_kerned_char_width_slot == 147 );
			static_assert( sdk::ISurface::draw_colored_text_slot == 160 );
			static_assert( sdk::ICvar::register_con_command_slot == 9 );
			static_assert( sdk::ICvar::unregister_con_command_slot == 10 );
			static_assert( sdk::ICvar::find_command_base_slot == 13 );
			static_assert( sdk::ICvar::install_global_change_callback_slot == 19 );
			static_assert( sdk::ICvar::remove_global_change_callback_slot == 20 );
			static_assert( sizeof( UtlLinkedListElem_t< int > ) == 8 );

			// the profile has every part and a name.
			const auto& portal2 = game::portal2( );
			if( !portal2.name || !portal2.name[ 0 ] || !portal2.engine || !portal2.platform || !portal2.fixes ||
			    !portal2.frontend )
				return false;

			// no module name is filled but empty.
			const game::engine_signatures_t& engine = *portal2.engine;
			const char* const                names[]{
                engine.engine_module,          engine.input_system_module, engine.client_module,
                engine.material_system_module, engine.surface_module,      engine.vgui_module,
                engine.shader_api_module,      engine.dxvk_d3d9_module,    engine.vulkan_module,
                engine.vstdlib_module,         engine.tier0_module,        engine.con_color_msg_export };
			for( const char* name : names ) {
				if( name && !name[ 0 ] )
					return false;
			}

			// the client path uses '/' on every OS; os/ converts.
			if( engine.client_path && ( !engine.client_path[ 0 ] || std::strchr( engine.client_path, '\\' ) ) )
				return false;

			return !engine.dxvk_device || !pattern::parse( engine.dxvk_device ).empty( );
		}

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

			value.fieldType = sdk::fieldtype_t::string_type;
			value.iszVal    = "!player";
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "!player" ) != 0 )
				return false;

			value.iszVal = nullptr;
			format_variant( value, text, sizeof( text ) );

			if( text[ 0 ] )
				return false;

			value.fieldType = sdk::fieldtype_t::float_type;
			value.flVal     = 0.5f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "0.5" ) != 0 )
				return false;

			value.fieldType = sdk::fieldtype_t::integer_type;
			value.iVal      = -3;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "-3" ) != 0 )
				return false;

			value.fieldType   = sdk::fieldtype_t::vector_type;
			value.vecVal[ 0 ] = 1.0f;
			value.vecVal[ 1 ] = 2.5f;
			value.vecVal[ 2 ] = -4.0f;
			format_variant( value, text, sizeof( text ) );

			if( std::strcmp( text, "1 2.5 -4" ) != 0 )
				return false;

			value.fieldType = sdk::fieldtype_t::void_type;
			format_variant( value, text, sizeof( text ) );

			return text[ 0 ] == '\0';
		}

		// detour a hand-written cdecl add( a, b ) and check that the
		// replacement runs, the trampoline still adds, and remove restores it.
		using add_fn_t = int( P2SR_CDECL* )( int, int );
		add_fn_t g_add_original{ };

		int P2SR_CDECL detoured_add( int a, int b ) {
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
			std::uint8_t        info[ player_info_size ]{ };
			std::memcpy( info + player_info_friends_id, &account, sizeof( account ) );

			// universe 1, individual (type 1), desktop instance 1.
			const std::uint64_t desktop = 0x0110000100000000ull | account;
			if( individual_steam_id( desktop ) != 76561197972611406ull ||
			    individual_steam_id( desktop ) != steam_id_from_player_info( info ) )
				return false;

			// another instance is the same account.
			if( individual_steam_id( 0x0110000000000000ull | account ) != 76561197972611406ull )
				return false;

			// no account, another account type and another universe give 0.
			const std::uint64_t anonymous_server = 0x0140000000000000ull | account;  // type 4
			const std::uint64_t beta_universe    = 0x0210000100000000ull | account;  // universe 2

			return individual_steam_id( 0 ) == 0 && individual_steam_id( 0x0110000100000000ull ) == 0 &&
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

			void* P2SR_CDECL steam_user( ) {
				++users_given;
				return user;
			}

			std::uint64_t P2SR_CDECL steam_id( void* asked ) {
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
			const std::uint64_t signed_in       = 0x0110000100000000ull | 12345678u;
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
			char command[ 128 ];

			if( !play_demo_command( "C:/Users/a b/p2sr/demos/run.dem", command, sizeof( command ) ) ||
			    std::strcmp( command, "playdemo \"C:/Users/a b/p2sr/demos/run.dem\"" ) != 0 )
				return false;

			// a name with another dot keeps its .dem, or playdemo would take ".83" as the extension.
			if( !play_demo_command( "C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem", command,
			                        sizeof( command ) ) ||
			    std::strcmp( command, "playdemo \"C:/p2sr/demos/sp_a1_intro3_20261201-002053_2.83.dem\"" ) != 0 )
				return false;

			if( !play_demo_command( "/home/a/.local/share/p2sr-client/demos/RUN.DEM", command, sizeof( command ) ) )
				return false;

			// bad names, no name and a buffer too small.
			char tiny[ 8 ];

			for( const char* bad : { "", ".dem", "run.txt", "run", "a;quit.dem", "a\"b.dem", "a\nb.dem" } ) {
				if( play_demo_command( bad, command, sizeof( command ) ) )
					return false;
			}

			return !play_demo_command( nullptr, command, sizeof( command ) ) &&
			       !play_demo_command( "long_name.dem", tiny, sizeof( tiny ) );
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
			std::uint8_t        info[ player_info_size ]{ };
			const std::uint32_t account = 12345678;
			std::memcpy( info + player_info_friends_id, &account, sizeof( account ) );

			if( steam_id_from_player_info( info ) != 76561197972611406ull || steam_id_from_player_info( nullptr ) != 0 )
				return false;

			// no account, no id.
			std::uint8_t empty[ player_info_size ]{ };

			if( steam_id_from_player_info( empty ) != 0 )
				return false;

			return check_play_demo_command( ) && check_second_player_name( );
		}

		void set_config_word( std::uint8_t* config, std::size_t offset, std::uint32_t value ) {
			std::memcpy( config + offset, &value, sizeof( value ) );
		}

		// the video mode from a material system config: the size at 0 and 4,
		// windowed (bit 0) and no border (bit 17) in the flags at 0x34.
		bool test_video_mode_from_config( ) {
			alignas( 4 ) std::uint8_t config[ 0x64 ]{ };
			const auto&               view = *reinterpret_cast< const sdk::MaterialSystem_Config_t* >( config );

			std::int32_t width{ };
			std::int32_t height{ };
			bool         windowed{ };
			bool         borderless{ };

			// an empty config has no size.
			if( video_mode_from_config( view, width, height, windowed, borderless ) )
				return false;

			// a fullscreen 1280 by 720.
			set_config_word( config, sdk::MaterialSystem_Config_t::width_offset, 1280 );
			set_config_word( config, sdk::MaterialSystem_Config_t::height_offset, 720 );
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x10 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || width != 1280 ||
			    height != 720 || windowed || borderless )
				return false;

			// windowed, then without a border.
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x11 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || borderless )
				return false;

			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x20011 );

			if( !video_mode_from_config( view, width, height, windowed, borderless ) || !windowed || !borderless )
				return false;

			// fullscreen keeps a no-border flag from before; it means nothing there.
			set_config_word( config, sdk::MaterialSystem_Config_t::flags_offset, 0x20010 );
			return video_mode_from_config( view, width, height, windowed, borderless ) && !windowed && !borderless;
		}

		// a stand-in for the engine's ICvar: slots 9, 10 and 13 (RegisterConCommand,
		// UnregisterConCommand, FindCommandBase) over a list, and listdemo, whose
		// command VMT the registry borrows.
		struct fake_cvar_t {
			void**                                       m_vmt;
			static inline std::vector< ConCommandBase* > registered;
			static inline ConCommandBase                 listdemo{ "listdemo", "", 0 };
			static inline void*                          fake_vmt[ 1 ]{ };

			static void P2SR_THISCALL_HOOK Register( void* P2SR_EDX, void* command ) {
				registered.push_back( static_cast< ConCommandBase* >( command ) );
			}

			static void P2SR_THISCALL_HOOK Unregister( void* P2SR_EDX, void* command ) {
				registered.erase( std::remove( registered.begin( ), registered.end( ), command ), registered.end( ) );
			}

			static void* P2SR_THISCALL_HOOK Find( void* P2SR_EDX, const char* name ) {
				if( std::strcmp( name, "listdemo" ) == 0 )
					return &listdemo;

				for( ConCommandBase* command : registered ) {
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
			       fake_cvar_t::registered.size( ) == 2;
		}

		// the engine runs both, the API reads and sets the cvar, and the command is removed by name.
		bool use_mod_entries( EngineModConsole& console, const mod_calls_t& calls ) {
			// the engine calls the command's callback with its arguments.
			const fake_command_t hello{ "mymod_hello", "world" };
			static_cast< ConCommand* >( fake_cvar_t::registered[ 0 ] )->m_fnCommandCallback( hello.command( ) );

			if( !( calls.m_calls == 1 && calls.m_count == 2 && calls.m_second == "world" ) )
				return false;

			// the cvar's command sets it; the API reads and sets it too.
			const fake_command_t speed{ "mymod_speed", "5" };
			static_cast< ConCommand* >( fake_cvar_t::registered[ 1 ] )->m_fnCommandCallback( speed.command( ) );

			if( !( console.cvar_text( "mymod_speed" ) && std::strcmp( console.cvar_text( "mymod_speed" ), "5" ) == 0 &&
			       console.set_cvar_text( "mymod_speed", "7" ) &&
			       std::strcmp( console.cvar_text( "MYMOD_SPEED" ), "7" ) == 0 && !console.cvar_text( "mymod_hello" ) &&
			       !console.set_cvar_text( "nothing", "1" ) ) )
				return false;

			console.remove_command( "mymod_hello" );

			return fake_cvar_t::registered.size( ) == 1;
		}

		// a mod's command and cvar go through the registry and come out by
		// name; duplicates and engine names are refused; removing unregisters.
		bool test_mod_console( ) {
			// a fake engine console with listdemo.
			void* table[ 14 ]{ };
			table[ 9 ]                  = reinterpret_cast< void* >( &fake_cvar_t::Register );
			table[ 10 ]                 = reinterpret_cast< void* >( &fake_cvar_t::Unregister );
			table[ 13 ]                 = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::listdemo.m_vmt = fake_cvar_t::fake_vmt;
			fake_cvar_t::registered.clear( );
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
			passed = passed && fake_cvar_t::registered.empty( );
			registry.disconnect( );

			return passed;
		}

		// a missing game command leaves the wrap out, so its event stays off.
		bool test_command_wrap_missing( ) {
			// an engine that has only listdemo.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &fake_cvar_t::Find );
			fake_cvar_t::registered.clear( );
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

		// the redirect's slots: known on Windows (docs/re/practice.md), and
		// all of them or none on an OS.
		bool test_save_redirect_slots( ) {
			const game::engine_signatures_t& engine = *game::portal2( ).engine;

			// without the first slot the OS has none of them.
			if( !engine.file_system_open_ex_slot )
				return !engine.file_system_remove_file_slot && !engine.file_system_rename_file_slot &&
				       !engine.file_system_async_write_slot && !engine.base_file_system_size_slot &&
				       !engine.base_file_system_file_exists_slot;

			// the file system's four slots are all different.
			const std::size_t own[]{ engine.file_system_open_ex_slot, engine.file_system_remove_file_slot,
			                         engine.file_system_rename_file_slot, engine.file_system_async_write_slot };
			for( std::size_t first = 0; first < 4; ++first ) {
				for( std::size_t second = first + 1; second < 4; ++second ) {
					if( own[ first ] == own[ second ] )
						return false;
				}
			}

			// and the base file system's are filled in.
			return engine.file_system_base_offset == 4 &&
			       engine.base_file_system_size_slot != engine.base_file_system_file_exists_slot &&
			       engine.base_file_system_size_slot && engine.base_file_system_file_exists_slot &&
			       engine.file_system_module;
		}

		// dialogue_mute: the mixer signatures match the functions
		// they name in each OS's build (docs/re/dialogue_mute.md), and their
		// detours move whole, position-free instructions.
		bool test_mixgroup_mute_signatures( ) {
			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
			const auto matches = []( const char* signature, const std::uint8_t* bytes, std::size_t size ) {
				return signature && pattern::find( Address( bytes ), size, pattern::parse( signature ) )
				                            .as< const std::uint8_t* >( ) == bytes;
			};

			// engine.dll: MIX_PaintChannels' list paint 0x100313c0, the duck
			// update 0x100333c0 and S_GetMixGroupIndex 0x10033be0.
			static constexpr std::uint8_t windows_mix[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x10, 0xb8, 0x44, 0xac, 0x00,
			                                             0x00, 0x99, 0xf7, 0x7d, 0x1c, 0x8b, 0x4d, 0x0c, 0x2b, 0x0d,
			                                             0xe8, 0xf1, 0x44, 0x10, 0x56, 0x8b, 0x75, 0x10, 0x1b, 0x35,
			                                             0xec, 0xf1, 0x44, 0x10, 0x99, 0x52, 0x50, 0x56, 0x51, 0xe8 };
			static constexpr std::uint8_t windows_duck[]{ 0x55, 0x8b, 0xec, 0xa1, 0x4c, 0xd8, 0x4c, 0x10, 0x81, 0xec,
			                                              0x98, 0x01, 0x00, 0x00, 0x83, 0x78, 0x30, 0x00, 0x0f, 0x85 };
			static constexpr std::uint8_t windows_index[]{ 0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x56,
			                                               0xe8, 0x13, 0xee, 0xff, 0xff, 0x83, 0xc4, 0x04,
			                                               0x83, 0xf8, 0x7f, 0x76, 0x12, 0x56, 0x68 };

			// engine.so: 0x2fd100, 0x300a20 and 0x301ba0.
			static constexpr std::uint8_t linux_mix[]{
			    0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x2c, 0xa1, 0xb8, 0x91, 0xc7, 0x00, 0xf3, 0x0f,
			    0x7e, 0x45, 0x0c, 0x89, 0x45, 0xcc, 0x85, 0xc0, 0x0f, 0x85, 0x9a, 0x03, 0x00, 0x00, 0xf3, 0x0f,
			    0x7e, 0x0d, 0x10, 0x0a, 0x9f, 0x00, 0xb8, 0x44, 0xac, 0x00, 0x00, 0x99, 0xf7, 0x7d, 0x1c };
			static constexpr std::uint8_t linux_duck[]{ 0xa1, 0xbc, 0x84, 0xa3, 0x00, 0x8b, 0x40, 0x30, 0x85,
			                                            0xc0, 0x0f, 0x85, 0x56, 0x03, 0x00, 0x00, 0x55, 0x57,
			                                            0x56, 0x53, 0x81, 0xec, 0xb8, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t linux_index[]{ 0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53,
			                                             0xe8, 0x82, 0xff, 0xff, 0xff, 0x83, 0xc4, 0x10, 0x83,
			                                             0xf8, 0x7f, 0x77, 0x05, 0x83, 0xc4, 0x08, 0x5b, 0xc3 };

			// every signature finds its own build's bytes, with its prologue length and the call the xref points at.
			const bool on_windows = matches( engine.sound_mix_channels, windows_mix, sizeof( windows_mix ) ) &&
			                        engine.sound_mix_channels_prologue == 6 &&
			                        matches( engine.sound_duck_update, windows_duck, sizeof( windows_duck ) ) &&
			                        engine.sound_duck_update_prologue == 8 &&
			                        matches( engine.sound_mixgroup_index, windows_index, sizeof( windows_index ) ) &&
			                        windows_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;
			const bool on_linux = matches( engine.sound_mix_channels, linux_mix, sizeof( linux_mix ) ) &&
			                      engine.sound_mix_channels_prologue == 9 &&
			                      matches( engine.sound_duck_update, linux_duck, sizeof( linux_duck ) ) &&
			                      engine.sound_duck_update_prologue == 8 &&
			                      matches( engine.sound_mixgroup_index, linux_index, sizeof( linux_index ) ) &&
			                      linux_index[ engine.xref_sound_mixgroup_index_find ] == 0xe8;

			// the channel layout is the same on both: 24 volumes at 0x18, 8
			// mix group ids at 0xbc, the summed volume at 0xe0.
			return on_windows != on_linux && engine.channel_volumes == 0x18 &&
			       engine.channel_volume_count == SilencedChannels::max_values && engine.channel_mixgroups == 0xbc &&
			       engine.channel_mixgroup_count == 8 && engine.channel_duck_volume == 0xe0;
		}

		// the set of mix group ids: only 0 to 127, and empty again when cleared.
		bool test_mixgroup_set( ) {
			MixgroupSet set;

			// a new set is empty, and ids outside 0 to 127 stay out.
			if( !set.empty( ) )
				return false;

			set.add( -1 );
			set.add( 128 );

			if( !set.empty( ) )
				return false;

			// ids at the ends and across the 32-bit words.
			set.add( 0 );
			set.add( 31 );
			set.add( 32 );
			set.add( 127 );

			// only those are in it.
			if( set.empty( ) || !set.contains( 0 ) || !set.contains( 31 ) || !set.contains( 32 ) ||
			    !set.contains( 127 ) || set.contains( 1 ) || set.contains( 33 ) || set.contains( -1 ) ||
			    set.contains( 128 ) )
				return false;

			// cleared, it is empty again.
			set.clear( );
			return set.empty( ) && !set.contains( 0 );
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
			char        both_text[]  = "+jump; +use\n";
			char        loop_text[]  = "loop; +duck\n";
			char        quote_text[] = "say \"a;b\"; outer\n";
			char        outer_text[] = "+both\n";
			cmdalias_t  both{ nullptr, "+both", both_text };
			cmdalias_t  loop{ &both, "loop", loop_text };
			cmdalias_t  quote{ &loop, "Quote", quote_text };
			cmdalias_t  outer{ &quote, "outer", outer_text };
			cmdalias_t* head{ &outer };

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

		// one of a channel's volumes.
		float channel_volume( const std::uint8_t* channel, const channel_layout_t& layout, std::size_t which ) {
			float value;
			std::memcpy( &value, channel + layout.m_volumes + which * sizeof( float ), sizeof( value ) );

			return value;
		}

		// four channels in two group slots each, the second one its own index; the first volume tells them apart.
		void fill_channels( std::uint8_t* channels, const channel_layout_t& layout, const int* sounds,
		                    std::size_t count ) {
			for( std::size_t index = 0; index < count; ++index ) {
				std::uint8_t* const channel = channels + index * layout.m_size;
				const void*         sfx     = &sounds[ index ];
				const std::int32_t  groups[]{ -1, static_cast< std::int32_t >( index ) };
				const float         volumes[]{ 1.0f + index, 2.0f, 3.0f };

				std::memcpy( channel + layout.m_sfx, &sfx, sizeof( sfx ) );
				std::memcpy( channel + layout.m_mixgroups, groups, sizeof( groups ) );
				std::memcpy( channel + layout.m_volumes, volumes, sizeof( volumes ) );
			}
		}

		constexpr std::size_t channel_size{ 0x40 };
		constexpr std::size_t channel_count{ 4 };

		// four small channels: three volumes, two mix group ids.
		channel_layout_t small_channel_layout( ) {
			channel_layout_t layout{ };
			layout.m_size           = channel_size;
			layout.m_sfx            = 0x0;
			layout.m_volumes        = 0x10;
			layout.m_volume_count   = 3;
			layout.m_mixgroups      = 0x20;
			layout.m_mixgroup_count = 2;
			layout.m_duck_volume    = 0x30;

			return layout;
		}

		// a muted group's channels are zeroed for one call and then restored; others, free and out of range ones are
		// left alone.
		bool test_silenced_channels( ) {
			const channel_layout_t layout = small_channel_layout( );

			alignas( 8 ) std::uint8_t channels[ channel_size * channel_count ]{ };
			int                       sounds[ channel_count ]{ };
			fill_channels( channels, layout, sounds, channel_count );

			std::uint8_t* const first  = channels;
			std::uint8_t* const second = channels + channel_size;
			std::uint8_t* const third  = channels + 2 * channel_size;
			std::uint8_t* const fourth = channels + 3 * channel_size;

			// channel 3 is free (no sound) though in a muted group.
			const void* none = nullptr;
			std::memcpy( fourth + layout.m_sfx, &none, sizeof( none ) );

			// groups 1 and 3 are muted: only channel 1 of the first three is in one.
			MixgroupSet muted;
			muted.add( 1 );
			muted.add( 3 );

			if( !channel_in_groups( second, layout, muted ) || channel_in_groups( first, layout, muted ) ||
			    channel_in_groups( third, layout, muted ) )
				return false;

			// silence a list with an empty and an out of range entry in it: only channel 1 counts.
			const std::int16_t   indices[]{ 0, 1, 2, 3, -1, 9 };
			const channel_list_t list{ channels, channel_count, indices, 6 };
			SilencedChannels     silenced;

			if( silenced.silence( list, layout, muted, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			// all its volumes are zero, the others keep theirs.
			if( channel_volume( second, layout, 0 ) != 0.0f || channel_volume( second, layout, 1 ) != 0.0f ||
			    channel_volume( second, layout, 2 ) != 0.0f || channel_volume( first, layout, 0 ) != 1.0f ||
			    channel_volume( third, layout, 0 ) != 3.0f )
				return false;

			// restoring brings them back.
			silenced.restore( layout );

			if( channel_volume( second, layout, 0 ) != 2.0f || channel_volume( second, layout, 1 ) != 2.0f ||
			    channel_volume( second, layout, 2 ) != 3.0f )
				return false;

			// the engine frees channel 1 during the call: its zeroes stay.
			if( silenced.silence( list, layout, muted, layout.m_volumes, layout.m_volume_count ) != 1 )
				return false;

			std::memcpy( second + layout.m_sfx, &none, sizeof( none ) );
			silenced.restore( layout );

			if( channel_volume( second, layout, 0 ) != 0.0f )
				return false;

			// nothing muted, or no list: nothing silenced.
			const channel_list_t unlisted{ channels, channel_count, nullptr, 6 };

			return silenced.silence( list, layout, MixgroupSet{ }, layout.m_volumes, layout.m_volume_count ) == 0 &&
			       silenced.silence( unlisted, layout, muted, layout.m_volumes, layout.m_volume_count ) == 0;
		}

		// a command's completion: the first word of each of its choices that starts with what is typed.
		bool test_completion_lines( ) {
			constexpr const char* words{ "edit|zone [name]|pick <n>|<n>|view <0|1>|energy" };

			// every choice but the one the player makes up.
			char            all[ ConCommand::completion_max_items ][ ConCommand::completion_item_length ]{ };
			CompletionLines every{ " p2sr_trigger ", all };
			every.offer_choices( words );

			const bool listed = every.count( ) == 5 && std::strcmp( all[ 0 ], "p2sr_trigger edit" ) == 0 &&
			                    std::strcmp( all[ 1 ], "p2sr_trigger zone" ) == 0 &&
			                    std::strcmp( all[ 3 ], "p2sr_trigger view" ) == 0;

			// those that start with it, in any case; none once a word is whole.
			char            some[ ConCommand::completion_max_items ][ ConCommand::completion_item_length ]{ };
			CompletionLines typed{ "p2sr_trigger E", some };
			typed.offer_choices( words );

			CompletionLines whole{ "p2sr_trigger pick 2", all };
			whole.offer_choices( words );

			return listed && typed.count( ) == 2 && std::strcmp( some[ 1 ], "p2sr_trigger energy" ) == 0 &&
			       whole.count( ) == 0;
		}

		constexpr test_t tests[]{
		    { "interface_abi", test_interface_abi_contract },
		    { "save_redirect_names", test_save_redirect_names },
		    { "save_redirect_slots", test_save_redirect_slots },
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
		    { "mixgroup_mute_signatures", test_mixgroup_mute_signatures },
		    { "mixgroup_set", test_mixgroup_set },
		    { "silenced_channels", test_silenced_channels },
		    { "aliases", test_aliases },
		};
	}

	test_table_t engine_tests( ) noexcept {
		return make_table( tests );
	}
}
