#include "address.h"
#include "client.h"
#include "components.h"
#include "coop/coop_spawn.h"
#include "coop/guest_settings.h"
#include "coop/hide_coop_score.h"
#include "coop/hide_sar_chat.h"
#include "coop/lost_partner.h"
#include "coop/taunt_accepts.h"
#include "engine/client_state.h"
#include "engine/game_client.h"
#include "events.h"
#include "feature_table.h"
#include "fixes_test_support.h"
#include "json.h"
#include "server/portal_player.h"
#include "tests.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace p2sr::tests {
	namespace {
		// SAR's sync lines and its hello are hidden; every other chat line is kept, also one with SAR's bytes later in
		// the text.
		bool test_sar_chat_filter( ) {
			for( const char* hidden :
			     { "&^!$", "&^!%abc", "&^?$\x01\x02", "&^?%0123",
			       "&^@$Yes hello I also have \x07SourceAutoRecord\x07 thank you",
			       "Hello! I have \x07SourceAutoRecord\x07, a plugin mainly used for speedrunning.",
			       "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning.\n",
			       // SAR 1.12.2.2 to 1.12.4: type and payload.
			       "!SAR:srtimer:", "!SAR:srtimer:AB12#00#FF\n", "!SAR:__sync:ready#00", "!SAR:coop-name:Name",
			       // SAR 1.12.5 to 1.13.0-pre3: sender first, blue and orange.
			       "!SAR:b:srtimer:x1#2A", "!SAR:o:nettoast:Split#20time#3A", "!SAR:o:teleport:" } ) {
				if( !sar_chat_line( hidden ) )
					return false;
			}

			for( const char* kept : { "",
			                          "gg",
			                          "&^",
			                          "&^!",
			                          "&^!x",
			                          " &^!$",
			                          "nice &^!$ there",
			                          "lol &^@$",
			                          "Hello! I have SourceAutoRecord",
			                          "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning. me too",
			                          "hello! i have sourceautorecord, a plugin mainly used for speedrunning.",
			                          "!SAR",
			                          "!SAR:",
			                          "!SAR:srtimer",
			                          "!SAR::x",
			                          "!SAR:b:",
			                          "!SAR:b::x",
			                          "!SAR:x:srtimer:1",
			                          "!sar:srtimer:1",
			                          " !SAR:srtimer:1",
			                          "gg !SAR:srtimer:1",
			                          "!SAR:srtimer:nice split",
			                          "!SAR:srtimer:1 2",
			                          "!SAR:srtimer:#4",
			                          "!SAR:srtimer:#4g",
			                          "!SAR:srtimer:#4a",
			                          "!SAR:srtimer:1\n\n",
			                          "!SAR:srtimer:1!",
			                          "!SAR: is a plugin",
			                          "!SAR:Srtimer:1" } ) {
				if( sar_chat_line( kept ) )
					return false;
			}

			return !sar_chat_line( nullptr );
		}

		// adds `length` bytes of a message being packed.
		void append_bytes( std::uint8_t* bytes, std::size_t& size, const char* value, std::size_t length ) {
			std::memcpy( bytes + size, value, length );
			size += length;
		}

		// a SayText2 message as the game packs it: the bytes in little-endian
		// words, read lowest bit first, from any bit of a word.
		bool test_say_text2_text( ) {
			// pack a chat line as the game does.
			const char   text[]{ "&^!$sync" };
			std::uint8_t bytes[ 64 ]{ };
			std::size_t  size{ };

			append_bytes( bytes, size, "\x02\x01", 2 );                           // sender 2, a chat line
			append_bytes( bytes, size, "\x01Portal2_Coloured_Chat_Format", 30 );  // the format, with its zero
			append_bytes( bytes, size, "partner", 8 );                            // the name
			append_bytes( bytes, size, text, sizeof( text ) );                    // the text
			append_bytes( bytes, size, "\0\0", 2 );                               // two empty parameters
			std::uint32_t words[ sizeof( bytes ) / 4 ]{ };
			std::memcpy( words, bytes, sizeof( bytes ) );
			const std::size_t word_count = ( size + 3 ) / 4;

			// from the start, with the first word loaded as the game loads it.
			char         out[ 32 ]{ };
			bit_reader_t reader{ words[ 0 ], 32, words + 1, words + word_count };
			if( !say_text2_text( reader, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 ||
			    !sar_chat_line( out ) )
				return false;

			// the same message 3 bits into a word: the reads cross words.
			std::uint32_t shifted[ sizeof( words ) / 4 + 1 ]{ };

			for( std::size_t index = 0; index < word_count; ++index ) {
				shifted[ index ] |= words[ index ] << 3;
				shifted[ index + 1 ] |= words[ index ] >> 29;
			}

			bit_reader_t late{ shifted[ 0 ] >> 3, 29, shifted + 1, shifted + word_count + 1 };
			if( !say_text2_text( late, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 )
				return false;

			// cut to fit, still a prefix.
			char cut[ 6 ]{ };

			if( !say_text2_text( reader, cut, sizeof( cut ) ) || std::strcmp( cut, "&^!$s" ) != 0 )
				return false;

			// a message that ends inside the text can't be read, so it is shown.
			bit_reader_t ended{ words[ 0 ], 32, words + 1, words + 11 };
			return !say_text2_text( ended, out, sizeof( out ) );
		}

		// the Windows client's two functions.
		bool coop_hud_on_windows( ) {
			// CHudMultiplayerBasicInfo::ShouldDraw, 0x103b2d00.
			static constexpr std::uint8_t should_draw[]{
			    0x8b, 0x0d, 0xcc, 0x9c, 0x9a, 0x10, 0x85, 0xc9, 0x74, 0x28, 0x8b, 0x01, 0x8b, 0x90,
			    0x84, 0x00, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0, 0x74, 0x1a, 0x8b, 0x0d, 0x88, 0xaf,
			    0xa0, 0x10, 0x8b, 0x01, 0x8b, 0x90, 0x0c, 0x01, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0,
			    0x75, 0x06, 0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3, 0x33, 0xc0, 0xc3 };

			// CHudChat::MsgFunc_SayText2, 0x10138000.
			static constexpr std::uint8_t say_text2[]{ 0x55, 0x8b, 0xec, 0x81, 0xec, 0x04, 0x0f, 0x00, 0x00,
			                                           0x53, 0x56, 0x8b, 0x75, 0x08, 0x89, 0x4d, 0xfc, 0x8b,
			                                           0x4e, 0x14, 0x57, 0x83, 0xf9, 0x08, 0x7c, 0x60 };

			return fits_recorded( sdk::CHudMultiplayerBasicInfo::ShouldDraw.signature( ), should_draw ) &&
			       fits_recorded( sdk::CHudChat::MsgFunc_SayText2.signature( ), say_text2 );
		}

		// the same two in client.so.
		bool coop_hud_on_linux( ) {
			// client.so: the ShouldDraw copy at 0xd29eb0 and the 13 bytes after
			// it, and MsgFunc_SayText2 at 0xb294f0.
			static constexpr std::uint8_t linux_should_draw[]{
			    0xa1, 0x30, 0xc4, 0x95, 0x01, 0x85, 0xc0, 0x74, 0x3f, 0x83, 0xec, 0x18, 0x8b, 0x10, 0x50, 0xff, 0x92,
			    0x88, 0x00, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x84, 0xc0, 0x75, 0x0c, 0x31, 0xc0, 0x83, 0xc4, 0x0c, 0xc3,
			    0x8d, 0xb6, 0x00, 0x00, 0x00, 0x00, 0xa1, 0x58, 0xae, 0x8f, 0x01, 0x83, 0xec, 0x0c, 0x8b, 0x10, 0x50,
			    0xff, 0x92, 0x10, 0x01, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x83, 0xf0, 0x01, 0x83, 0xc4, 0x0c, 0xc3, 0x8d,
			    0x74, 0x26, 0x00, 0x90, 0x31, 0xc0, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x90, 0x53, 0x83, 0xec, 0x20 };
			static constexpr std::uint8_t linux_say_text2[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0x1c, 0x1b, 0x00, 0x00, 0x8b, 0x9c, 0x24, 0x34,
			    0x1b, 0x00, 0x00, 0x8b, 0x43, 0x14, 0x8b, 0x53, 0x10, 0x83, 0xf8, 0x07, 0x89, 0x54,
			    0x24, 0x04, 0x0f, 0x8f, 0x6c, 0x01, 0x00, 0x00, 0x8b, 0x73, 0x1c, 0x8b, 0x4b, 0x18 };

			return fits_recorded( sdk::CHudMultiplayerBasicInfo::ShouldDraw.signature( ), linux_should_draw ) &&
			       fits_recorded( sdk::CHudChat::MsgFunc_SayText2.signature( ), linux_say_text2 );
		}

		// the coop score and chat signatures against both clients (docs/re/coop_hud.md); both rows are on by default
		// and allowed in runs.
		bool test_coop_hud( ) {
			if( !( os::linux_build ? coop_hud_on_linux( ) : coop_hud_on_windows( ) ) )
				return false;

			// the two rows.
			for( const feature_t which : { HideCoopScore::which( ), HideSarChat::which( ) } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client )
					return false;
			}

			return true;
		}

		// ---- pace_taunt_accepts -----------------------------------------------

		// the accepts a second of waiting sends after its first one, which goes out at once.
		int accepts_sent( int fps ) {
			constexpr double start{ 1000.0 };

			accept_pace_t pace{ };
			int           sent{ };

			if( !pace.due( start ) )
				return 0;

			for( int frame = 1; frame < fps; ++frame ) {
				if( pace.due( start + static_cast< double >( frame ) / fps ) )
					++sent;
			}

			return sent;
		}

		// at no frame rate do they come near the 40 commands a second the server takes from a player.
		bool test_taunt_accepts( ) {
			for( const int fps : { 30, 60, 300, 999 } ) {
				const int sent = accepts_sent( fps );

				if( sent < 10 || sent > 30 )
					return false;
			}

			return true;
		}

		// ---- keep_guest_settings ----------------------------------------------

		// a server with one guest: its client, the connection that leads to it, and who asks for that.
		struct fake_guest_t {
			static inline sdk::CGameClient      m_client;
			static inline sdk::INetChannelInfo* m_connection{ };  // null while no guest is connected

			static void* __fastcall connection_of( void*, __edx, int client ) {
				return client == 2 ? m_connection : nullptr;
			}

			static void* __fastcall handler( void*, __edx ) {
				return &m_client.message_handler_vmt;
			}
		};

		// engine.dll a9c3aa41: where a new connection starts the count, and where the limit is asked for.
		bool counts_settings_on_windows( ) {
			// clang-format off
			static constexpr std::uint8_t starts[]{
			    0xc7, 0x86, 0xa0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe8, 0x63, 0x64, 0x21, 0x00, 0x83,
			    0xc4, 0x04, 0x85, 0xc0, 0x74, 0x0e, 0x68, 0x10, 0x20, 0x35, 0x10, 0x8b, 0xc8, 0xe8, 0x40, 0x67,
			    0x21, 0x00, 0xeb, 0x02, 0x33, 0xc0, 0x89, 0x86, 0xa4, 0x00, 0x00, 0x00,
			};
			static constexpr std::uint8_t limit[]{
			    0x81, 0xbe, 0xa4, 0x00, 0x00, 0x00, 0xe8, 0x03, 0x00, 0x00, 0x7f, 0x43,
			};
			// clang-format on

			return fits_recorded( sdk::received_settings_checks[ 0 ], starts ) &&
			       fits_recorded( sdk::received_settings_checks[ 1 ], limit );
		}

		// the same two in engine.so 1825b391: 0x3591bd and 0x3583af.
		bool counts_settings_on_linux( ) {
			// clang-format off
			static constexpr std::uint8_t starts[]{
			    0xc7, 0x83, 0xa4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x04, 0x24, 0x24, 0x00, 0x00,
			    0x00, 0xe8, 0x2d, 0x31, 0x26, 0x00, 0x5a, 0x59, 0x68, 0x82, 0x43, 0x74, 0x00, 0x89, 0xc6, 0x50,
			    0xe8, 0x2e, 0x13, 0x26, 0x00, 0x83, 0xc4, 0x10, 0x89, 0xb3, 0xa8, 0x00, 0x00, 0x00,
			};
			static constexpr std::uint8_t limit[]{
			    0x81, 0xbb, 0xa4, 0x00, 0x00, 0x00, 0xe8, 0x03, 0x00, 0x00, 0x7f, 0x4f, 0x8b, 0x45, 0x1c,
			};
			// clang-format on

			return fits_recorded( sdk::received_settings_checks[ 0 ], starts ) &&
			       fits_recorded( sdk::received_settings_checks[ 1 ], limit );
		}

		// an online host's server counts its guest's settings from 0 again at a level; in every other game, and for
		// what isn't the guest's client, nothing is written.
		bool test_guest_settings( ) {
			using guest_t = fake_guest_t;

			// the game: a server, and a connection whose messages the guest's client takes.
			std::vector< void* > server_table( 256 );
			void**               server_object = server_table.data( );
			auto&                server        = reinterpret_cast< sdk::IVEngineServer& >( server_object );
			std::vector< void* > channel_table( 64 );
			void**               channel_object = channel_table.data( );
			auto* const          channel        = reinterpret_cast< sdk::INetChannelInfo* >( &channel_object );

			*( &server.GetPlayerNetInfo ).m_slot = reinterpret_cast< void* >( &guest_t::connection_of );
			*( &channel->GetMsgHandler ).m_slot  = reinterpret_cast< void* >( &guest_t::handler );

			// a guest who has sent as many as the server takes.
			sdk::CGameClient& client = guest_t::m_client;
			client.m_NetChannel      = &channel->channel( );
			client.received_settings = 1001;
			guest_t::m_connection    = channel;

			game_state_t state{ };
			state.m_coop_role = coop_role_t::host;

			// not in split screen, as a guest or alone.
			game_state_t others[ 3 ]{ state, state, state };
			others[ 0 ].m_splitscreen = true;
			others[ 1 ].m_coop_role   = coop_role_t::guest;
			others[ 2 ].m_coop_role   = coop_role_t::none;

			for( const game_state_t& other : others ) {
				if( set_back_guest_settings( other, server ) != 0 || client.received_settings != 1001 )
					return false;
			}

			// not before the guest is there, and not in an object that isn't its client.
			guest_t::m_connection = nullptr;
			if( set_back_guest_settings( state, server ) != 0 )
				return false;

			guest_t::m_connection = channel;
			client.m_NetChannel   = nullptr;
			if( set_back_guest_settings( state, server ) != 0 || client.received_settings != 1001 )
				return false;

			// the online host's guest.
			client.m_NetChannel = &channel->channel( );
			if( set_back_guest_settings( state, server ) != 1001 || client.received_settings != 0 )
				return false;

			// without its place in the engine the fix stays off.
			return os::linux_build ? counts_settings_on_linux( ) : counts_settings_on_windows( );
		}

		// ---- leave_without_partner --------------------------------------------

		// what the guest's connection was told.
		struct fake_connection_t {
			static inline float m_timeout{ };
			static inline bool  m_exactly{ };

			static void __fastcall set_timeout( void*, __edx, float seconds, bool exactly ) {
				m_timeout = seconds;
				m_exactly = exactly;
			}
		};

		// a host goes once its guest is gone. the guest who left the session has the shortest time the engine gives, and
		// one who didn't keeps its own.
		bool test_lost_partner( ) {
			using guest_t = fake_guest_t;

			std::vector< void* > server_table( 256 );
			void**               server_object = server_table.data( );
			auto&                server        = reinterpret_cast< sdk::IVEngineServer& >( server_object );
			std::vector< void* > channel_table( 64 );
			void**               channel_object = channel_table.data( );
			auto* const          channel        = reinterpret_cast< sdk::INetChannelInfo* >( &channel_object );

			*( &server.GetPlayerNetInfo ).m_slot = reinterpret_cast< void* >( &guest_t::connection_of );
			*( &channel->SetTimeout ).m_slot     = reinterpret_cast< void* >( &fake_connection_t::set_timeout );

			game_state_t host{ };
			host.m_coop_role             = coop_role_t::host;
			guest_t::m_connection        = nullptr;
			fake_connection_t::m_timeout = 0.0f;

			// alone from the start, and then with a guest whose line may break off.
			LostPartner lost;
			lost.session_changed( true );
			const bool starts_alone = !lost.left_alone( host, server );
			guest_t::m_connection   = channel;
			const bool stays        = !lost.left_alone( host, server ) && fake_connection_t::m_timeout == 0.0f;

			// it leaves while the next level loads, which the server hears after it.
			lost.session_changed( false );
			game_state_t loading  = host;
			loading.m_loading     = true;
			const bool waits      = !lost.left_alone( loading, server ) && fake_connection_t::m_timeout == 0.0f;
			const bool is_dropped = !lost.left_alone( host, server ) && fake_connection_t::m_timeout == 4.0f &&
			                        !fake_connection_t::m_exactly;

			// another level begins before that time is over, and gives the connection its own.
			fake_connection_t::m_timeout = 300.0f;
			const bool drops_again       = !lost.left_alone( host, server ) && fake_connection_t::m_timeout == 4.0f;

			// and then it is gone, once.
			guest_t::m_connection = nullptr;
			const bool leaves     = lost.left_alone( host, server ) && !lost.left_alone( host, server );

			// the next guest has its own time again, and then the host leaves by itself.
			guest_t::m_connection        = channel;
			fake_connection_t::m_timeout = 65.0f;
			lost.left_alone( host, server );
			const bool   keeps_next = fake_connection_t::m_timeout == 65.0f;
			game_state_t menu       = host;
			menu.m_coop_role        = coop_role_t::none;

			return starts_alone && stays && waits && is_dropped && drops_again && leaves && keeps_next &&
			       !lost.left_alone( menu, server );
		}

		// ---- coop_spawn_fix ---------------------------------------------------

		// orange's respawn think runs on the server's tick plus the lead, however far ahead orange's own clock is: on
		// its own tick it would run 0 to 8 ticks off.
		bool test_coop_spawn_respawn( ) {
			// however far ahead orange's clock is, the respawn lands on the same server tick.
			for( std::int32_t ahead = 0; ahead <= 8; ++ahead ) {
				SpawnPacer   pacer;
				std::int32_t think = 1000 + ahead + 120;  // orange's clock: 2 s after its death
				std::int32_t respawned{ };

				for( std::int32_t tick = 1000; tick < 1200 && !respawned; ++tick ) {
					if( !pacer.tick( tick, sdk::LIFE_RESPAWNABLE, think ) ) {
						// held: the game never runs it on orange's clock.
						if( think != -1 )
							return false;

						continue;
					}

					if( pacer.think_tick( ) != tick + spawn_lead_ticks )
						return false;

					respawned = tick;
					pacer.thought( sdk::LIFE_ALIVE, think );
				}

				if( respawned != 1000 + ahead + 120 - spawn_lead_ticks )
					return false;

				// the drop's first command runs on the respawn's clock, as if
				// the game hadn't paused.
				std::int32_t tick_base = 99999;
				bool         paused    = true;
				if( !pacer.command( true, tick_base, paused ) || tick_base != respawned + spawn_lead_ticks || paused ||
				    pacer.command( false, tick_base, paused ) )
					return false;
			}

			// a think already due runs at once, on the clock of the tick plus
			// the lead; a think the respawn sets again is held again.
			SpawnPacer   pacer;
			std::int32_t think = 50;
			if( !pacer.tick( 100, sdk::LIFE_RESPAWNABLE, think ) || pacer.think_tick( ) != 106 )
				return false;

			think = 300;
			pacer.thought( sdk::LIFE_RESPAWNABLE, think );

			if( think != -1 || pacer.held_think( ) != 300 )
				return false;

			// alive, the partner's own think is left alone.
			think = 400;
			return !pacer.tick( 101, sdk::LIFE_ALIVE, think ) && think == 400 && pacer.held_think( ) == 0;
		}

		// how PhysicsSimulate is told to run the oldest commands only.
		bool test_coop_spawn_simulate( ) {
			const spawn_simulate_t usual = paced_simulate( 1, 1 ), all = paced_simulate( 5, 2 ),
			                       held = paced_simulate( 0, 4 ), late = paced_simulate( -1, 3 ),
			                       one = paced_simulate( 1, 4 ), three = paced_simulate( 3, 5 ),
			                       none = paced_simulate( 0, 0 );

			return !usual.m_hold && usual.m_sim_ticks == 0 && !all.m_hold && all.m_sim_ticks == 0 && held.m_hold &&
			       late.m_hold && !one.m_hold && one.m_sim_ticks == 4 && !three.m_hold && three.m_sim_ticks == 3 &&
			       !none.m_hold && none.m_sim_ticks == 0;
		}

		// what one host drop came to.
		struct spawn_drop_t {
			bool         m_passed{ true };
			std::int32_t m_announced{ };  // the tick the schedule went out
			std::int32_t m_respawned{ };  // the server tick of the respawn
			std::int32_t m_landed{ };     // the server tick of the landing
			std::int32_t m_drop_ticks{ };
			std::int32_t m_first{ };  // the first paced command
		};

		// the server's side of one host drop.
		struct spawn_server_t {
			static constexpr std::int32_t drop_commands{ 72 };

			SpawnPacer   m_pacer;
			spawn_drop_t m_drop;
			std::int32_t m_next_command{ 500 };
			std::int32_t m_tick_base{ 900 };
			std::int32_t m_waiting{ };  // orange's commands not run yet
			std::int32_t m_ran_in_drop{ };

			// alive before: its commands run as they come.
			void run_alive( ) {
				for( std::int32_t tick = 880; tick < 900; ++tick ) {
					std::int32_t think = -1;
					m_pacer.tick( tick, sdk::LIFE_ALIVE, think );
					m_pacer.announce( tick, sdk::LIFE_ALIVE );
					bool paused{ };
					m_drop.m_passed = m_drop.m_passed && m_pacer.command( true, m_tick_base, paused ) &&
					                  !m_pacer.simulate( tick, 1, true ).m_hold;
					m_pacer.ran( tick, m_next_command++, true, ++m_tick_base );
				}
			}

			// how many of the waiting commands this tick runs.
			std::int32_t commands_to_run( std::int32_t tick ) {
				const spawn_simulate_t step = m_pacer.simulate( tick, m_waiting, true );
				if( step.m_hold )
					return 0;

				return step.m_sim_ticks ? m_waiting - ( step.m_sim_ticks - 1 ) : m_waiting;
			}

			// runs them on the respawn's clock, unpaused, until the drop has landed.
			void run_commands( std::int32_t tick, std::int32_t run ) {
				for( ; run > 0; --run, --m_waiting ) {
					bool paused = true;
					if( !m_pacer.command( true, m_tick_base, paused ) || paused ||
					    ( m_ran_in_drop == 0 && m_tick_base != m_drop.m_respawned + spawn_lead_ticks ) )
						m_drop.m_passed = false;

					++m_tick_base;
					const bool landed = ++m_ran_in_drop >= drop_commands;
					if( m_pacer.ran( tick, m_next_command++, landed, m_tick_base ) )
						m_drop.m_landed = tick;
				}
			}
		};

		// one host drop: orange dies, the schedule goes out, its commands come in bursts and the server runs one per
		// tick, earliest first, so the 72 command drop takes 71 server ticks, as measured in game.
		spawn_drop_t run_spawn_drop( const std::int32_t* bursts, std::size_t burst_count ) {
			spawn_server_t server;
			server.run_alive( );

			// dead at tick 900, its respawn set for tick 1010 on its clock.
			std::int32_t think = 1010;
			std::uint8_t life  = sdk::LIFE_RESPAWNABLE;

			for( std::int32_t tick = 900, index = 0; tick < 1200 && !server.m_drop.m_landed; ++tick, ++index ) {
				// the respawn.
				if( server.m_pacer.tick( tick, life, think ) ) {
					life = sdk::LIFE_ALIVE;
					server.m_pacer.thought( life, think );
					server.m_drop.m_respawned = tick;
					server.m_tick_base        = 0;
				}

				// the schedule goes out.
				if( server.m_pacer.announce( tick, life ) ) {
					server.m_pacer.sent( true );
					server.m_drop.m_announced = tick;
					server.m_drop.m_first     = server.m_pacer.schedule( ).m_first_command;
				}

				server.m_waiting += bursts[ static_cast< std::size_t >( index ) % burst_count ];
				const std::int32_t run = server.commands_to_run( tick );

				// held until the start, then one a tick: the buffer from the
				// dead time keeps it fed.
				if( server.m_drop.m_respawned && tick >= server.m_drop.m_respawned && run != 1 )
					server.m_drop.m_passed = false;

				if( !server.m_drop.m_respawned && run != 0 )
					server.m_drop.m_passed = false;

				server.run_commands( tick, run );
			}

			server.m_drop.m_drop_ticks = server.m_pacer.drop_ticks( );
			return server.m_drop;
		}

		// a pause stops the pacing; orange's client is told once.
		bool pause_stops_pacing( ) {
			SpawnPacer   pacer;
			std::int32_t think = -1;
			pacer.tick( 10, sdk::LIFE_ALIVE, think );
			pacer.ran( 10, 40, true, 50 );
			think = 200;
			pacer.tick( 11, sdk::LIFE_RESPAWNABLE, think );

			if( !pacer.announce( 11, sdk::LIFE_RESPAWNABLE ) )
				return false;

			pacer.sent( true );

			if( !pacer.pacing( ) || !pacer.simulate( 12, 3, true ).m_hold || pacer.simulate( 13, 3, false ).m_hold ||
			    pacer.pacing( ) || !pacer.take_stop( ) || pacer.take_stop( ) )
				return false;

			return true;
		}

		// a schedule that didn't go out paces nothing; one too close to the respawn isn't sent; a reset tells orange.
		bool unsent_schedule_paces_nothing( ) {
			SpawnPacer   late;
			std::int32_t think = -1;
			late.tick( 10, sdk::LIFE_ALIVE, think );
			late.ran( 10, 40, true, 50 );
			think = 18;
			late.tick( 11, sdk::LIFE_RESPAWNABLE, think );

			if( late.announce( 11, sdk::LIFE_RESPAWNABLE ) )
				return false;

			think = 200;
			late.tick( 12, sdk::LIFE_RESPAWNABLE, think );

			if( !late.announce( 12, sdk::LIFE_RESPAWNABLE ) )
				return false;

			late.sent( false );

			if( late.pacing( ) || late.simulate( 13, 3, true ).m_hold )
				return false;

			late.announce( 13, sdk::LIFE_RESPAWNABLE );
			late.sent( true );
			late.reset( );

			return !late.pacing( ) && late.held_think( ) == 0 && late.take_stop( );
		}

		bool test_coop_spawn_drop( ) {
			// steady, bursty, and long gaps: orange's connection doesn't matter.
			static constexpr std::int32_t steady[]{ 1 };
			static constexpr std::int32_t bursty[]{ 0, 2, 0, 3, 1, 0, 0, 2 };
			static constexpr std::int32_t gaps[]{ 0, 0, 0, 0, 5, 0, 0, 3 };

			for( const auto& [ bursts, count ] :
			     { std::pair{ steady, std::size( steady ) }, std::pair{ bursty, std::size( bursty ) },
			       std::pair{ gaps, std::size( gaps ) } } ) {
				const spawn_drop_t drop = run_spawn_drop( bursts, count );
				if( !drop.m_passed || drop.m_announced != 900 || drop.m_first != 520 ||
				    drop.m_respawned != 1010 - spawn_lead_ticks || drop.m_drop_ticks != 71 ||
				    drop.m_landed != drop.m_respawned + 71 )
					return false;
			}

			// what stops the pacing, and what never starts it.
			return pause_stops_pacing( ) && unsent_schedule_paces_nothing( );
		}

		// the full update hold: notice, hold, and its ways out.
		bool test_coop_spawn_hold( ) {
			using step_t     = spawn_hold_step_t;
			const bool start = spawn_hold_step( true, 0.25f, false, false, -1.0f, 0.0f ) == step_t::notice &&
			                   spawn_hold_step( true, 0.1f, false, false, -1.0f, 0.0f ) == step_t::none &&
			                   spawn_hold_step( false, 0.5f, false, false, -1.0f, 0.0f ) == step_t::none &&
			                   spawn_hold_step( true, 0.5f, true, false, -1.0f, 0.0f ) == step_t::none;
			const bool notice =
			    spawn_hold_step( true, 0.25f, false, false, 0.0f, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_seconds - 0.01f, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_seconds, 0.0f ) == step_t::hold &&
			    spawn_hold_step( false, 0.25f, false, false, 0.05f, 0.0f ) == step_t::release &&
			    spawn_hold_step( true, 0.25f, true, false, 0.05f, 0.0f ) == step_t::release;
			const bool hold = spawn_hold_step( true, 0.25f, true, true, 0.1f, 1.0f ) == step_t::none &&
			                  spawn_hold_step( false, 0.25f, true, true, 0.1f, 1.0f ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, true, true, 0.1f, spawn_hold_seconds ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, false, true, 0.1f, 1.0f ) == step_t::release;

			return start && notice && hold;
		}

		// orange's client: the acknowledged command follows the schedule.
		bool test_coop_spawn_prediction( ) {
			const spawn_schedule_t schedule{ 501, 2000 };
			if( scheduled_command( schedule, 1990 ) != 500 || scheduled_command( schedule, 2000 ) != 501 ||
			    scheduled_command( schedule, 2010 ) != 511 || schedule_over( schedule, 2000 + spawn_pace_ticks - 1 ) ||
			    !schedule_over( schedule, 2000 + spawn_pace_ticks ) )
				return false;

			// held commands aren't acknowledged; never below the last snapshot's.
			std::int32_t ack = 510;
			if( !correct_acknowledged( schedule, 1999, 495, ack ) || ack != 500 )
				return false;

			ack = 510;
			if( !correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			// on schedule, or late commands that ran at once: nothing changes.
			ack = 511;
			if( correct_acknowledged( schedule, 2010, 509, ack ) || ack != 511 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 2010, 504, ack ) || ack != 505 )
				return false;

			// the schedule is over.
			ack = 900;
			if( correct_acknowledged( schedule, 2000 + spawn_pace_ticks, 495, ack ) || ack != 900 )
				return false;

			char line[ 32 ];
			return format_spawn_schedule( schedule, line, sizeof( line ) ) &&
			       std::strcmp( line, "schedule 501 2000" ) == 0 && !format_spawn_schedule( schedule, line, 8 );
		}

		// outside the game nothing is installed, taken or counted.
		bool coop_spawn_stays_out( ) {
			Client     client;
			CoopSpawn& fix = client.get< CoopSpawn >( );
			client.components( ).install( stage_t::first_frame );
			const char* const words[]{ "schedule", "501", "2000" };

			// it doesn't go in, and no line is taken.
			if( fix.works( ) || fix.receive( 3, words ) )
				return false;

			// a frame counts nothing.
			game_state_t state{ };
			state.m_coop_role = coop_role_t::host;
			client.events( ).dispatch( frame_event_t{ 0, 0.016f, &state } );

			const bool counted = fix.detail( ).find( "0 respawns" ) == std::string::npos;
			client.components( ).remove( stage_t::first_frame );

			return !counted;
		}

		// CL_PreprocessEntities reads the client state's fields where we do.
		template < std::size_t size >
		bool client_state_holds( const std::uint8_t ( &acks )[ size ] ) {
			using state_t                = sdk::CClientState;
			const found_signature_t code = find_recorded( sdk::GetBaseLocalClient.signature( ), acks );

			return code.mark( 1 ).value< std::uint32_t >( ) == offsetof( state_t, command_ack ) &&
			       code.mark( 2 ).value< std::uint32_t >( ) == offsetof( state_t, last_command_ack ) &&
			       code.mark( 3 ).value< std::uint32_t >( ) == offsetof( state_t, m_nServerTick );
		}

		// server.dll and engine.dll.
		bool coop_spawn_on_windows( ) {
			// server.dll deb9fc30: CPortal_Player's constructor up to its
			// vtable (0x10670b2c) and next field store.
			static constexpr std::uint8_t constructor[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8,
			                                             0x72, 0xf9, 0xff, 0xff, 0xc7, 0x86, 0x58, 0x13, 0x00, 0x00,
			                                             0xa8, 0xe8, 0x66, 0x10, 0xc7, 0x06, 0x2c, 0x0b, 0x67, 0x10,
			                                             0xc7, 0x86, 0x20, 0x12, 0x00, 0x00, 0x1c, 0x0b, 0x67, 0x10 };

			// engine.dll 49ac3268: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t acks[]{
			    0xe8, 0x04, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xf9, 0xc1, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xec, 0xc1, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0xe1, 0xc1, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x0d, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x19, 0x57, 0xe8, 0xcd, 0xc1, 0x00, 0x00 };

			// the same in engine.dll a9c3aa41, build 27196539: the
			// prediction comes through edx, not ecx.
			static constexpr std::uint8_t new_acks[]{
			    0xe8, 0xb9, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xae, 0xc2, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xa1, 0xc2, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0x96, 0xc2, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x15, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x1a, 0x57, 0xe8, 0x82, 0xc2, 0x00, 0x00 };
			return find_recorded( sdk::CPortal_Player::vmt.signature( ), constructor ).m_address ==
			           Address{ 0x10670b2cu } &&
			       client_state_holds( acks ) && client_state_holds( new_acks );
		}

		// server.so and engine.so.
		bool coop_spawn_on_linux( ) {
			// server.so cf5326a7: CPortal_Player's constructor storing its
			// vtable (0xde3b10) and three base vtables.
			static constexpr std::uint8_t linux_constructor[]{
			    0x8b, 0x45, 0x08, 0x83, 0xec, 0x0c, 0xc7, 0x00, 0x10, 0x3b, 0xde, 0x00, 0x05, 0xdc, 0x13, 0x00, 0x00,
			    0xc7, 0x80, 0x5c, 0xfe, 0xff, 0xff, 0x84, 0x43, 0xde, 0x00, 0xc7, 0x80, 0x84, 0xfe, 0xff, 0xff, 0x98,
			    0x43, 0xde, 0x00, 0xc7, 0x80, 0x8c, 0xfe, 0xff, 0xff, 0xb8, 0x43, 0xde, 0x00, 0xc7, 0x40, 0x94 };

			// engine.so 3bdd4bf7: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t linux_acks[]{
			    0xe8, 0x71, 0x09, 0x01, 0x00, 0x8b, 0x98, 0xf0, 0x49, 0x00, 0x00, 0xe8, 0x66, 0x09,
			    0x01, 0x00, 0x2b, 0x98, 0xe8, 0x49, 0x00, 0x00, 0xe8, 0x5b, 0x09, 0x01, 0x00, 0x8b,
			    0xb0, 0xb8, 0x00, 0x00, 0x00, 0xe8, 0x50, 0x09, 0x01, 0x00, 0x8b, 0x3d, 0xf4, 0xa8,
			    0xa8, 0x00, 0x2b, 0xb0, 0xec, 0x49, 0x00, 0x00, 0x8b, 0x07, 0x8b, 0x68, 0x14 };
			return find_recorded( sdk::CPortal_Player::vmt.signature( ), linux_constructor ).m_address ==
			           Address{ 0xde3b10u } &&
			       client_state_holds( linux_acks );
		}

		// outside the game it installs nothing and takes no line; the signatures match the recorded bytes of the OS's
		// binaries.
		bool test_coop_spawn_install( ) {
			if( !coop_spawn_stays_out( ) )
				return false;

			return os::linux_build ? coop_spawn_on_linux( ) : coop_spawn_on_windows( );
		}

		constexpr test_t tests[]{
		    { "fixes_sar_chat_filter", test_sar_chat_filter },
		    { "fixes_say_text2_text", test_say_text2_text },
		    { "fixes_coop_hud", test_coop_hud },
		    { "fixes_coop_taunt_accepts", test_taunt_accepts },
		    { "fixes_coop_guest_settings", test_guest_settings },
		    { "fixes_coop_lost_partner", test_lost_partner },
		    { "fixes_coop_spawn_respawn", test_coop_spawn_respawn },
		    { "fixes_coop_spawn_simulate", test_coop_spawn_simulate },
		    { "fixes_coop_spawn_drop", test_coop_spawn_drop },
		    { "fixes_coop_spawn_hold", test_coop_spawn_hold },
		    { "fixes_coop_spawn_prediction", test_coop_spawn_prediction },
		    { "fixes_coop_spawn_install", test_coop_spawn_install },
		};
	}

	const add_tests_t add{ tests };
}
