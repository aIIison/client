#include "tests.h"
#include "address.h"
#include "config.h"
#include "stability/entity_serials.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "fps/heavy_entities.h"
#include "engine/steam3.h"
#include "json.h"
#include "linux_build.h"
#include "server/network_property.h"
#include "stability/plugin_block.h"
#include "settings/feature_settings.h"
#include "stability/steam_logon.h"
#include "stability/ugc_download_guard.h"
#include "fixes_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// the Windows client's two signatures and prologues.
		bool ugc_on_windows( const game::fixes_signatures_t& game ) {
			// the workshop manager's update at 0x10416e60, whole.
			static constexpr std::uint8_t update[]{ 0x56, 0x8b, 0xf1, 0x80, 0xbe, 0x44, 0x01, 0x00, 0x00, 0x00,
			                                        0x75, 0x0b, 0x8d, 0x8e, 0x10, 0x01, 0x00, 0x00, 0xe8, 0x49,
			                                        0xea, 0xff, 0xff, 0x8d, 0x4e, 0x70, 0x5e, 0xe9 };

			// the finished handler at 0x10416100, up to its GetUGCDetails slot.
			static constexpr std::uint8_t finished[]{
			    0x55, 0x8b, 0xec, 0x81, 0xec, 0x20, 0x02, 0x00, 0x00, 0x80, 0x7d, 0x0c, 0x00, 0x56, 0x57, 0x8b,
			    0x7d, 0x08, 0x8b, 0xf1, 0x0f, 0x85, 0xf9, 0x02, 0x00, 0x00, 0x83, 0x3f, 0x01, 0x0f, 0x85, 0xf0,
			    0x02, 0x00, 0x00, 0xa1, 0xc0, 0xb0, 0x92, 0x10, 0x53, 0x33, 0xdb, 0xc7, 0x45, 0x0c, 0xff, 0xff,
			    0xff, 0xff, 0x89, 0x5d, 0xec, 0x89, 0x5d, 0xf0, 0x3b, 0xc3, 0x74, 0x08, 0x8b, 0x48, 0x28, 0x89,
			    0x4d, 0xfc, 0xeb, 0x05, 0x89, 0x5d, 0xfc, 0x8b, 0xcb, 0x8b, 0x01, 0x8b, 0x40, 0x68 };
			return matches_recorded( game.ugc_workshop_update, update, sizeof( update ) ) &&
			       game.ugc_workshop_update_prologue == 10 &&
			       matches_recorded( game.ugc_download_finished, finished, sizeof( finished ) ) &&
			       game.ugc_download_finished_prologue == 9;
		}

		// the same in client.so.
		bool ugc_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the update at 0x8f6e70, whole, and the finished
			// handler at 0x8f6540, up to its GetUGCDetails call.
			static constexpr std::uint8_t linux_update[]{
			    0x53, 0x83, 0xec, 0x08, 0x8b, 0x5c, 0x24, 0x10, 0x80, 0xbb, 0x44, 0x01, 0x00, 0x00, 0x00, 0x75,
			    0x12, 0x8d, 0x83, 0x10, 0x01, 0x00, 0x00, 0x83, 0xec, 0x0c, 0x50, 0xe8, 0x50, 0xa7, 0xff, 0xff,
			    0x83, 0xc4, 0x10, 0x83, 0xc3, 0x74, 0x89, 0x5c, 0x24, 0x10, 0x83, 0xc4, 0x08, 0x5b, 0xe9 };
			static constexpr std::uint8_t linux_finished[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0x2c, 0x01, 0x00, 0x00, 0x8b, 0x84, 0x24, 0x44, 0x01, 0x00,
			    0x00, 0x80, 0xbc, 0x24, 0x48, 0x01, 0x00, 0x00, 0x00, 0x8b, 0x9c, 0x24, 0x40, 0x01, 0x00, 0x00,
			    0x8b, 0x00, 0x0f, 0x85, 0x58, 0x01, 0x00, 0x00, 0x83, 0xf8, 0x01, 0x0f, 0x85, 0x4f, 0x01, 0x00,
			    0x00, 0x8b, 0x35, 0xbc, 0xb5, 0x8a, 0x01, 0xc7, 0x44, 0x24, 0x10, 0xff, 0xff, 0xff, 0xff, 0xc7,
			    0x44, 0x24, 0x14, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x44, 0x24, 0x18, 0x00, 0x00, 0x00, 0x00, 0x85,
			    0xf6, 0x74, 0x03, 0x8b, 0x76, 0x28, 0x83, 0xec, 0x04, 0x8b, 0x06, 0x8d, 0x4c, 0x24, 0x18, 0x51,
			    0x8d, 0x4c, 0x24, 0x18, 0x51, 0x8d, 0x4c, 0x24, 0x18, 0x51, 0x8d, 0x4c, 0x24, 0x18, 0x51, 0xff,
			    0xb3, 0x90, 0x03, 0x00, 0x00, 0xff, 0xb3, 0x8c, 0x03, 0x00, 0x00, 0x56, 0xff, 0x50, 0x68 };

			return matches_recorded( game.ugc_workshop_update, linux_update, sizeof( linux_update ) ) &&
			       game.ugc_workshop_update_prologue == 8 &&
			       matches_recorded( game.ugc_download_finished, linux_finished, sizeof( linux_finished ) ) &&
			       game.ugc_download_finished_prologue == 10;
		}

		// the two signatures against both clients (docs/re/steam_ugc.md); the row is on by default, allowed in runs and
		// served by Fixes.
		bool test_ugc_download_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// exactly one OS's bytes and prologues match.
			const bool on_windows = ugc_on_windows( game );
			const bool on_linux   = ugc_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the row.
			const auto& row = feature_info( feature_t::ugc_download_guard );
			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::ugc_download_guard ) );
		}

		// the paused update wins over the finished handler, which only drops downloads in the fallback, with the row
		// on, and leaves one Steam already failed to the game; p2sr_status names the mode.
		bool test_ugc_download_guard( ) {
			// which mode wins.
			if( ugc_guard_mode( true, false ) != ugc_guard_mode_t::paused ||
			    ugc_guard_mode( true, true ) != ugc_guard_mode_t::paused ||
			    ugc_guard_mode( false, true ) != ugc_guard_mode_t::dropped ||
			    ugc_guard_mode( false, false ) != ugc_guard_mode_t::off )
				return false;

			// which finished downloads are dropped.
			if( !ugc_drop_finished( ugc_guard_mode_t::dropped, true, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::dropped, false, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::dropped, true, true ) ||
			    ugc_drop_finished( ugc_guard_mode_t::paused, true, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::off, true, false ) )
				return false;

			// what p2sr_status says per mode.
			char text[ 64 ]{ };
			ugc_guard_status( ugc_guard_mode_t::paused, 0, text, sizeof( text ) );

			if( std::strcmp( text, "workshop sync paused, nothing downloads" ) != 0 )
				return false;

			ugc_guard_status( ugc_guard_mode_t::dropped, 3, text, sizeof( text ) );

			if( std::strcmp( text, "fallback, 3 finished downloads dropped unread" ) != 0 )
				return false;

			ugc_guard_status( ugc_guard_mode_t::off, 0, text, sizeof( text ) );
			return text[ 0 ] == '\0';
		}

		// whether a declaration's signature fits the start of these recorded bytes, and a hook moves that many of them.
		bool fits_recorded( const Signature& signature, const std::uint8_t* bytes, std::size_t size,
		                    std::size_t prologue ) {
			const marked_signature_t marked = parse_marks( signature.text( ) );
			return matches_recorded( marked.m_bytes.c_str( ), bytes, size ) && marked.m_prologue == prologue;
		}

		// whether it leads to the address that stands there in them.
		bool leads_to_recorded( const Signature& signature, const std::uint8_t* bytes, std::uint32_t address ) {
			const marked_signature_t marked = parse_marks( signature.text( ) );
			return marked.m_lead_size == sizeof( address ) &&
			       Address( bytes ).at< std::uint32_t >( marked.m_lead ) == address;
		}

		// server.dll and engine.dll.
		bool server_fixes_on_windows( const game::fixes_signatures_t& game ) {
			// CServerNetworkProperty::IsInPVS, 0x102453f0.
			static constexpr std::uint8_t in_pvs[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x8b, 0x5d, 0x08, 0x56, 0x57,
			                                        0x33, 0xff, 0x89, 0x4d, 0xfc, 0x66, 0x39, 0x79, 0x1a, 0x75,
			                                        0x57, 0x3b, 0xbb, 0x10, 0x20, 0x00, 0x00, 0x0f, 0x8d };

			// CGlobalEntityList::OnRemoveEntity, 0x1013c1b0.
			static constexpr std::uint8_t on_remove[]{
			    0x55, 0x8b, 0xec, 0x56, 0x8b, 0xf1, 0x8b, 0x4d, 0x08, 0x8b, 0x01, 0x8b, 0x50, 0x14, 0xff, 0xd2, 0x83,
			    0x78, 0x1c, 0x00, 0x74, 0x14, 0x83, 0xc8, 0xff, 0x01, 0x86, 0x1c, 0x00, 0x03, 0x00, 0x01, 0x86 };

			// the engine's Steam deny helper, 0x1013c7e0.
			static constexpr std::uint8_t server_deny[]{
			    0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8, 0x40, 0xd3, 0x05, 0x00,
			    0x8b, 0x7d, 0x10, 0x83, 0xf8, 0x02, 0x0f, 0x94, 0xc3, 0x84, 0xdb, 0x74, 0x0f, 0x57, 0x68 };

			// the client deny callback's constructor storing its vtable, 0x1009fc22.
			static constexpr std::uint8_t client_deny[]{ 0xc7, 0x00, 0x94, 0x31, 0x36, 0x10, 0x89, 0x58, 0x0c,
			                                             0x89, 0x58, 0x10, 0x3b, 0xf3, 0x74, 0x1b, 0xb9, 0x90,
			                                             0xf7, 0x09, 0x10, 0x85, 0xc9, 0x74, 0x12, 0x6a, 0x71 };

			const Signature& deny_table = sdk::CSteam3ClientDenyCallback::table.signature( );

			return fits_recorded( sdk::CServerNetworkProperty::IsInPVS.signature( ), in_pvs, sizeof( in_pvs ), 5 ) &&
			       matches_recorded( game.entity_list_on_remove, on_remove, sizeof( on_remove ) ) &&
			       fits_recorded( sdk::CSteam3Server::DropDenied.signature( ), server_deny, sizeof( server_deny ),
			                      6 ) &&
			       fits_recorded( deny_table, client_deny, sizeof( client_deny ), 0 ) &&
			       leads_to_recorded( deny_table, client_deny, 0x10363194u );
		}

		// server.so: IsInPVS at 0xa84690, OnRemoveEntity at 0x7ac6f0. engine.so: the deny helper at 0x56f5d0, CSteam3Client's constructor
		// storing the callback's vtable at 0x3c6042.
		bool server_fixes_on_linux( const game::fixes_signatures_t& game ) {
			static constexpr std::uint8_t linux_in_pvs[]{
			    0x55, 0x57, 0x56, 0x53, 0x31, 0xdb, 0x83, 0xec, 0x0c, 0x8b, 0x74, 0x24, 0x20, 0x8b, 0x7c, 0x24,
			    0x24, 0x66, 0x83, 0x7e, 0x1a, 0x00, 0x8b, 0x87, 0x10, 0x20, 0x00, 0x00, 0x89, 0xc2, 0x0f, 0x85 };
			static constexpr std::uint8_t linux_on_remove[]{
			    0x53, 0x83, 0xec, 0x08, 0x8b, 0x44, 0x24, 0x14, 0x8b, 0x5c, 0x24, 0x10, 0x8b, 0x10, 0x8b, 0x52,
			    0x18, 0x81, 0xfa, 0xf0, 0xc0, 0x43, 0x00, 0x75, 0x1f, 0x8b, 0x40, 0x24, 0x85, 0xc0, 0x74, 0x07,
			    0x83, 0xab, 0x1c, 0x00, 0x03, 0x00, 0x01, 0x83, 0xab, 0x18, 0x00, 0x03, 0x00, 0x01 };
			static constexpr std::uint8_t linux_server_deny[]{
			    0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x2c, 0x8b, 0x7c, 0x24, 0x40, 0x8b, 0x74, 0x24, 0x44, 0x8b,
			    0x5c, 0x24, 0x48, 0x8b, 0x6c, 0x24, 0x4c, 0xe8, 0x84, 0x88, 0xf1, 0xff, 0x83, 0xf8, 0x02, 0x74,
			    0x5f, 0x83, 0x3d, 0xa4, 0xe7, 0xc1, 0x00, 0x01, 0x7e, 0x44, 0x83, 0xfb, 0x0e, 0x0f, 0x87 };
			static constexpr std::uint8_t linux_client_deny[]{
			    0xc7, 0x43, 0x5c, 0xc8, 0x7b, 0x77, 0x00, 0xc7, 0x43, 0x68, 0x00, 0x00, 0x00, 0x00,
			    0xc7, 0x43, 0x6c, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x43, 0x70, 0x00, 0x00, 0x00, 0x00,
			    0x85, 0xdb, 0x0f, 0x84, 0x9a, 0x01, 0x00, 0x00, 0x8d, 0x43, 0x5c, 0x83, 0xec, 0x08,
			    0x89, 0x5b, 0x68, 0xc7, 0x43, 0x6c, 0x20, 0x5b, 0x3c, 0x00, 0x6a, 0x71 };

			const Signature& deny_table = sdk::CSteam3ClientDenyCallback::table.signature( );

			return fits_recorded( sdk::CServerNetworkProperty::IsInPVS.signature( ), linux_in_pvs,
			                      sizeof( linux_in_pvs ), 6 ) &&
			       matches_recorded( game.entity_list_on_remove, linux_on_remove, sizeof( linux_on_remove ) ) &&
			       fits_recorded( sdk::CSteam3Server::DropDenied.signature( ), linux_server_deny,
			                      sizeof( linux_server_deny ), 7 ) &&
			       fits_recorded( deny_table, linux_client_deny, sizeof( linux_client_deny ), 0 ) &&
			       leads_to_recorded( deny_table, linux_client_deny, 0x777bc8u );
		}

		// the four signatures against the server and engine modules of both builds (docs/re/server_fixes.md).
		bool test_server_fix_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			return os::linux_build ? server_fixes_on_linux( game ) : server_fixes_on_windows( game );
		}

		// only a fully networked prop_dynamic, bone follower or portal bumper skips the PVS test, and only while this
		// game hosts coop (blue): never in single player or as orange.
		bool test_heavy_entities( ) {
			// only the host of coop, with the row on.
			if( !heavy_entities_active( true, coop_role_t::host ) || heavy_entities_active( true, coop_role_t::none ) ||
			    heavy_entities_active( true, coop_role_t::guest ) || heavy_entities_active( false, coop_role_t::host ) )
				return false;

			// the object follows the frame's role, starting in single player.
			HeavyEntities heavy;
			heavy.set_enabled( true );

			if( heavy.active( ) || heavy.installed( ) )
				return false;

			heavy.set_role( coop_role_t::host );

			if( !heavy.active( ) )
				return false;

			heavy.set_role( coop_role_t::guest );

			if( heavy.active( ) )
				return false;

			// only the listed classes, and only fully networked ones.
			for( const char* name : heavy_entity_classes ) {
				if( !heavy_entity( sdk::edict_full_flag, name ) ||
				    !heavy_entity( sdk::edict_full_flag | 0x20u, name ) || heavy_entity( 0x20u, name ) )
					return false;
			}

			return !heavy_entity( sdk::edict_full_flag, "prop_physics" ) &&
			       !heavy_entity( sdk::edict_full_flag, "prop_dynamic_override" ) &&
			       !heavy_entity( sdk::edict_full_flag, "player" ) && !heavy_entity( sdk::edict_full_flag, "" ) &&
			       !heavy_entity( sdk::edict_full_flag, nullptr );
		}

		// what the slot keeps for each setting.
		bool removal_serials_hold( ) {
			// prevent only skips 16384.
			if( serial_before_removal( 0x3fff, true, false, 0 ) != 0x4000 ||
			    serial_before_removal( 0x3fff, false, false, 0 ) != 0x3fff ||
			    serial_before_removal( 0x3ffe, true, false, 0 ) != 0x3ffe ||
			    serial_before_removal( 0x4000, true, false, 0 ) != 0x4000 ||
			    serial_before_removal( 0x7fff, true, false, 0 ) != 0x7fff ||
			    serial_before_removal( 12, true, false, 0 ) != 12 )
				return false;

			// the game adds one, so the custom serial is stored less one; 0
			// wraps to 32767, and custom wins over prevent.
			if( serial_before_removal( 7, false, true, ehm_serial ) != 0x3fff ||
			    serial_before_removal( 0x3fff, true, true, ehm_serial ) != 0x3fff ||
			    serial_before_removal( 7, false, true, 0 ) != 0x7fff ||
			    serial_before_removal( 7, true, true, 300 ) != 299 )
				return false;

			return true;
		}

		// only whole numbers in range parse; anything else leaves the value alone.
		bool serial_text_parses( ) {
			std::int32_t value{ -1 };
			if( !parse_bounded( "0", 8191, value ) || value != 0 || !parse_bounded( "8191", 8191, value ) ||
			    value != 8191 || !parse_bounded( "16384", 32767, value ) || value != 16384 )
				return false;

			for( const char* bad : { "8192", "-1", "", "12a", " 1", "1.5", "9999999999" } ) {
				if( parse_bounded( bad, 8191, value ) )
					return false;
			}

			if( parse_bounded( nullptr, 8191, value ) || value != 16384 )
				return false;

			return true;
		}

		// the requests for a custom serial.
		bool serial_queue_holds( ) {
			// requests wait only while custom_ehm is on; one per slot, the
			// latest wins, and the queue holds a fixed number.
			EntitySerials serials;

			if( serials.request( 100, ehm_serial ) )
				return false;

			serials.set_custom( true );

			if( !serials.request( 100, ehm_serial ) || !serials.request( 100, 5 ) )
				return false;

			for( std::int32_t slot = 1; slot < static_cast< std::int32_t >( EntitySerials::max_requests ); ++slot ) {
				if( !serials.request( slot, 1 ) )
					return false;
			}

			if( serials.request( 2000, 1 ) || !serials.request( 100, 6 ) )
				return false;

			// switching it off drops them all.
			serials.set_custom( false );
			serials.set_custom( true );

			return serials.request( 2000, 1 ) && !serials.installed( ) && serials.custom_count( ) == 0 &&
			       serials.prevented_count( ) == 0;
		}

		// the serial a slot keeps before the game's removal adds one: prevent skips 16384, a custom serial is what the
		// slot ends with, and every other serial stays.
		bool test_entity_serials( ) {
			// what a slot keeps, what the console text parses to, and which requests wait.
			return removal_serials_hold( ) && serial_text_parses( ) && serial_queue_holds( );
		}

		// only Steam failing to confirm a logon keeps the player: connection lost or failed, or a timeout. a player
		// Steam reports as not logged on (3) drops, as in the game.
		bool test_steam_logon_kept( ) {
			// the three failures to confirm keep the player.
			for( const std::int32_t reason : { 11, 12, 13 } ) {
				if( !steam_logon_kept( reason ) )
					return false;
			}

			// every other reason drops them.
			for( const std::int32_t reason : { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14, 15, -1 } ) {
				if( steam_logon_kept( reason ) )
					return false;
			}

			return true;
		}

		// what one of the server fix rows should be.
		struct fix_row_t {
			feature_t       which;
			int             default_value;
			run_status_t    status;
			feature_group_t group;
			const char*     section;
			const char*     label;
		};

		// one row's table entry and its setting.
		bool fix_row_holds( Config& config, const fix_row_t& expected ) {
			// the table entry.
			const auto  index = static_cast< std::size_t >( expected.which );
			const auto& row   = feature_info( expected.which );
			if( !( row.m_default == expected.default_value && row.m_maximum == 1 &&
			       row.m_run_status == expected.status && row.m_group == expected.group && fixes_row( index ) &&
			       !performance_row( index ) && default_features( )[ index ] == expected.default_value ) )
				return false;

			// its setting.
			char name[ 64 ];
			std::snprintf( name, sizeof( name ), "feature_%s", row.m_name );
			const setting_info_t* info = config.info( config.find( name ) );

			// a row with no section isn't shown.
			if( !expected.section )
				return !settings::FeatureSettings::listed( expected.which ) && !info;

			return settings::FeatureSettings::listed( expected.which ) && info &&
			       info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, expected.section ) == 0 &&
			       std::strcmp( info->m_label, expected.label ) == 0;
		}

		// the five rows: prevent EHM is off; heavy entities and the coop spawn fix (no Settings row) and the Steam
		// logon fix (under Fixes) are on; custom EHM is a practice tool with no row.
		bool test_server_fix_rows( ) {

			static constexpr fix_row_t rows[]{
			    { feature_t::send_heavy_entities, 1, run_status_t::allowed, feature_group_t::client, nullptr, nullptr },
			    { feature_t::keep_steam_logon, 1, run_status_t::allowed, feature_group_t::client, "Fixes",
			      "Keep partner when Steam fails" },
			    { feature_t::prevent_ehm, 1, run_status_t::allowed, feature_group_t::client, "Fixes", "Prevent EHM" },
			    { feature_t::custom_ehm, 1, run_status_t::practice_only, feature_group_t::practice, nullptr, nullptr },
			    { feature_t::coop_spawn_fix, 1, run_status_t::allowed, feature_group_t::client, nullptr, nullptr },
			};

			settings::FeatureSettings::sources_t sources{ };
			sources.m_apply     = []( void*, feature_t, int, bool ) {};
			sources.m_available = []( void*, feature_t ) { return true; };

			sources.m_mode = []( void* ) { return run_mode_t::practice; };

			Config                    config;
			settings::FeatureSettings settings;
			bool                      held = settings.install( config, sources );

			// each row as expected.
			for( const fix_row_t& expected : rows )
				held = held && fix_row_holds( config, expected );

			settings.remove( );
			return held;
		}

		struct load_call_t {
			const std::uint8_t* m_call;
			std::size_t         m_call_size;
			const std::uint8_t* m_load;
			std::size_t         m_load_size;
			std::uintptr_t      m_site_at;
			std::uintptr_t      m_load_at;
		};

		// the signatures match one OS's bytes, and the call there, placed at site_at, goes to LoadPlugin at load_at.
		bool load_call_holds( const game::fixes_signatures_t& game, const load_call_t& bytes ) {
			if( !matches_recorded( game.server_plugin_load_call, bytes.m_call, bytes.m_call_size ) ||
			    !matches_recorded( game.server_plugin_load, bytes.m_load, bytes.m_load_size ) )
				return false;

			const Address        site   = Address( bytes.m_call ).add( game.xref_server_plugin_load_call );
			const std::uintptr_t target = site.rel32( 1 ).as< std::uintptr_t >( ) -
			                              reinterpret_cast< std::uintptr_t >( bytes.m_call ) + bytes.m_site_at;

			return *site.as< const std::uint8_t* >( ) == 0xe8 && target == bytes.m_load_at;
		}

		// the server plugin block's signatures against their recorded bytes (docs/re/server_plugins.md): LoadPlugins'
		// call into LoadPlugin in both engines.
		bool test_server_plugin_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.server_plugin_load_call || !game.server_plugin_load )
				return false;

			static constexpr std::uint8_t windows_call[]{
			    0x6a, 0x00, 0x68, 0xe0, 0x5b, 0x37, 0x10, 0x8b, 0xce, 0xe8, 0xb3, 0x63, 0x14, 0x00, 0x85,
			    0xc0, 0x74, 0x1a, 0x68, 0x90, 0x66, 0x34, 0x10, 0x68, 0xe0, 0x5b, 0x37, 0x10, 0x8b, 0xce,
			    0xe8, 0x9e, 0x63, 0x14, 0x00, 0x8b, 0x4d, 0xfc, 0x50, 0xe8, 0x55, 0xfe, 0xff, 0xff };
			static constexpr std::uint8_t windows_load[]{
			    0x55, 0x8b, 0xec, 0x53, 0x56, 0x57, 0x68, 0x90, 0x00, 0x00, 0x00, 0x8b, 0xf1, 0xe8, 0x7e, 0xbf,
			    0x07, 0x00, 0x33, 0xff, 0x83, 0xc4, 0x04, 0x3b, 0xc7, 0x74, 0x1a, 0x89, 0xb8, 0x84, 0x00, 0x00,
			    0x00, 0x89, 0xb8, 0x8c, 0x00, 0x00, 0x00, 0xc6, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0xc6, 0x00 };
			static constexpr std::uint8_t linux_call[]{
			    0x6a, 0x00, 0x68, 0x35, 0x3c, 0x82, 0x00, 0x56, 0xe8, 0x7f, 0x44, 0x05, 0x00, 0x83, 0xc4, 0x10,
			    0x85, 0xc0, 0x74, 0x1f, 0x83, 0xec, 0x04, 0x68, 0x82, 0xba, 0x7b, 0x00, 0x68, 0x35, 0x3c, 0x82,
			    0x00, 0x56, 0xe8, 0x65, 0x44, 0x05, 0x00, 0x5a, 0x59, 0x50, 0x57, 0xe8, 0xec, 0xfd, 0xff, 0xff };
			static constexpr std::uint8_t linux_load[]{
			    0x57, 0x56, 0x53, 0x83, 0xec, 0x1c, 0x8b, 0x74, 0x24, 0x2c, 0x68, 0x90, 0x00,
			    0x00, 0x00, 0xe8, 0xbc, 0xe0, 0xd4, 0xff, 0xc7, 0x80, 0x84, 0x00, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0x00, 0x89, 0xc3, 0xc7, 0x80, 0x8c, 0x00, 0x00, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0xc6, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0xc6, 0x00, 0x00 };

			return load_call_holds( game, { windows_call, sizeof( windows_call ), windows_load, sizeof( windows_load ),
			                                0x1013828fu, 0x10138110u } ) ||
			       load_call_holds( game, { linux_call, sizeof( linux_call ), linux_load, sizeof( linux_load ),
			                                0x568c54u, 0x568a70u } );
		}

		// what the block lists, how it names a plugin, and its p2sr_status text.
		bool test_plugin_block( ) {
			char name[ 32 ];

			// a plugin is named after its file, without folders or extension.
			plugin_name( "addons/sar", name, sizeof( name ) );

			if( std::strcmp( name, "sar" ) != 0 )
				return false;

			plugin_name( "C:\\plugins\\my.plugin.dll", name, sizeof( name ) );

			if( std::strcmp( name, "my.plugin" ) != 0 )
				return false;

			plugin_name( "addons/.hidden", name, sizeof( name ) );

			if( std::strcmp( name, ".hidden" ) != 0 )
				return false;

			// the status with the block off, and on with nothing tried.
			blocked_plugins_t blocked{ };
			char              text[ 400 ];
			plugin_block_status( blocked, false, "its signatures aren't known on this OS yet", text, sizeof( text ) );

			if( std::strcmp( text, "not blocked, its signatures aren't known on this OS yet; a plugin that loads makes "
			                       "the run unverified" ) != 0 )
				return false;

			plugin_block_status( blocked, true, nullptr, text, sizeof( text ) );

			if( std::strcmp( text, "blocked, none tried to load" ) != 0 )
				return false;

			// an empty file isn't listed, the same file counts once, and past
			// the list's room plugins are only counted.
			if( add_blocked_plugin( blocked, "" ) || add_blocked_plugin( blocked, nullptr ) ||
			    !add_blocked_plugin( blocked, "addons/sar" ) || !add_blocked_plugin( blocked, "addons/sar" ) ||
			    !add_blocked_plugin( blocked, "addons/other.dll" ) || blocked.m_count.load( ) != 2 )
				return false;

			plugin_block_status( blocked, true, nullptr, text, sizeof( text ) );

			if( std::strcmp( text, "blocked 2: sar (addons/sar), other (addons/other.dll)" ) != 0 )
				return false;

			for( std::size_t index = 0; index < blocked_plugins_t::max_plugins; ++index )
				add_blocked_plugin( blocked, ( "addons/p" + std::to_string( index ) ).c_str( ) );

			return blocked.m_count.load( ) == blocked_plugins_t::max_plugins && blocked.m_dropped == 2;
		}

		constexpr test_t tests[]{
		    { "fixes_ugc_download_signatures", test_ugc_download_signatures },
		    { "fixes_ugc_download_guard", test_ugc_download_guard },
		    { "fixes_server_fix_signatures", test_server_fix_signatures },
		    { "fixes_heavy_entities", test_heavy_entities },
		    { "fixes_entity_serials", test_entity_serials },
		    { "fixes_steam_logon_kept", test_steam_logon_kept },
		    { "fixes_server_fix_rows", test_server_fix_rows },
		    { "fixes_server_plugin_signatures", test_server_plugin_signatures },
		    { "fixes_plugin_block", test_plugin_block },
		};
	}

	test_table_t server_fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
