// modpacks and Run mode: what is allowed, approvals, and applying while a level runs.

#include "modpacks_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "assets/asset_mounts.h"
#include "config.h"
#include "events.h"
#include "files.h"
#include "modpacks/modpack_approval.h"
#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/modpacks.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using modpacks::allowed_texture;
		using modpacks::apply_wait;
		using modpacks::approved;
		using modpacks::approved_entry;
		using modpacks::approved_file_t;
		using modpacks::approved_modpacks;
		using modpacks::approved_pack_t;
		using modpacks::build_vpk;
		using modpacks::changes_t;
		using modpacks::leaving;
		using modpacks::manifest_file_t;
		using modpacks::manifest_hash;
		using modpacks::manifest_t;
		using modpacks::Modpacks;
		using modpacks::modpacks_sources_t;
		using modpacks::parse_order;
		using modpacks::removal_now;
		using modpacks::removal_only;
		using modpacks::run_allowed;
		using modpacks::run_warned;
		using modpacks::same_mount;
		using modpacks::scan;
		using modpacks::scan_job_t;
		using modpacks::verified_pack;
		using modpacks::verified_vpk;
		using modpacks::wait_t;
		using modpacks::write_vpk_directory;

		// the rules' allowed textures, by exact path as normalize_path
		// spells it; .vtf only.
		bool test_allowed_textures( ) {
			// listed textures only, spelled as normalized.
			return allowed_texture( "materials/models/props/metal_box.vtf" ) &&
			       allowed_texture( "materials/models/weapons/v_models/v_portalgun/potatos_vmodel.vtf" ) &&
			       allowed_texture( "materials/vgui/spinner.vtf" ) &&
			       allowed_texture( "materials/skybox/moon_card_1a.vtf" ) &&
			       allowed_texture( "materials/models/props_underground/underground_weighted_cube.vtf" ) &&
			       !allowed_texture( "materials/models/props/metal_box.vmt" ) &&
			       !allowed_texture( "materials/models/props/metal_box" ) &&
			       !allowed_texture( "models/props/metal_box.vtf" ) &&
			       !allowed_texture( "materials/models/props/metal_box.vtf2" ) &&
			       !allowed_texture( "materials/models/props/Metal_Box.vtf" ) && !allowed_texture( "" );
		}

		// the mounted packs' names, "+" on those Run mode allows.
		std::string mounted_names( const std::vector< mount_t >& mounts ) {
			std::string names;

			for( const mount_t& mount : mounts ) {
				if( names.find( mount.m_pack + ( mount.m_run_allowed ? "+" : "" ) + "," ) == std::string::npos )
					names += mount.m_pack + ( mount.m_run_allowed ? "+" : "" ) + ",";
			}

			return names;
		}

		// packs of allowed textures, of other files, and of both, loose and in VPKs.
		bool write_run_allowed_packs( const TempFolder& folder ) {
			std::string     error;
			std::error_code made;
			fs::create_directories( fs::u8path( folder.file( "modpacks/packed" ) ), made );
			fs::create_directories( fs::u8path( folder.file( "modpacks/mixed" ) ), made );

			if( !( write_in( folder, "modpacks/textures/Materials/Models/Props/Metal_Box.VTF", "x" ) &&
			       write_in( folder, "modpacks/textures/materials/signage/coop_animals.vtf", "x" ) &&
			       write_in( folder, "modpacks/textures/readme.txt", "x" ) &&
			       write_in( folder, "modpacks/vmt/materials/models/props/metal_box.vtf", "x" ) &&
			       write_in( folder, "modpacks/vmt/materials/models/props/metal_box.vmt", "x" ) &&
			       write_in( folder, "modpacks/unlisted/materials/other/wall.vtf", "x" ) &&
			       write_in( folder, "modpacks/stray/scripts/a.nut", "x" ) &&
			       write_in( folder, "modpacks/broken/bad.vpk", "not a vpk" ) &&
			       write_in( folder, "modpacks/mixed/materials/vgui/portal2logo.vtf", "x" ) &&
			       write_in( folder, "source/materials/vgui/spinner.vtf", "x" ) &&
			       write_in( folder, "source/models/c.phy", "x" ) &&
			       build_vpk( folder.file( "source" ),
			                  { { "materials/vgui/spinner.vtf", { "materials/vgui/spinner.vtf", 1, 0 } } },
			                  folder.file( "modpacks/packed/pak01" ), error ) &&
			       build_vpk( folder.file( "source" ),
			                  { { "materials/vgui/spinner.vtf", { "materials/vgui/spinner.vtf", 1, 0 } },
			                    { "models/c.phy", { "models/c.phy", 1, 0 } } },
			                  folder.file( "modpacks/mixed/pak01" ), error ) ) )
				return false;

			return true;
		}

		// all that hold something mount; only textures and packed are allowed (stray and broken mount
		// nothing). each other pack names its first file that isn't an allowed texture.
		bool only_texture_packs_are_allowed( const scan_result_t& first ) {
			if( !( first.m_packs.size( ) == 7 && find_pack( first, "textures" ).m_unlisted.empty( ) &&
			       run_allowed( find_pack( first, "textures" ) ) &&
			       find_pack( first, "vmt" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			       find_pack( first, "unlisted" ).m_unlisted == "materials/other/wall.vtf" &&
			       find_pack( first, "packed" ).m_unlisted.empty( ) &&
			       find_pack( first, "mixed" ).m_unlisted == "models/c.phy" &&
			       find_pack( first, "stray" ).m_unlisted == "scripts/a.nut" &&
			       find_pack( first, "broken" ).m_unlisted == "bad.vpk" && !run_allowed( find_pack( first, "broken" ) ) &&
			       mounted_names( first.m_mounts ) == "textures+,vmt,unlisted,packed+,mixed," &&
			       find_pack( first, "mixed" ).m_physics_file == "models/c.phy" &&
			       find_pack( first, "textures" ).m_physics_file.empty( ) ) )
				return false;

			return true;
		}

		// an approved pack is allowed as well.
		bool approval_allows_a_pack( scan_job_t& job, const scan_result_t& first ) {
			std::vector< approved_file_t > files;

			for( const manifest_file_t& file : find_pack( first, "unlisted" ).m_manifest )
				files.push_back( { file.m_path.c_str( ), file.m_hash.c_str( ) } );

			const approved_pack_t list[]{ { "unlisted", files.data( ), files.size( ) }, { nullptr, nullptr, 0 } };
			job.m_approved_list         = list;
			const scan_result_t approve = scan( job );

			return run_allowed( find_pack( approve, "unlisted" ) ) &&
			       mounted_names( approve.m_mounts ) == "textures+,vmt,unlisted+,packed+,mixed,";
		}

		// a mounted pack that gains another file is marked at the next scan, a list-only read too.
		bool gained_file_is_marked( const TempFolder& folder, scan_job_t& job, const scan_result_t& first ) {
			job.m_approved_list = nullptr;
			job.m_mounted       = first.m_mounts;
			if( !write_in( folder, "modpacks/textures/materials/models/props/metal_box.vmt", "x" ) )
				return false;

			job.m_order = parse_order( "textures:1" );

			const scan_result_t gained = scan( job );

			if( !( find_pack( gained, "textures" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			       mounted_names( gained.m_mounts ) == "textures," ) )
				return false;

			// a list-only read finds it too.
			job.m_list_only            = true;
			const scan_result_t listed = scan( job );

			return find_pack( listed, "textures" ).m_unlisted == "materials/models/props/metal_box.vmt" &&
			       listed.m_mounts.empty( );
		}

		// a modpack loads in Run mode without approval only while every file it supplies, loose or in its
		// VPKs, is an allowed texture; a VPK that can't be read can't be vouched for.
		bool test_run_allowed( ) {
			const TempFolder folder{ "modpacks_run_allowed" };
			bool             passed = write_run_allowed_packs( folder );

			// scan them all on.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "textures:1,vmt:1,unlisted:1,packed:1,mixed:1,stray:1,broken:1" );
			const scan_result_t first = scan( job );

			passed = passed && only_texture_packs_are_allowed( first );

			if( !passed )
				return false;

			passed = approval_allows_a_pack( job, first );

			return passed && gained_file_is_marked( folder, job, first );
		}

		// Modpacks with an engine that mounts nothing,
		// its scans on the worker, fed frames until it is idle.
		struct reload_rig_t {
			Config                     m_config;
			Events                     m_events;
			AssetMounts                m_mounts;
			Modpacks                   m_modpacks;
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;
			std::size_t                m_restarts{ };
			std::size_t                m_told{ };
			bool                       m_run_going{ };
			const approved_pack_t*     m_approved_list{ };

			static AssetMounts* mounts_of( void* context ) {
				return &static_cast< reload_rig_t* >( context )->m_mounts;
			}

			static bool count_restart( void* context ) {
				++static_cast< reload_rig_t* >( context )->m_restarts;
				return true;
			}

			static void count_told( void* context ) {
				++static_cast< reload_rig_t* >( context )->m_told;
			}

			static bool record_command( void* context, const char* command ) {
				static_cast< reload_rig_t* >( context )->m_commands.emplace_back( command );
				return true;
			}

			static bool run_going( void* context ) {
				return static_cast< reload_rig_t* >( context )->m_run_going;
			}

			bool install( const char* folder ) {
				modpacks_sources_t sources{ };
				sources.m_approved_list = m_approved_list;
				sources.m_config        = &m_config;
				sources.m_events        = &m_events;
				sources.m_user_data     = folder;
				sources.m_context       = this;
				sources.m_mounts        = &mounts_of;
				sources.m_restart       = &count_restart;
				sources.m_run           = &record_command;
				sources.m_run_going     = &run_going;

				sources.m_changed         = &count_told;
				sources.m_changed_context = this;

				return m_config.load( folder ) && m_modpacks.install( sources );
			}

			// frames until the scan came back and its change applied.
			bool settle( ) {
				for( int frame = 0; frame < 5000; ++frame ) {
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

					if( !m_modpacks.busy( ) )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
				}

				return false;
			}

			std::size_t reloads( ) const noexcept {
				return m_commands.size( ) + m_restarts;
			}

			// frames until the state says this; false if it never does.
			bool until_state( const char* text ) {
				for( int frame = 0; frame < 5000; ++frame ) {
					m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );

					if( m_modpacks.state_text( ).find( text ) != std::string::npos )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
				}

				return false;
			}
		};

		// BLAKE3 of the files the tests write, worked out apart from
		// the client's BLAKE3: "\"UnlitGeneric\" {}" and "hello".
		constexpr const char* unlit_vmt_blake3{ "d002b109d2b57efe4d136ba6bc0540169b5c60ca13bd4418adf1130fdca8981c" };
		constexpr const char* hello_blake3{ "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f" };

		// a pack's manifest as "<path> <hash>" lines.
		std::string manifest_lines( const pack_info_t& pack ) {
			std::string out;

			for( const manifest_file_t& file : pack.m_manifest )
				out += file.m_path + " " + file.m_hash + "\n";

			return out;
		}

		// the three packs' files and hashes, as worked out apart from the client.
		bool first_manifests_match( const scan_result_t& first ) {
			if( !( first.m_packs.size( ) == 3 && first.m_hashes.size( ) == 6 &&
			       manifest_lines( find_pack( first, "loose" ) ) ==
			           std::string{ "materials/a.vmt " } + unlit_vmt_blake3 + "\nreadme.txt " + hello_blake3 + "\n" &&
			       find_pack( first, "loose" ).m_manifest_hash ==
			           "1088896cd466acde1d9596820d0528977df5b25f863c0cf831a7bd24994e1b1f" &&
			       manifest_lines( find_pack( first, "hats.vpk" ) ) ==
			           "hats.vpk 3ebfede470ff0c8b39a7fe4569554df25e1edff0d64d65cac8aaf84d7f94e55b\n" &&
			       find_pack( first, "hats.vpk" ).m_manifest_hash ==
			           "8c8132b2b7ef1298d756e5e80950504040b13b072419b7575ef4ca27101d0618" &&
			       manifest_lines( find_pack( first, "set_dir.vpk" ) ) ==
			           "set_000.vpk b8e72dedf9de24eb511c3356e59612c4c42bc33eccbbc0504469201aaf77f970\n"
			           "set_001.vpk 4acef841778fe6beaa09c57aab8bbc18dc3a3614934627f24bec7934d52fb23b\n"
			           "set_dir.vpk da677ac0d8def71c9b013d5a6d4ca8749d513d2e5d94d0b3ad9acdc0f3399166\n" &&
			       find_pack( first, "set_dir.vpk" ).m_manifest_hash ==
			           "b4d4785e680f78cc17e6399b39c6b7aae1d03f0eeec7b64ce055ae5918115e01" ) )
				return false;

			return true;
		}

		// whether every pack has the same manifest hash in the other scan.
		bool same_manifests( const scan_result_t& first, const scan_result_t& result ) {
			return std::all_of( first.m_packs.begin( ), first.m_packs.end( ), [ & ]( const pack_info_t& pack ) {
				return find_pack( result, pack.m_name.c_str( ) ).m_manifest_hash == pack.m_manifest_hash;
			} );
		}

		// a manifest holds every physical file with its BLAKE3 hash, a split VPK's directory file and each
		// archive once, and its own hash is BLAKE3 of "<path> <hash>" lines; all values worked out apart.
		bool test_manifest_blake3( ) {
			const TempFolder folder{ "modpacks_blake3" };
			bool             passed = write_in( folder, "modpacks/loose/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			              write_in( folder, "modpacks/loose/readme.txt", "hello" ) &&
			              write_in( folder, "modpacks/hats.vpk",
			                        write_vpk_directory( { { "materials/one.vmt", 1, 3, 0 } } ) + "one" ) &&
			              write_in( folder, "modpacks/set_dir.vpk",
			                        write_vpk_directory( { { "materials/two.vtf", 2, 4, 0 } } ) ) &&
			              write_in( folder, "modpacks/set_000.vpk", "twooo" ) &&
			              write_in( folder, "modpacks/set_001.vpk", "more" );

			// a folder pack, a single VPK and a split VPK, all on.
			scan_job_t job;
			job.m_packs_folder = folder.file( "modpacks" );
			job.m_cache_folder = folder.file( "cache" );
			job.m_order        = parse_order( "loose:1,hats.vpk:1,set_dir.vpk:1" );

			const scan_result_t first = scan( job );

			passed = passed && first_manifests_match( first );

			if( !passed )
				return false;

			// unchanged: the same manifests, from the cache and read afresh.
			job.m_hashes               = first.m_hashes;
			const scan_result_t cached = scan( job );
			job.m_hashes.clear( );
			const scan_result_t fresh = scan( job );

			passed = passed && same_manifests( first, cached ) && same_manifests( first, fresh );

			// an edit: a new manifest for that modpack only.
			passed                     = passed && write_in( folder, "modpacks/loose/readme.txt", "hello again" );
			job.m_hashes               = first.m_hashes;
			const scan_result_t edited = scan( job );

			return passed &&
			       find_pack( edited, "loose" ).m_manifest_hash ==
			           "76817995612fc9faec96d9a94276fb9103ad85a8b6d19e0923c8ae570cccf412" &&
			       find_pack( edited, "set_dir.vpk" ).m_manifest_hash ==
			           find_pack( first, "set_dir.vpk" ).m_manifest_hash;
		}

		// a modpack is approved by its content: every file's path and
		// hash exactly as on the list, whatever its name. the reason names
		// the first file that differs from an approved one of its name.
		bool test_approval( ) {
			// an approved list with one pack of two files.
			const manifest_t      manifest{ { "materials/a.vmt", "11" }, { "materials/b.vtf", "22" } };
			const approved_file_t files[]{ { "materials/a.vmt", "11" }, { "materials/b.vtf", "22" } };
			const approved_pack_t list[]{ { "textures", files, 2 }, { nullptr, nullptr, 0 } };
			const approved_pack_t empty[]{ { nullptr, nullptr, 0 } };
			std::string           why;
			const bool            same    = approved( list, "renamed", manifest, why ) && why.empty( );
			const bool            unknown = !approved( empty, "textures", manifest, why ) &&
			                     why == "it isn't on the approved list";

			// an edited, added, missing or unread file is refused, named.
			manifest_t changed  = manifest;
			changed[ 1 ].m_hash = "33";
			const bool edited   = !approved( list, "textures", changed, why ) &&
			                    why == "materials/b.vtf differs from the approved version" &&
			                    !approved( list, "other", changed, why ) && why == "it isn't on the approved list";
			manifest_t added = manifest;
			added.push_back( { "readme.txt", "44" } );
			const bool more = !approved( list, "textures", added, why ) &&
			                  why == "readme.txt isn't in the approved version";
			const bool missing = !approved( list, "textures", { manifest[ 1 ] }, why ) &&
			                     why == "materials/a.vmt is missing from the approved version";
			manifest_t unread = manifest;
			unread[ 0 ].m_hash.clear( );
			const bool unreadable = !approved( list, "textures", unread, why ) &&
			                        why == "materials/a.vmt couldn't be read";

			// the hash names the content: BLAKE3 of "materials/a.vmt 11\nmaterials/b.vtf 22\n"
			// (worked out apart from the client's BLAKE3); the list entry pastes back.
			const bool hashed = manifest_hash( manifest ) ==
			                        "2f5318e0bac7e5376e7a1a5eebfaac48cd87c457e55d7b0794b992d1dd706b7d" &&
			                    manifest_hash( manifest ) != manifest_hash( changed );
			const std::vector< std::string > entry = approved_entry( "My pack", manifest );

			const bool pasted = entry.size( ) == 7 && entry[ 1 ] == "constexpr approved_file_t pack_my_pack_files[]{" &&
			                    entry[ 2 ] == "    { \"materials/a.vmt\", \"11\" }," &&
			                    entry[ 6 ] == "{ \"My pack\", pack_my_pack_files, std::size( pack_my_pack_files ) },";

			// the client's own list is a valid, ended list.
			const bool shipped = approved_modpacks( ) != nullptr &&
			                     !approved( approved_modpacks( ), "textures", manifest, why );

			return same && unknown && edited && more && missing && unreadable && hashed && pasted && shipped;
		}

		// a modpack of the community's verified VPKs is approved, alone, with others of them or with a readme and
		// allowed textures; not when one is another VPK, or with any other loose file.
		bool test_verified_packs( ) {
			const manifest_file_t taunts{ "pak01_dir.vpk", "11", 0xc44679dc };
			const manifest_file_t maps{ "pak02_dir.vpk", "22", 0x166b721c };
			const manifest_file_t other{ "pak03_dir.vpk", "33", 0x12345678 };
			const manifest_file_t archive{ "pak01_000.vpk", "44", 0x12345678 };
			const manifest_file_t readme{ "readme.txt", "55" };
			const manifest_file_t allowed{ "materials/models/props/metal_box.vtf", "66" };
			const manifest_file_t wall{ "materials/other/wall.vtf", "77" };

			const bool verified = verified_pack( { taunts } ) && verified_pack( { taunts, maps } ) &&
			                      verified_pack( { allowed, taunts, readme } );
			const bool refused = !verified_pack( { other } ) && !verified_pack( { taunts, other } ) &&
			                     !verified_pack( { archive, taunts } ) && !verified_pack( { wall, taunts } );

			return verified && refused && !verified_pack( { readme } ) && !verified_pack( { } ) && !verified_vpk( 0 );
		}

		// the scan gives a VPK in a manifest the CRC-32 of its bytes, the next scan the kept one; a loose file has none.
		bool test_scan_vpk_crc( ) {
			const TempFolder folder{ "modpacks_vpk_crc" };
			std::string      error;
			if( !( write_in( folder, "modpacks/alpha/materials/a.vmt", "x" ) &&
			       build_vpk( folder.file( "modpacks/alpha" ), { { "materials/a.vmt", { "materials/a.vmt", 1, 0 } } },
			                  folder.file( "modpacks/alpha/pak01" ), error ) ) )
				return false;

			std::uint32_t crc{ };
			if( !file_crc32( folder.file( "modpacks/alpha/pak01_dir.vpk" ), crc ) )
				return false;

			scan_job_t job;
			job.m_packs_folder         = folder.file( "modpacks" );
			job.m_cache_folder         = folder.file( "cache" );
			job.m_order                = parse_order( "alpha:1" );
			const scan_result_t first  = scan( job );
			job.m_hashes               = first.m_hashes;
			const scan_result_t second = scan( job );

			for( const scan_result_t* result : { &first, &second } ) {
				const manifest_t& manifest = result->m_packs[ 0 ].m_manifest;
				if( !( manifest.size( ) == 3 && manifest[ 0 ].m_crc == 0 && manifest[ 2 ].m_path == "pak01_dir.vpk" &&
				       manifest[ 2 ].m_crc == crc && !result->m_packs[ 0 ].m_approved ) )
					return false;
			}

			return true;
		}

		// a change that only takes mounts out takes just those out, in
		// a map at once for those that don't stream.
		bool test_removal( ) {
			// four mounts, the third one streaming.
			mount_t one     = make_mount( "alpha", "cache/alpha_1", 1, { { "materials/a.vtf", 10, 1 } } );
			mount_t two     = make_mount( "beta", "cache/beta_2", 2, { { "materials/b.vtf", 10, 1 } } );
			mount_t three   = make_mount( "beta", "cache/beta_3", 3, { { "sound/b.wav", 10, 1 } } );
			three.m_streams = true;
			mount_t four    = make_mount( "gamma", "cache/gamma_4", 4, { { "materials/c.vtf", 10, 1 } } );

			const std::vector< mount_t > all{ one, two, three, four };

			// which changes only take mounts out, and which leave.
			const bool only = removal_only( all, { one, four } ) && removal_only( all, all ) &&
			                  removal_only( all, { } ) && !removal_only( all, { four, one } ) &&
			                  !removal_only( { one }, { one, two } );
			const bool out = leaving( all, { one, four } ) == std::vector< std::size_t >{ 1, 2 } &&
			                 leaving( all, all ).empty( ) &&
			                 leaving( { one, two }, { four, two } ) == std::vector< std::size_t >{ 0 };

			// a middle mount comes out alone: the one in front stays.
			const changes_t some{ };

			const bool middle = apply_wait( all, { one, three, four }, some, false, true, false ) == wait_t::none &&
			                    apply_wait( all, { one, four }, some, false, true, false ) == wait_t::streaming;
			const std::vector< mount_t > now = removal_now( all, { one, four } );

			const bool partial = now.size( ) == 3 && same_mount( now[ 0 ], one ) && same_mount( now[ 1 ], three ) &&
			                     same_mount( now[ 2 ], four ) && removal_now( { one }, { two } ).size( ) == 1;

			return only && out && middle && partial;
		}

		// a mounted modpack's manifest is every file in its folder
		// with its hash, read again only when a file changed; it is approved
		// only while it is exactly as on the list.
		bool test_scan_approval( ) {
			const TempFolder folder{ "modpacks_approval" };
			if( !( write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			       write_in( folder, "modpacks/alpha/readme.txt", "hello" ) &&
			       write_in( folder, "modpacks/beta/materials/b.vmt", "beta" ) ) )
				return false;

			// two packs, alpha as on the list.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 }, { "readme.txt", hello_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 2 }, { nullptr, nullptr, 0 } };

			// scan both: only alpha is approved.
			scan_job_t job;
			job.m_packs_folder        = folder.file( "modpacks" );
			job.m_cache_folder        = folder.file( "cache" );
			job.m_order               = parse_order( "alpha:1,beta:1" );
			job.m_approved_list       = list;
			const scan_result_t first = scan( job );
			if( !( first.m_packs.size( ) == 2 && first.m_packs[ 0 ].m_approved &&
			       first.m_packs[ 0 ].m_manifest.size( ) == 2 &&
			       first.m_packs[ 0 ].m_manifest_hash == manifest_hash( first.m_packs[ 0 ].m_manifest ) &&
			       !first.m_packs[ 1 ].m_approved && first.m_packs[ 1 ].m_approval == "it isn't on the approved list" &&
			       first.m_mounts.size( ) == 2 && first.m_mounts[ 0 ].m_run_allowed &&
			       !first.m_mounts[ 1 ].m_run_allowed && first.m_hashes.size( ) == 3 ) )
				return false;

			// a pack that is off isn't read, nor approved.
			job.m_order                  = parse_order( "alpha:1,beta:0" );
			job.m_hashes                 = first.m_hashes;
			const scan_result_t switched = scan( job );

			if( !( switched.m_packs[ 0 ].m_approved && switched.m_packs[ 1 ].m_manifest.empty( ) &&
			       !switched.m_packs[ 1 ].m_approved && switched.m_hashes.size( ) == 2 ) )
				return false;

			// the readme changed: no longer the approved modpack.
			if( !write_in( folder, "modpacks/alpha/readme.txt", "hello again" ) )
				return false;

			job.m_hashes               = switched.m_hashes;
			const scan_result_t edited = scan( job );

			return !edited.m_packs[ 0 ].m_approved &&
			       edited.m_packs[ 0 ].m_approval == "readme.txt differs from the approved version" &&
			       !edited.m_mounts[ 0 ].m_run_allowed;
		}

		// the names of the packs warned about in Run mode, each followed by ','.
		std::string warned_packs( reload_rig_t& rig ) {
			std::string names;

			for( const pack_info_t& pack : rig.m_modpacks.packs( ) ) {
				if( run_warned( pack ) )
					names += pack.m_name + ",";
			}

			return names;
		}

		// every modpack stays mounted in Run mode; one that isn't approved and holds more than allowed textures
		// is named by unapproved_mounted (the badge's unverified reason) and warned, in Practice too.
		bool test_run_mode_modpacks( ) {
			const TempFolder folder{ "modpacks_run_mode" };
			bool             passed = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			              write_in( folder, "modpacks/beta/materials/b.vmt", "beta" ) &&
			              write_in( folder, "modpacks/beta/sound/b.wav", "sound" ) &&
			              write_in( folder, "modpacks/beta/b.phy", "collision" ) &&
			              write_in( folder, "modpacks/gamma/materials/models/props/metal_box.vtf", "gamma" );

			// alpha approved, beta with a collision file, gamma only an allowed texture.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 1 }, { nullptr, nullptr, 0 } };
			reload_rig_t          rig;
			rig.m_approved_list = list;

			passed = passed && rig.install( folder.path( ) );
			if( !passed )
				return false;

			// Practice, in a map: all on and mounted, beta not approved.
			rig.m_modpacks.set_enabled( true );
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			passed = rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			         rig.m_modpacks.set_pack_enabled( "gamma", true ) && rig.settle( ) &&
			         rig.m_modpacks.set_pack_enabled( "beta", true ) && rig.settle( ) &&
			         rig.m_modpacks.unapproved_mounted( ) == "beta";
			const std::size_t first_reloads = rig.reloads( );

			// Run mode: nothing is taken out or reloaded; beta is noted.
			rig.m_modpacks.set_approved_only( true );

			for( int frame = 0; frame < 10; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );

			const bool kept = passed && rig.reloads( ) == first_reloads && !rig.m_modpacks.busy( ) &&
			                  rig.m_modpacks.mounted( ) && rig.m_modpacks.unapproved_mounted( ) == "beta";

			// beta is warned in Run mode and in Practice alike; alpha (approved) and gamma
			// (allowed textures) never.

			const bool note = warned_packs( rig ) == "beta,";

			// a reload in Run mode keeps beta mounted.
			const bool again = kept && note && rig.m_modpacks.reload( ) && rig.settle( ) &&
			                   rig.m_modpacks.unapproved_mounted( ) == "beta";

			// Practice again: still mounted and still warned.
			rig.m_modpacks.set_approved_only( false );
			passed = again && rig.m_modpacks.unapproved_mounted( ) == "beta" && warned_packs( rig ) == "beta,";
			if( !passed )
				std::printf( "    modpacks run mode: reloads %d kept %d note %d again %d, unapproved %s, %d reloads\n",
				             static_cast< int >( first_reloads ), kept, note, again,
				             rig.m_modpacks.unapproved_mounted( ).c_str( ), static_cast< int >( rig.reloads( ) ) );

			rig.m_modpacks.remove( );
			return passed;
		}

		void append_name( void* context, const std::string& name, const std::string& ) {
			*static_cast< std::string* >( context ) += name + ",";
		}

		// the mounted packs' names, each followed by ','.
		std::string mounted_packs( reload_rig_t& rig ) {
			std::string names;
			rig.m_modpacks.visit_mounted( &append_name, &names );

			return names;
		}

		// why delta's row says it isn't loaded.
		std::string delta_refusal( reload_rig_t& rig ) {
			for( const pack_info_t& pack : rig.m_modpacks.packs( ) ) {
				if( pack.m_name == "delta" )
					return pack.m_run_refusal;
			}

			return "missing";
		}

		// a modpack with a collision file isn't mounted in Run mode,
		// approved or not, and loads again in Practice; its row says why in Run
		// mode only. the other packs stay.
		bool test_run_refuses_physics( ) {
			const TempFolder folder{ "modpacks_physics" };
			bool             passed = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			              write_in( folder, "modpacks/delta/models/d.mdl", "model" ) &&
			              write_in( folder, "modpacks/delta/models/props/d.phy", "collision" );

			// alpha approved, delta with a collision file.
			const approved_file_t files[]{ { "materials/a.vmt", unlit_vmt_blake3 } };
			const approved_pack_t list[]{ { "alpha", files, 1 }, { nullptr, nullptr, 0 } };
			reload_rig_t          rig;
			rig.m_approved_list = list;

			passed = passed && rig.install( folder.path( ) );
			if( !passed )
				return false;

			// what is mounted, and what delta's row says.

			// Practice: both mount.
			rig.m_modpacks.set_enabled( true );
			passed = rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			         rig.m_modpacks.set_pack_enabled( "delta", true ) && rig.settle( ) &&
			         mounted_packs( rig ) == "alpha,delta," && delta_refusal( rig ).empty( );

			// Run mode: delta is out, alpha stays, and the row says why.
			rig.m_modpacks.set_approved_only( true );
			passed = passed && rig.settle( ) && mounted_packs( rig ) == "alpha," &&
			         delta_refusal( rig ) ==
			             "Not loaded in Run mode: changes physics (models/props/d.phy). It loads in Practice mode.";

			// a reload in Run mode keeps it out; Practice mounts it again.
			passed = passed && rig.m_modpacks.reload( ) && rig.settle( ) && mounted_packs( rig ) == "alpha,";
			rig.m_modpacks.set_approved_only( false );

			passed = passed && rig.settle( ) && mounted_packs( rig ) == "alpha,delta," && delta_refusal( rig ).empty( );
			if( !passed )
				std::printf( "    modpacks physics: mounted %s refusal %s\n", mounted_packs( rig ).c_str( ),
				             delta_refusal( rig ).c_str( ) );

			rig.m_modpacks.remove( );
			return passed;
		}

		// one apply that changes several files restarts the level once, in a
		// map only; an apply that changed nothing restarts nothing.
		bool test_apply_reloads_level( ) {
			const TempFolder folder{ "modpacks_reload" };
			bool             passed = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			              write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 100, 'a' ) );

			// one pack of a material and a texture.
			reload_rig_t rig;

			passed = passed && rig.install( folder.path( ) );
			if( !passed )
				return false;

			// switched on in the menu: the list is read, nothing mounted yet.
			rig.m_modpacks.set_enabled( true );
			passed = rig.settle( ) && rig.reloads( ) == 0;

			// in a single player map, the modpack goes on: two files, one restart.
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			passed = passed && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) && rig.m_modpacks.mounted( ) &&
			         rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "restart_level" && rig.m_restarts == 0 &&
			         rig.m_modpacks.state_text( ).find( "Restarted the level" ) != std::string::npos;

			// Reload with nothing changed: no restart.
			passed = passed && rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 1;

			// both files changed in a chamber: the Restart key's path, once.
			rig.m_state.m_challenge_mode = true;

			passed = passed && write_in( folder, "modpacks/alpha/materials/a.vmt", "\"LightmappedGeneric\" {}" ) &&
			         write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 200, 'b' ) ) &&
			         rig.m_modpacks.reload( ) && rig.settle( ) && rig.m_restarts == 1 && rig.m_commands.size( ) == 1;

			// a coop guest: the host restarts it, the state says so.
			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_coop_role      = coop_role_t::guest;

			passed = passed && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 300, 'c' ) ) &&
			         rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 2 &&
			         rig.m_modpacks.state_text( ).find( "host restarts the level" ) != std::string::npos;

			// in the menu: a change and switching it off restart nothing.
			rig.m_state = { };
			passed      = passed && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 400, 'd' ) ) &&
			         rig.m_modpacks.reload( ) && rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", false ) &&
			         rig.settle( ) && !rig.m_modpacks.mounted( ) && rig.reloads( ) == 2;
			rig.m_modpacks.remove( );

			return passed;
		}

		// a change "Apply changes on their own" finds during a run never restarts the level: it applies at the next
		// load. the player's own Reload still restarts it, and without a run the watch's change does too.
		bool test_watch_waits_for_load( ) {
			const TempFolder folder{ "modpacks_run" };
			bool             passed = write_in( folder, "modpacks/alpha/materials/a.vmt", "\"UnlitGeneric\" {}" ) &&
			              write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 100, 'a' ) );

			// alpha on in a map: one restart.
			reload_rig_t rig;

			passed = passed && rig.install( folder.path( ) );
			if( !passed )
				return false;

			rig.m_modpacks.set_enabled( true );
			copy_text( rig.m_state.m_map, "sp_a1_intro3" );
			passed = passed && rig.settle( ) && rig.m_modpacks.set_pack_enabled( "alpha", true ) && rig.settle( ) &&
			         rig.reloads( ) == 1;

			// a run goes: the watch's change waits, nothing restarts, and the client hears of it already.
			rig.m_run_going = true;
			rig.m_told      = 0;
			passed          = passed && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 200, 'b' ) );
			rig.m_modpacks.reload_changed( );
			const bool held = passed && rig.until_state( "Applies at the next load" ) && rig.m_modpacks.busy( ) &&
			                  rig.reloads( ) == 1 && rig.m_told > 0;

			// still waiting a while later, the run still going.
			for( int frame = 0; frame < 30; ++frame )
				rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );

			const bool waits = held && rig.m_modpacks.busy( ) && rig.reloads( ) == 1;

			// the next map loads: the change applies once it is in, without a restart.
			rig.m_state.m_loading = true;
			rig.m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &rig.m_state } );
			rig.m_state.m_loading = false;
			copy_text( rig.m_state.m_map, "sp_a1_intro4" );
			const bool applied = waits && rig.settle( ) && rig.reloads( ) == 1 &&
			                     rig.m_modpacks.state_text( ).find( "Reloaded" ) != std::string::npos &&
			                     rig.m_modpacks.state_text( ).find( "Restarted" ) == std::string::npos;

			// the player's own Reload during the run restarts the level, as ever.
			passed = applied && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 300, 'c' ) ) &&
			         rig.m_modpacks.reload( ) && rig.settle( ) && rig.reloads( ) == 2;

			// no run: the watch's change restarts the level at once.
			rig.m_run_going = false;
			passed          = passed && write_in( folder, "modpacks/alpha/materials/a.vtf", std::string( 400, 'd' ) );
			rig.m_modpacks.reload_changed( );
			passed = passed && rig.settle( ) && rig.reloads( ) == 3;
			rig.m_modpacks.remove( );

			return passed;
		}

		constexpr test_t tests[]{
		    { "modpacks allowed textures", &test_allowed_textures },
		    { "modpacks allowed in Run mode", &test_run_allowed },
		    { "modpacks refuse physics in Run mode", &test_run_refuses_physics },
		    { "modpacks apply reloads the level once", &test_apply_reloads_level },
		    { "modpacks watch waits for the next load in a run", &test_watch_waits_for_load },
		    { "modpacks approval", &test_approval },
		    { "modpacks verified by the community", &test_verified_packs },
		    { "modpacks scan VPK checksum", &test_scan_vpk_crc },
		    { "modpacks manifest blake3", &test_manifest_blake3 },
		    { "modpacks removal", &test_removal },
		    { "modpacks scan approval", &test_scan_approval },
		    { "modpacks run mode", &test_run_mode_modpacks },
		};
	}

	const add_tests_t add{ tests };
}
