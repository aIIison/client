#include "callback.h"
#include "community_coop_hold.h"
#include "coop/coop_lobby_screen.h"
#include "coop/lobby_workshop.h"
#include "coop_lobby_test_support.h"
#include "key_values.h"
#include "match_lobby.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "workshop/item_query.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

// a workshop map in the coop lobby: the texts for the game, and both players' way to the start.
namespace p2sr::tests {
	namespace {
		constexpr const char*   map_name{ "workshop/913549347290553590/be_coop_triple_laser" };
		constexpr std::uint64_t map_file{ 913549347290553590ull };
		constexpr std::uint64_t map_item{ 156180ull };

		// the client behind the lobby's workshop part: what is on this PC, what Steam says, and what was sent.
		struct client_t {
			std::string          m_here;
			workshop::map_t      m_known;
			workshop::item_t     m_item;
			workshop::download_t m_download{ };
			bool                 m_usable{ true };
			bool                 m_answers{ true };
			bool                 m_downloads{ true };
			std::string          m_log;

			std::string take( ) {
				std::string log;
				log.swap( m_log );

				return log;
			}

			// -- the actions --

			bool usable( ) const {
				return m_usable;
			}

			std::string file( std::uint64_t ) const {
				return m_here;
			}

			workshop::map_t known( const char* ) const {
				return m_known;
			}

			void ask( std::uint64_t item ) {
				m_log += "ask:" + std::to_string( item ) + " ";
			}

			const workshop::item_t* answer( float ) const {
				return m_answers ? &m_item : nullptr;
			}

			bool download( const workshop::map_t& map ) {
				m_log += "get:" + std::to_string( map.m_id ) + " ";
				return m_downloads;
			}

			void cancel( ) {
				m_log += "cancel ";
			}

			void read_download( workshop::download_t& download ) const {
				download = m_download;
			}

			bool offer( const workshop_ids_t& map ) {
				m_log += "offer:" + std::to_string( map.m_file ) + "," + std::to_string( map.m_item ) + ",";
				m_log += std::to_string( map.m_picture ) + " ";

				return true;
			}

			bool send_progress( std::int32_t percent ) {
				m_log += "have:" + std::to_string( percent ) + " ";
				return true;
			}

			bool send_ready( ) {
				m_log += "ready ";
				return true;
			}

			bool solo( const char* map ) {
				m_log += std::string( "solo:" ) + map + " ";
				return true;
			}

			coop_lobby::workshop_actions_t actions( ) {
				coop_lobby::workshop_actions_t out{ };
				out.m_context = this;
				out.m_usable  = member_callback< &client_t::usable >;

				// the map.
				out.m_file          = member_callback< &client_t::file >;
				out.m_known         = member_callback< &client_t::known >;
				out.m_ask           = member_callback< &client_t::ask >;
				out.m_answer        = member_callback< &client_t::answer >;
				out.m_download      = member_callback< &client_t::download >;
				out.m_cancel        = member_callback< &client_t::cancel >;
				out.m_read_download = member_callback< &client_t::read_download >;
				out.m_solo          = member_callback< &client_t::solo >;

				// the partner.
				out.m_offer         = member_callback< &client_t::offer >;
				out.m_send_progress = member_callback< &client_t::send_progress >;
				out.m_send_ready    = member_callback< &client_t::send_ready >;

				return out;
			}
		};

		client_t client_with_map( ) {
			client_t client;
			client.m_here              = map_name;
			client.m_known.m_item      = map_item;
			client.m_known.m_name      = "Triple Laser";
			client.m_item.m_map.m_id   = map_file;
			client.m_item.m_map.m_item = map_item;
			client.m_item.m_map.m_name = "Triple Laser";
			client.m_item.m_picture    = 77;
			client.m_item.m_steam_file = "mymaps/be_coop_triple_laser.bsp";

			return client;
		}

		lobby_state_t session( lobby_role_t role ) {
			lobby_state_t lobby{ };
			lobby.m_role            = role;
			lobby.m_phase           = lobby_phase_t::lobby;
			lobby.m_partner         = true;
			lobby.m_partner_percent = -1;
			copy_text( lobby.m_partner_name, "Atlas" );
			copy_text( lobby.m_mode, "coop_community" );
			copy_text( lobby.m_map, map_name );

			return lobby;
		}

		// a guest whose host named the map.
		lobby_state_t offered( ) {
			lobby_state_t lobby  = session( lobby_role_t::guest );
			lobby.m_offers       = 1;
			lobby.m_offer.m_file = map_file;
			lobby.m_offer.m_item = map_item;

			return lobby;
		}

		// the lobby's workshop part over a pretend client.
		struct rig_t {
			explicit rig_t( client_t client ) : m_client( std::move( client ) ) {
				m_part.install( m_client.actions( ), m_backdrop );
			}

			std::string status( const lobby_state_t& lobby ) const {
				char text[ 128 ]{ };
				m_part.write_status( lobby, text, sizeof( text ) );

				return text;
			}

			client_t                  m_client;
			ChamberBackdrop           m_backdrop;
			coop_lobby::LobbyWorkshop m_part;
		};

		// -- the texts for the game --

		// the map's path goes in as it is, the session stays private, and other modes refuse such a path.
		bool test_community_session( ) {
			char       text[ 256 ];
			const bool made = MatchLobby::session_text( map_name, lobby_mode_t::workshop, false, text, sizeof( text ) ) &&
			                  std::strstr( text, "access private" ) && std::strstr( text, "mode coop_community" ) &&
			                  std::strstr( text, map_name );

			const bool chamber = MatchLobby::session_text( map_name, lobby_mode_t::challenge, false, text, sizeof( text ) );
			const bool plain   = MatchLobby::session_text( "mp_coop_doors", lobby_mode_t::workshop, false, text, sizeof( text ) );
			const bool broken  = MatchLobby::session_text( "workshop/1/a } b", lobby_mode_t::workshop, false, text, sizeof( text ) );

			return made && !chamber && !plain && !broken;
		}

		bool test_command_texts( ) {
			char       text[ 160 ];
			const bool offer = MatchLobby::offer_text( { 1, 2, 3 }, text, sizeof( text ) ) &&
			                   text_is( text, "run clients PublishedFileID 1 FileHandle 2 PreviewFileHandle 3" );
			const bool part = MatchLobby::progress_text( 9, 7, text, sizeof( text ) ) &&
			                  text_is( text, "run all clxuid 9 workshop_map_progress 0.07" );
			const bool all = MatchLobby::progress_text( 9, 100, text, sizeof( text ) ) &&
			                 text_is( text, "run all clxuid 9 workshop_map_progress 1.00" );

			return offer && part && all && !MatchLobby::offer_text( { 1, 2, 3 }, text, 20 );
		}

		// the game's Update is put back to idle, and only a waiting history is reported.
		bool test_hold_stops( ) {
			const auto manager = std::make_unique< sdk::C_CommunityCoopManager >( );

			manager->m_nState     = sdk::C_CommunityCoopManager::CCM_SENDING_CLIENT_HISTORY;
			const bool history    = CommunityCoopHold::stop( *manager );
			const bool once       = manager->m_nState == 0 && !CommunityCoopHold::stop( *manager );
			manager->m_nState     = sdk::C_CommunityCoopManager::CCM_WAITING_FOR_DOWNLOAD;
			const bool downloaded = !CommunityCoopHold::stop( *manager ) && manager->m_nState == 0;

			return history && once && downloaded;
		}

		bool test_stock_name( ) {
			return workshop::stock_map_name( 5, "mymaps/a map.bsp" ) == "workshop/5/a_map" &&
			       workshop::stock_map_name( 5, "plain" ) == "workshop/5/plain";
		}

		// -- the host --

		// the partner hears of the map once it listens and Steam answered, then every second that the host has it.
		bool test_host_names_map( ) {
			rig_t rig( client_with_map( ) );
			rig.m_client.m_answers = false;

			lobby_state_t lobby  = session( lobby_role_t::host );
			const bool    picked = rig.m_part.pick( map_name ) && rig.m_client.take( ) == "ask:156180 ";

			// Steam first, then a partner who listens.
			lobby.m_partner_listens = true;
			rig.m_part.tick( 0.1f, lobby );
			const bool waits = rig.m_client.take( ).empty( );

			rig.m_client.m_answers = true;
			rig.m_part.tick( 0.1f, lobby );
			const bool named = rig.m_client.take( ) == "offer:913549347290553590,156180,77 ";

			rig.m_part.tick( 0.5f, lobby );
			const bool quiet = rig.m_client.take( ).empty( );
			rig.m_part.tick( 0.6f, lobby );
			const bool told = rig.m_client.take( ) == "have:100 ";

			// a ready partner hears nothing more.
			lobby.m_partner_ready = true;
			rig.m_part.tick( 2.0f, lobby );

			return picked && waits && named && quiet && told && rig.m_client.take( ).empty( ) && !rig.m_part.view( ).m_note[ 0 ];
		}

		// what the partner does, and a new partner is told anew.
		bool test_host_sees_download( ) {
			rig_t         rig( client_with_map( ) );
			lobby_state_t lobby     = session( lobby_role_t::host );
			lobby.m_partner_listens = true;
			rig.m_part.pick( map_name );
			rig.m_part.tick( 0.1f, lobby );

			lobby.m_partner_percent = 0;
			rig.m_part.tick( 0.1f, lobby );
			const bool missing = rig.status( lobby ) == "Atlas doesn't have the map yet";

			lobby.m_partner_percent = 40;
			const bool changed      = rig.m_part.tick( 0.1f, lobby );
			const bool downloading  = rig.status( lobby ) == "Atlas is downloading the map: 40%";

			lobby.m_partner_percent = 0;
			rig.m_part.tick( 0.1f, lobby );
			const bool stopped = rig.status( lobby ) == "Atlas's download stopped: they can try again";

			// they leave, and another one comes.
			rig.m_client.take( );
			lobby.m_partner         = false;
			lobby.m_partner_listens = false;
			lobby.m_partner_percent = -1;
			rig.m_part.tick( 0.1f, lobby );

			lobby.m_partner         = true;
			lobby.m_partner_listens = true;
			rig.m_part.tick( 0.1f, lobby );

			return missing && changed && downloading && stopped && rig.m_client.take( ).rfind( "offer:", 0 ) == 0;
		}

		// a stock partner gets the file under the name it has on Steam.
		bool test_host_note( ) {
			client_t client            = client_with_map( );
			client.m_item.m_steam_file = "mymaps/other.bsp";
			rig_t renamed( client );
			renamed.m_part.pick( map_name );
			renamed.m_part.tick( 0.1f, { } );

			client.m_item = { };
			rig_t unknown( client );
			unknown.m_part.pick( map_name );
			unknown.m_part.tick( 0.1f, { } );

			return std::strstr( renamed.m_part.view( ).m_note, "another name" ) &&
			       std::strstr( unknown.m_part.view( ).m_note, "Steam says nothing" );
		}

		bool test_pick_refuses( ) {
			client_t gone = client_with_map( );
			gone.m_here.clear( );
			rig_t missing( gone );

			client_t stock = client_with_map( );
			stock.m_usable = false;
			rig_t unusable( stock );

			rig_t good( client_with_map( ) );

			return !missing.m_part.pick( map_name ) && !unusable.m_part.pick( map_name ) && !good.m_part.pick( "mp_coop_doors" ) &&
			       good.m_part.pick( map_name ) && good.m_part.play_solo( );
		}

		// -- the guest --

		// a guest with the map is ready once the host has it too.
		bool test_guest_has_map( ) {
			rig_t         rig( client_with_map( ) );
			lobby_state_t lobby = offered( );

			rig.m_part.follow( lobby );
			rig.m_part.tick( 0.1f, lobby );
			const bool told = rig.m_client.take( ) == "ask:156180 have:100 ";

			lobby.m_partner_percent = 100;
			rig.m_part.tick( 0.1f, lobby );
			const bool ready = rig.m_client.take( ) == "ready ";
			rig.m_part.tick( 5.0f, lobby );
			const bool once = rig.m_client.take( ).empty( );

			// named once more, it says so once more.
			++lobby.m_offers;
			rig.m_part.follow( lobby );
			rig.m_part.tick( 0.1f, lobby );

			return told && ready && once && rig.m_client.take( ) == "have:100 ready ";
		}

		// nothing downloads without the press; then the host hears how far it is, and a cancel.
		bool test_guest_gets_map( ) {
			client_t client = client_with_map( );
			client.m_here.clear( );
			rig_t         rig( client );
			lobby_state_t lobby     = offered( );
			lobby.m_partner_percent = 100;

			rig.m_part.follow( lobby );
			rig.m_part.tick( 0.1f, lobby );
			const bool waits = rig.m_client.take( ) == "ask:156180 have:0 " && rig.m_part.view( ).m_can_get &&
			                   std::strstr( rig.status( lobby ).c_str( ), "You don't have this map yet" );

			// it runs.
			auto& download      = rig.m_client.m_download;
			download.m_id       = map_file;
			download.m_state    = workshop::download_t::state_t::running;
			download.m_total    = 1000;
			download.m_received = 500;

			const bool pressed = rig.m_part.get( ) && rig.m_client.take( ) == "get:913549347290553590 ";
			rig.m_part.tick( 0.1f, lobby );
			const std::int32_t percent = rig.m_part.view( ).m_percent;
			const bool         runs    = percent > 0 && percent < 100 && rig.m_client.take( ) == "have:" + std::to_string( percent ) + " ";

			// taken back, and tried again.
			rig.m_part.cancel( );
			const bool cancelled = rig.m_client.take( ) == "cancel have:0 " && rig.m_part.view( ).m_can_get;
			const bool again     = rig.m_part.get( );
			rig.m_part.tick( 0.1f, lobby );
			rig.m_client.take( );

			// it arrived.
			download.m_state    = workshop::download_t::state_t::done;
			rig.m_client.m_here = map_name;
			rig.m_part.tick( 0.1f, lobby );

			return waits && pressed && runs && cancelled && again && rig.m_client.take( ) == "have:100 ready ";
		}

		// a download that fails says why, and can be tried again; the host's map goes with its session.
		bool test_guest_problems( ) {
			client_t client = client_with_map( );
			client.m_here.clear( );
			client.m_downloads = false;
			rig_t         rig( client );
			lobby_state_t lobby = offered( );

			rig.m_part.follow( lobby );
			rig.m_part.tick( 0.1f, lobby );
			const bool refused = !rig.m_part.get( ) && rig.m_part.view( ).m_problem[ 0 ] && rig.m_part.view( ).m_can_get;

			rig.m_client.m_downloads = true;
			const bool started       = rig.m_part.get( ) && !rig.m_part.view( ).m_problem[ 0 ];
			copy_text( rig.m_client.m_download.m_problem, "no space" );
			rig.m_part.tick( 0.1f, lobby );
			const bool failed = text_is( rig.m_part.view( ).m_problem, "no space" ) && rig.m_part.view( ).m_can_get;

			// under another name the game couldn't load it with the host.
			client.m_here = "workshop/913549347290553590/renamed";
			rig_t other( client );
			other.m_part.follow( lobby );
			const bool renamed = !other.m_part.view( ).m_here && !other.m_part.view( ).m_can_get &&
			                     other.m_part.view( ).m_problem[ 0 ];

			rig.m_part.follow( { } );

			return refused && started && failed && renamed && !rig.m_part.map( )[ 0 ];
		}

		// -- the screen --

		// Play only picks the map: Enter makes the lobby, and a chamber takes its place again.
		bool test_screen_workshop( ) {
			screen_rig_t rig;
			client_t     client = client_with_map( );

			coop_lobby::coop_lobby_actions_t actions = rig.m_log.actions( );
			actions.m_workshop                       = client.actions( );
			rig.m_screen.switch_to( true );
			if( !rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } ) )
				return false;

			const bool opened = rig.m_screen.open( map_name ) && rig.m_screen.view( ).m_workshop &&
			                    rig.m_log.m_log.find( "host:" ) == std::string::npos;
			const bool solo = rig.m_screen.play_solo( ) && client.take( ).find( "solo:" ) != std::string::npos;

			rig.m_screen.primary( );
			const bool hosted = rig.m_log.m_log.find( std::string( "host:" ) + map_name ) != std::string::npos;
			rig.m_screen.changed( );
			const bool no_solo = !rig.m_screen.play_solo( );

			const bool chamber = rig.m_screen.open( "mp_coop_doors" ) && !rig.m_screen.view( ).m_workshop;

			return opened && solo && hosted && no_solo && chamber;
		}

		// the guest's card says ready only with the map.
		bool test_screen_guest_waits( ) {
			screen_rig_t rig;
			client_t     client = client_with_map( );
			client.m_here.clear( );

			coop_lobby::coop_lobby_actions_t actions = rig.m_log.actions( );
			actions.m_workshop                       = client.actions( );
			rig.m_screen.switch_to( true );
			if( !rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } ) )
				return false;

			rig.m_log.m_state = offered( );
			const bool opened = rig.m_screen.open( );
			const bool waits  = !rig.m_screen.view( ).m_you_ready && rig.m_screen.view( ).m_partner_ready;

			// Enter is the press.
			rig.m_screen.primary( );
			const bool pressed = client.take( ).find( "get:" ) != std::string::npos;

			client.m_here = map_name;
			rig.frame( 0.1f );

			return opened && waits && pressed && rig.m_screen.view( ).m_you_ready;
		}

		constexpr test_t tests[]{
		    { "coop lobby hosts a workshop map privately", &test_community_session },
		    { "coop lobby workshop command texts", &test_command_texts },
		    { "the game's own community coop stands still", &test_hold_stops },
		    { "the stock game's name of a workshop file", &test_stock_name },
		    { "coop lobby host names the workshop map", &test_host_names_map },
		    { "coop lobby host sees the partner's download", &test_host_sees_download },
		    { "coop lobby warns of a stock partner", &test_host_note },
		    { "coop lobby refuses a missing workshop map", &test_pick_refuses },
		    { "coop lobby guest with the workshop map", &test_guest_has_map },
		    { "coop lobby guest gets the workshop map", &test_guest_gets_map },
		    { "coop lobby guest's download problems", &test_guest_problems },
		    { "coop lobby screen on a workshop map", &test_screen_workshop },
		    { "coop lobby guest is ready with the map", &test_screen_guest_waits },
		};
	}

	const add_tests_t add{ tests };
}
