#include "tests.h"
#include "address.h"
#include "config.h"
#include "visuals/crosshair_scale.h"
#include "detour.h"
#include "engine_signatures.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "visuals/hold_fov.h"
#include "pattern.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "signature_patch.h"
#include "visuals/splitscreen_fullscreen.h"
#include "visuals/viewmodel_restore.h"
#include "visuals/viewmodel_shadow.h"
#include "fixes_test_support.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		// one copy of the layout update as build 23973718 has it (docs/re/fov.md):
		// the ConVarRef( "cl_fov" ) construction at 0x40 and the SetValue
		// through it at 0x100, with the name and the ref in the same image.
		struct fov_image_t {
			static constexpr std::size_t construct{ 0x40 };
			static constexpr std::size_t write{ 0x100 };
			static constexpr std::size_t name{ 0x500 };
			static constexpr std::size_t reference{ 0x520 };

			std::vector< std::uint8_t > bytes = std::vector< std::uint8_t >( 0x600, 0xcc );

			fov_image_t( ) {
				const std::uint8_t construct_bytes[]{ 0xf6, 0x05, 0, 0,    0, 0, 0x01, 0x75, 0x16,
				                                      0x83, 0x0d, 0, 0,    0, 0, 0x01, 0x68, 0,
				                                      0,    0,    0, 0xb9, 0, 0, 0,    0,    0xe8 };
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0,    0,    0,    0,    0x8b, 0x11, 0xf3,
				                                  0x0f, 0x10, 0x45, 0xf8, 0x8b, 0x42, 0x08, 0x83, 0xc4,
				                                  0x14, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &bytes[ construct ], construct_bytes, sizeof( construct_bytes ) );
				std::memcpy( &bytes[ write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &bytes[ name ], "cl_fov", 7 );
				put( construct + 17, address( name ) );
				put( construct + 22, address( reference ) );
				put( write + 2, address( reference ) );
			}

			std::uintptr_t address( std::size_t offset ) const noexcept {
				return reinterpret_cast< std::uintptr_t >( bytes.data( ) + offset );
			}

			void put( std::size_t offset, std::uintptr_t value ) noexcept {
				std::memcpy( &bytes[ offset ], &value, sizeof( value ) );
			}

			Address find( const game::fixes_signatures_t& signatures ) const noexcept {
				return cvar_write_call( bytes.data( ), bytes.data( ), bytes.data( ) + bytes.size( ),
				                        signatures.fov_search_length, held_write( signatures, held_cvar_t::fov ) );
			}
		};

		// the same copy with the cl_viewmodelfov write after it, as the game's second copy is (docs/re/fov.md): three
		// ConVarRefs built with the shared tail, the named one at 0x80 and its SetValue at 0x140.
		struct viewmodel_image_t : fov_image_t {
			static constexpr std::size_t viewmodel_construct{ 0x80 };
			static constexpr std::size_t desired_construct{ 0xc0 };
			static constexpr std::size_t viewmodel_write{ 0x140 };
			static constexpr std::size_t viewmodel_name{ 0x540 };
			static constexpr std::size_t viewmodel_reference{ 0x560 };

			viewmodel_image_t( ) {
				const std::uint8_t tail[]{ 0x68, 0, 0, 0, 0, 0xb9, 0, 0, 0, 0, 0xe8 };
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0,    0,    0,    0,    0x8b, 0x11,
				                                  0xf3, 0x0f, 0x10, 0x45, 0xf4, 0x8b, 0x42, 0x08,
				                                  0x51, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &bytes[ viewmodel_construct ], tail, sizeof( tail ) );
				std::memcpy( &bytes[ desired_construct ], tail, sizeof( tail ) );
				std::memcpy( &bytes[ viewmodel_write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &bytes[ viewmodel_name ], "cl_viewmodelfov", 16 );
				std::memcpy( &bytes[ viewmodel_name + 0x10 ], "fov_desired", 12 );
				put( viewmodel_construct + 1, address( viewmodel_name ) );
				put( viewmodel_construct + 6, address( viewmodel_reference ) );
				put( desired_construct + 1, address( viewmodel_name + 0x10 ) );
				put( desired_construct + 6, address( viewmodel_reference + 8 ) );
				put( viewmodel_write + 2, address( viewmodel_reference ) );
			}

			Address find_viewmodel( const game::fixes_signatures_t& signatures ) const noexcept {
				return cvar_write_call( bytes.data( ), bytes.data( ), bytes.data( ) + bytes.size( ),
				                        signatures.fov_search_length,
				                        held_write( signatures, held_cvar_t::viewmodel_fov ) );
			}
		};

		// -- hold_fov --

		// the Windows fov entries, the layout ones aside.
		game::fixes_signatures_t fov_signatures( ) {
			game::fixes_signatures_t signatures{ };
			signatures.fov_search_length  = 0x400;
			signatures.fov_cvar_ref       = "F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_fov_cvar_name = 17;
			signatures.xref_fov_cvar_ref  = 22;
			signatures.fov_write          = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 FF D0";
			signatures.xref_fov_write_ref = 2;
			signatures.fov_write_call     = 24;
			signatures.fov_write_skip     = "58 90";

			return signatures;
		}

		// the patch is the call from fov_write_call to the end and as many replacement bytes; a wildcard there or a
		// length that differs is refused.
		bool fov_patch_holds( const game::fixes_signatures_t& signatures ) {
			std::vector< std::uint8_t > original, skip;

			if( !cvar_write_patch( held_write( signatures, held_cvar_t::fov ), original, skip ) ||
			    original != std::vector< std::uint8_t >{ 0xff, 0xd0 } ||
			    skip != std::vector< std::uint8_t >{ 0x58, 0x90 } )
				return false;

			game::fixes_signatures_t wrong = signatures;
			wrong.fov_write_skip           = "90 90 90";

			if( cvar_write_patch( held_write( wrong, held_cvar_t::fov ), original, skip ) )
				return false;

			wrong.fov_write_skip = "58 ?";

			if( cvar_write_patch( held_write( wrong, held_cvar_t::fov ), original, skip ) )
				return false;

			// the viewmodel fields are empty here: nothing to patch.
			if( cvar_write_patch( held_write( signatures, held_cvar_t::viewmodel_fov ), original, skip ) )
				return false;

			return true;
		}

		// the shipped Windows values are exactly these; Linux has its own (docs/re/fov.md).
		bool fov_values_shipped( const game::fixes_signatures_t& signatures ) {
			// the table in use is the Windows one when its patch is Windows' pop eax; nop.
			const game::fixes_signatures_t& windows = game::portal2_fixes_signatures( );
			if( windows.fov_write && windows.fov_write_skip && std::strcmp( windows.fov_write_skip, "58 90" ) == 0 &&
			    ( std::strcmp( windows.fov_write, signatures.fov_write ) != 0 ||
			      std::strcmp( windows.fov_cvar_ref, signatures.fov_cvar_ref ) != 0 ||
			      windows.xref_fov_cvar_name != 17 || windows.xref_fov_cvar_ref != 22 ||
			      windows.xref_fov_write_ref != 2 || windows.fov_write_call != 24 ||
			      windows.fov_search_length != 0x400 ) )
				return false;

			return true;
		}

		// the write is found in the copy, also beside another ConVarRef.
		bool fov_write_found( const game::fixes_signatures_t& signatures ) {
			// the plain copy, and nothing with no entries.
			{
				const fov_image_t image;

				if( image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;

				if( image.find( game::fixes_signatures_t{ } ) )
					return false;
			}

			return true;
		}

		// every copy that leaves a doubt about the write is refused.
		bool fov_write_refused( const game::fixes_signatures_t& signatures ) {
			{
				// another ConVarRef built in the same copy (cl_viewmodelfov,
				// fov_desired on Linux) is passed over for the one named cl_fov.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::construct + 0x60 ], &image.bytes[ fov_image_t::construct ],
				             27 );
				std::memcpy( &image.bytes[ fov_image_t::name + 0x10 ], "cl_viewmodelfov", 16 );
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name + 0x10 ) );

				if( image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;

				// two named cl_fov: which one the write uses is unknown.
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name ) );

				if( image.find( signatures ) )
					return false;
			}

			{
				// another cvar's ref.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::name ], "cl_fob", 7 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the write goes through some other ref.
				fov_image_t image;
				image.put( fov_image_t::write + 2, image.address( fov_image_t::reference + 8 ) );

				if( image.find( signatures ) )
					return false;
			}

			{
				// a second write in the copy: which one is cl_fov's is unknown.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::write + 0x80 ], &image.bytes[ fov_image_t::write ], 26 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the ref lies outside the module.
				fov_image_t image;
				image.put( fov_image_t::construct + 22, 0x10 );
				image.put( fov_image_t::write + 2, 0x10 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the copy reaches past the module's end.
				const fov_image_t        image;
				game::fixes_signatures_t longer = signatures;
				longer.fov_search_length        = 0x700;

				if( image.find( longer ) )
					return false;
			}

			return true;
		}

		// hold_fov finds the `call eax` only when the write goes through the
		// ConVarRef named "cl_fov", once, inside the copy and the module; and
		// it stays off before install.
		bool test_hold_fov( ) {
			const game::fixes_signatures_t signatures = fov_signatures( );

			if( !fov_patch_holds( signatures ) || !fov_values_shipped( signatures ) )
				return false;

			// the write is found only when there is no doubt about it.
			if( !fov_write_found( signatures ) || !fov_write_refused( signatures ) )
				return false;

			// before install (no game detected here) nothing is patched.
			HoldFov hold;
			hold.set_enabled( true );

			if( hold.installed( ) || hold.enabled( ) || hold.install( portal2_modules_t{ }, held_cvar_t::fov ) ||
			    hold.install( portal2_modules_t{ }, held_cvar_t::viewmodel_fov ) )
				return false;

			// a row of its own: on by default, allowed in runs, served by
			// Fixes but outside what p2sr_performance switches.
			const auto  index = static_cast< std::size_t >( feature_t::hold_fov );
			const auto& row   = feature_info( feature_t::hold_fov );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client && fixes_row( index ) && !performance_row( index );
		}

		// -- hold_viewmodel_fov --

		// hold_fov's entries with the viewmodel's beside them.
		game::fixes_signatures_t viewmodel_fov_signatures( ) {
			game::fixes_signatures_t signatures     = fov_signatures( );
			signatures.viewmodel_fov_cvar_ref       = "68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_viewmodel_fov_cvar_name = 1;
			signatures.xref_viewmodel_fov_cvar_ref  = 6;
			signatures.viewmodel_fov_write = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 FF D0";
			signatures.xref_viewmodel_fov_write_ref = 2;
			signatures.viewmodel_fov_write_call     = 22;
			signatures.viewmodel_fov_write_skip     = "58 90";

			return signatures;
		}

		// the shipped values are exactly these on Windows, and on Linux the cl_fov construction's shape with their own
		// write.
		bool viewmodel_values_shipped( const game::fixes_signatures_t& signatures ) {
			// the shipped values are exactly these on Windows, and on Linux
			// the cl_fov construction's shape with their own write.
			const game::fixes_signatures_t& shipped = game::portal2_fixes_signatures( );
			const bool                      windows_values =
			    shipped.viewmodel_fov_write &&
			    std::strcmp( shipped.viewmodel_fov_write, signatures.viewmodel_fov_write ) == 0 &&
			    std::strcmp( shipped.viewmodel_fov_cvar_ref, signatures.viewmodel_fov_cvar_ref ) == 0 &&
			    shipped.xref_viewmodel_fov_cvar_name == 1 && shipped.xref_viewmodel_fov_cvar_ref == 6 &&
			    shipped.xref_viewmodel_fov_write_ref == 2 && shipped.viewmodel_fov_write_call == 22 &&
			    std::strcmp( shipped.viewmodel_fov_write_skip, "58 90" ) == 0;

			const bool linux_values =
			    shipped.viewmodel_fov_write &&
			    std::strcmp( shipped.viewmodel_fov_write, "A1 ? ? ? ? 59 5B 8B 10 FF 75 C0 50 FF 52 04" ) == 0 &&
			    std::strcmp( shipped.viewmodel_fov_cvar_ref, shipped.fov_cvar_ref ) == 0 &&
			    shipped.xref_viewmodel_fov_cvar_name == shipped.xref_fov_cvar_name &&
			    shipped.xref_viewmodel_fov_cvar_ref == shipped.xref_fov_cvar_ref &&
			    shipped.xref_viewmodel_fov_write_ref == 1 && shipped.viewmodel_fov_write_call == 13 &&
			    std::strcmp( shipped.viewmodel_fov_write_skip, "90 90 90" ) == 0 && shipped.fov_search_length == 0x500;
			return windows_values || linux_values;
		}

		// both writes are found in one copy; a doubtful or too distant viewmodel write is refused.
		bool viewmodel_write_found( const game::fixes_signatures_t& signatures ) {
			{
				// both writes found in the same copy, each at its own call.
				const viewmodel_image_t image;

				if( image.find_viewmodel( signatures ).as< std::uintptr_t >( ) !=
				        image.address( viewmodel_image_t::viewmodel_write + 22 ) ||
				    image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;
			}

			{
				// the write through fov_desired's ref instead: not ours.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::viewmodel_write + 2,
				           image.address( viewmodel_image_t::viewmodel_reference + 8 ) );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// no construction named cl_viewmodelfov.
				viewmodel_image_t image;
				std::memcpy( &image.bytes[ viewmodel_image_t::viewmodel_name ], "cl_viewmodelfob", 16 );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// two named cl_viewmodelfov: which one the write uses is unknown.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::desired_construct + 1,
				           image.address( viewmodel_image_t::viewmodel_name ) );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// beyond the search length: not found.
				const viewmodel_image_t  image;
				game::fixes_signatures_t shorter = signatures;
				shorter.fov_search_length        = 0x100;

				if( image.find_viewmodel( shorter ) )
					return false;
			}

			return true;
		}

		// hold_viewmodel_fov finds the cl_viewmodelfov write beside the cl_fov one, through the construction carrying
		// its name among several of the same shape.
		bool test_hold_viewmodel_fov( ) {
			const game::fixes_signatures_t signatures = viewmodel_fov_signatures( );

			if( !viewmodel_values_shipped( signatures ) )
				return false;

			// the patch swaps its call for as many bytes.
			std::vector< std::uint8_t > original, skip;

			if( !cvar_write_patch( held_write( signatures, held_cvar_t::viewmodel_fov ), original, skip ) ||
			    original != std::vector< std::uint8_t >{ 0xff, 0xd0 } ||
			    skip != std::vector< std::uint8_t >{ 0x58, 0x90 } )
				return false;

			if( !viewmodel_write_found( signatures ) )
				return false;

			// its own row, like hold_fov's, and the Video page row unlocked.
			const auto  index = static_cast< std::size_t >( feature_t::hold_viewmodel_fov );
			const auto& row   = feature_info( feature_t::hold_viewmodel_fov );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client && fixes_row( index ) && !performance_row( index );
		}

		// C_BaseViewModel::CalcViewModelLag, 0x100512d0, up to its first
		// m_vecLastFacing read.
		constexpr std::uint8_t recorded_view_model_lag[]{
		    0x53, 0x8b, 0xdc, 0x83, 0xec, 0x08, 0x83, 0xe4, 0xf0, 0x83, 0xc4, 0x04, 0x55, 0x8b, 0x6b, 0x04,
		    0x89, 0x6c, 0x24, 0x04, 0x8b, 0xec, 0x83, 0xec, 0x1c, 0x56, 0x6a, 0x00, 0x6a, 0x00, 0x8d, 0x45,
		    0xf4, 0x8b, 0xf1, 0x8b, 0x4b, 0x0c, 0x50, 0x51, 0xe8, 0x53, 0x50, 0x53, 0x00, 0x8b, 0x15, 0x7c,
		    0xa3, 0x92, 0x10, 0xf3, 0x0f, 0x10, 0x42, 0x10, 0x83, 0xc4, 0x10, 0x0f, 0x2e, 0x05, 0xa0, 0x90,
		    0x73, 0x10, 0x9f, 0xf6, 0xc4, 0x44, 0x0f, 0x8b, 0x83, 0x01, 0x00, 0x00, 0xf3, 0x0f, 0x10, 0x6d,
		    0xf8, 0xf3, 0x0f, 0x10, 0x75, 0xfc, 0xf3, 0x0f, 0x5c, 0xae, 0xbc, 0x0d, 0x00, 0x00 };

		// the Windows modules' patch, prologue, offsets and slots.
		bool view_model_on_windows( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// CClientShadowMgr::AddShadowToReceiver, 0x100f1230.
			static constexpr std::uint8_t receiver[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x57, 0x0f, 0xb7, 0x7d,
			                                          0x08, 0x69, 0xff, 0x14, 0x01, 0x00, 0x00, 0x03, 0x79, 0x2c };

			// CBasePlayer::CreateViewModel, 0x101eae70 in server.dll, up to
			// the "viewmodel" push.
			static constexpr std::uint8_t create[]{
			    0x55, 0x8b, 0xec, 0x53, 0x8b, 0x5d, 0x08, 0x57, 0x8b, 0xf9, 0x8b, 0x84, 0x9f, 0x04, 0x0e, 0x00,
			    0x00, 0x83, 0xf8, 0xff, 0x74, 0x22, 0x8b, 0x15, 0xf8, 0x39, 0x73, 0x10, 0x8b, 0xc8, 0x81, 0xe1,
			    0xff, 0xff, 0x00, 0x00, 0x8d, 0x0c, 0x49, 0x8d, 0x4c, 0xca, 0x04, 0xc1, 0xe8, 0x10, 0x39, 0x41,
			    0x04, 0x75, 0x05, 0x83, 0x39, 0x00, 0x75, 0x7e, 0x56, 0x6a, 0x01, 0x6a, 0xff, 0x68, 0xcc };

			std::vector< std::uint8_t > original, patched;

			// push ebp; mov ebp, esp; push ecx; push ebx; push esi; push edi.
			// mov eax, [edi + ebx*4 + 0xe04] at 10; mov edx, [0x107339f8] at 22.
			return signature_patch( game.view_model_lag, 0, game.view_model_lag_return, original, patched ) &&
			       original == std::vector< std::uint8_t >{ 0x53, 0x8b, 0xdc } &&
			       patched == std::vector< std::uint8_t >{ 0xc2, 0x0c, 0x00 } &&
			       matches_recorded( game.shadow_add_to_receiver, receiver, sizeof( receiver ) ) &&
			       game.shadow_add_to_receiver_prologue == 7 &&
			       game.shadow_add_to_receiver_prologue >= Detour::min_prologue &&
			       matches_recorded( game.player_create_view_model, create, sizeof( create ) ) &&
			       Address( create ).at< std::int32_t >( game.xref_player_view_models ) == 0xe04 &&
			       create[ game.xref_server_entity_list - 2 ] == 0x8b &&
			       create[ game.xref_server_entity_list - 1 ] == 0x15 &&
			       Address( create ).at< std::uint32_t >( game.xref_server_entity_list ) == 0x107339f8u &&
			       engine.player_view_model == 0xe04 && engine.player_active_weapon == 0x85c &&
			       engine.weapon_set_view_model_slot == 255;
		}

		// the same in client.so and server.so.
		bool view_model_on_linux( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// client.so: CalcViewModelLag at 0x79aa60, up to its first
			// m_vecLastFacing read; AddShadowToReceiver at 0x962420. server.so:
			// CreateViewModel at 0x9262d0, whole up to the jump to its helper.
			static constexpr std::uint8_t linux_lag[]{
			    0x56, 0x53, 0x83, 0xec, 0x24, 0x8b, 0x74, 0x24, 0x30, 0x8b, 0x5c, 0x24, 0x34, 0x6a, 0x00,
			    0x6a, 0x00, 0x8d, 0x44, 0x24, 0x1c, 0x50, 0xff, 0x74, 0x24, 0x44, 0xe8, 0x71, 0xb5, 0x69,
			    0x00, 0xa1, 0x50, 0xb5, 0x8a, 0x01, 0x83, 0xc4, 0x10, 0x66, 0x0f, 0xef, 0xc9, 0xf3, 0x0f,
			    0x10, 0x40, 0x10, 0x0f, 0x2e, 0xc1, 0x7a, 0x0b, 0x0f, 0x2f, 0xc1, 0x75, 0x06, 0x83, 0xc4,
			    0x24, 0x5b, 0x5e, 0xc3, 0xf3, 0x0f, 0x10, 0x64, 0x24, 0x18, 0xf3, 0x0f, 0x10, 0x74, 0x24,
			    0x14, 0x0f, 0x28, 0xd4, 0xf3, 0x0f, 0x10, 0xae, 0xa0, 0x0d, 0x00, 0x00 };
			static constexpr std::uint8_t linux_receiver[]{ 0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x44, 0x8b,
			                                                0x45, 0x0c, 0x8b, 0x5d, 0x08, 0x8b, 0x55, 0x14, 0x8b, 0x75,
			                                                0x10, 0x89, 0x45, 0xc8, 0x0f, 0xb7, 0xc0, 0x8b, 0x7b, 0x2c,
			                                                0x89, 0x45, 0xd4, 0x69, 0xc0, 0x14, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t linux_create[]{
			    0x56, 0x8b, 0x35, 0x9c, 0x0d, 0x1b, 0x01, 0x53, 0x8b, 0x4c, 0x24, 0x0c, 0x8b, 0x5c,
			    0x24, 0x10, 0x8b, 0x84, 0x99, 0x1c, 0x0e, 0x00, 0x00, 0x83, 0xf8, 0xff, 0x74, 0x24,
			    0x0f, 0xb7, 0xd0, 0xc1, 0xe8, 0x10, 0x8d, 0x14, 0x52, 0x8d, 0x14, 0xd6, 0x39, 0x42,
			    0x08, 0x75, 0x13, 0x8b, 0x42, 0x04, 0x85, 0xc0, 0x74, 0x0c, 0x5b, 0x5e, 0xc3 };

			std::vector< std::uint8_t > original, patched;

			// push esi becomes ret. push ebp; mov ebp, esp; push edi; push esi;
			// push ebx. mov eax, [ecx + ebx*4 + 0xe1c] at 16; mov esi,
			// [0x11b0d9c] at 1.
			return matches_recorded( game.view_model_lag, linux_lag, sizeof( linux_lag ) ) &&
			       signature_patch( game.view_model_lag, 0, game.view_model_lag_return, original, patched ) &&
			       original == std::vector< std::uint8_t >{ 0x56 } && patched == std::vector< std::uint8_t >{ 0xc3 } &&
			       matches_recorded( game.shadow_add_to_receiver, linux_receiver, sizeof( linux_receiver ) ) &&
			       game.shadow_add_to_receiver_prologue == 6 &&
			       game.shadow_add_to_receiver_prologue >= Detour::min_prologue &&
			       matches_recorded( game.player_create_view_model, linux_create, sizeof( linux_create ) ) &&
			       Address( linux_create ).at< std::int32_t >( game.xref_player_view_models ) == 0xe1c &&
			       linux_create[ game.xref_server_entity_list - 2 ] == 0x8b &&
			       linux_create[ game.xref_server_entity_list - 1 ] == 0x35 &&
			       Address( linux_create ).at< std::uint32_t >( game.xref_server_entity_list ) == 0x11b0d9cu &&
			       engine.player_view_model == 0xe1c && engine.player_active_weapon == 0x874 &&
			       engine.weapon_set_view_model_slot == 256;
		}

		// the three signatures against the client and server modules of both builds (docs/re/viewmodel.md).
		bool test_viewmodel_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );

			// the model name lookup is the slot after the index one.
			if( engine.model_info_get_model_name_slot != engine.model_info_get_model_index_slot + 1 )
				return false;

			// the entity list's address is read with mov reg, [address] on
			// both: 8B 15 on Windows, 8B 35 on Linux.
			// the Windows bytes, or else the Linux ones.
			if( matches_recorded( game.view_model_lag, recorded_view_model_lag, sizeof( recorded_view_model_lag ) ) )
				return view_model_on_windows( game, engine );

			return view_model_on_linux( game, engine );
		}

		// what the two viewmodel rows told the client.
		struct viewmodel_client_t {
			int sway{ -1 };
			int shadow{ -1 };
		};

		// keeps the viewmodel rows' values.
		void apply_viewmodel( void* context, feature_t which, int value, bool ) {
			auto& self = *static_cast< viewmodel_client_t* >( context );

			if( which == feature_t::no_weapon_sway )
				self.sway = value;
			else if( which == feature_t::no_viewmodel_shadow )
				self.shadow = value;
		}

		// what the entry patch refuses, and the one byte it swaps.
		bool entry_patch_edges( ) {
			std::vector< std::uint8_t > original, patched;

			// no signature, no bytes, too long or wildcarded: refused.
			if( signature_patch( nullptr, 0, "C3", original, patched ) ||
			    signature_patch( "55 8B", 0, "", original, patched ) ||
			    signature_patch( "55", 0, "C2 0C 00", original, patched ) ||
			    signature_patch( "55 ? EC", 0, "C2 0C 00", original, patched ) || !original.empty( ) ||
			    !patched.empty( ) || !signature_patch( "55 8B EC", 0, "C3", original, patched ) ||
			    original != std::vector< std::uint8_t >{ 0x55 } || patched != std::vector< std::uint8_t >{ 0xc3 } )
				return false;

			return true;
		}

		// which shadow receivers are skipped, and when the view model is restored.
		bool viewmodel_decisions_hold( ) {
			if( !skips_shadow_receiver( game::shadow_receiver_studio_model, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( 0, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( 1, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, "models/props/metal_box.mdl" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, "?" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, nullptr ) )
				return false;

			if( !restores_view_model( true, 1, false ) || restores_view_model( false, 1, false ) ||
			    restores_view_model( true, 2, false ) || restores_view_model( true, 1, true ) )
				return false;

			return true;
		}

		// the two options off by default, the fix on and not listed; all allowed and served by Fixes.
		bool viewmodel_option_rows_hold( ) {
			// no_weapon_sway does what SAR's allowed sar_disable_weapon_sway does,
			// so it counts in runs; the verifiers approved the shadow row.
			for( const feature_t which : { feature_t::no_weapon_sway, feature_t::no_viewmodel_shadow } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || !fixes_row( static_cast< std::size_t >( which ) ) ||
				    !settings::FeatureSettings::listed( which ) )
					return false;
			}

			const auto& fix = feature_info( feature_t::fix_viewmodel );
			if( fix.m_default != 1 || fix.m_maximum != 1 || fix.m_run_status != run_status_t::allowed ||
			    fix.m_group != feature_group_t::client ||
			    !fixes_row( static_cast< std::size_t >( feature_t::fix_viewmodel ) ) ||
			    settings::FeatureSettings::listed( feature_t::fix_viewmodel ) )
				return false;

			return true;
		}

		// off at first, each switch reaches the client, and neither says it isn't approved for runs.
		bool viewmodel_switches( Config& config, settings::FeatureSettings& rows, const viewmodel_client_t& client ) {
			// the rows as they appear.
			const setting_id_t    sway   = config.find( "feature_no_weapon_sway" );
			const setting_id_t    shadow = config.find( "feature_no_viewmodel_shadow" );
			const setting_info_t* first  = config.info( sway );
			const setting_info_t* second = config.info( shadow );
			if( !( first && second && std::strcmp( first->m_section, "Portal gun" ) == 0 &&
			       std::strcmp( first->m_label, "No weapon sway" ) == 0 &&
			       std::strcmp( second->m_section, "Portal gun" ) == 0 &&
			       std::strcmp( second->m_label, "No shadows on the portal gun" ) == 0 && !config.toggle( sway ) &&
			       !config.toggle( shadow ) && client.sway == 0 && client.shadow == 0 &&
			       config.find( "feature_fix_viewmodel" ) == invalid_setting ) )
				return false;

			// no note under either row.
			char sway_note[ 128 ]{ };
			char shadow_note[ 128 ]{ };
			if( !( !settings::FeatureSettings::row_state( &rows, sway, sway_note, sizeof( sway_note ) ) &&
			       sway_note[ 0 ] == 0 &&
			       !settings::FeatureSettings::row_state( &rows, shadow, shadow_note, sizeof( shadow_note ) ) &&
			       shadow_note[ 0 ] == 0 ) )
				return false;

			// the switches.
			settings::SettingsModel model( config );
			model.set_row_state( &settings::FeatureSettings::row_state, &rows );

			return model.toggle( sway ) && client.sway == 1 && model.toggle( shadow ) && client.shadow == 1 &&
			       model.toggle( sway ) && client.sway == 0;
		}

		// the settings rows, against a client of their own.
		bool viewmodel_settings_switch( ) {
			viewmodel_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_viewmodel );
			sources.m_mode                               = &in_a_run;

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && viewmodel_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the entry patch's edges, the shadow and restore decisions, and the rows: the two options off by default in
		// the Portal gun section; the fix on and not listed. all allowed and served by Fixes.
		bool test_viewmodel_options( ) {
			// the patch helper, the two decisions, the table's rows, then the settings.
			return entry_patch_edges( ) && viewmodel_decisions_hold( ) && viewmodel_option_rows_hold( ) &&
			       viewmodel_settings_switch( );
		}

		// the controlled robot's slot gets the whole screen and the other a 1 by 1 viewport past its corner.
		bool fullscreen_rects_hold( ) {
			// the first robot at the origin.
			splitscreen_rect_t rects[ 2 ]{ };
			fullscreen_rects( 0, 0, 0, 2560, 1440, rects );
			if( !( rects[ 0 ].m_x == 0 && rects[ 0 ].m_y == 0 && rects[ 0 ].m_width == 2560 &&
			       rects[ 0 ].m_height == 1440 && rects[ 1 ].m_x == 2560 && rects[ 1 ].m_y == 1440 &&
			       rects[ 1 ].m_width == 1 && rects[ 1 ].m_height == 1 ) )
				return false;

			// the second one, in a window of an offset screen.
			fullscreen_rects( 1, 10, 20, 640, 360, rects );
			if( !( rects[ 1 ].m_x == 10 && rects[ 1 ].m_y == 20 && rects[ 1 ].m_width == 640 &&
			       rects[ 1 ].m_height == 360 && rects[ 0 ].m_x == 650 && rects[ 0 ].m_y == 380 &&
			       rects[ 0 ].m_width == 1 && rects[ 0 ].m_height == 1 ) )
				return false;

			// anything but 1 is the first robot, as in_forceuser's default.
			fullscreen_rects( 5, 0, 0, 100, 100, rects );

			return rects[ 0 ].m_width == 100 && rects[ 1 ].m_width == 1;
		}

		// the controlled robot's slot gets the whole screen and the other a 1 by 1 viewport past its corner; signatures
		// on both OSes with a movable prologue; the row is on, allowed, a fix, and listed.
		bool test_splitscreen_fullscreen( ) {
			if( !fullscreen_rects_hold( ) )
				return false;

			// both OSes have the layout with a movable prologue.
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !( game.splitscreen_layout && game.splitscreen_layout_prologue >= Detour::min_prologue &&
			       game.splitscreen_layout_prologue <= Detour::max_prologue && game.xref_splitscreen_full_rect > 0 &&
			       game.split_view_player ) )
				return false;

			// the row: on, allowed, a fix, and listed.
			const auto& row = feature_info( feature_t::ss_fullscreen_active );
			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::ss_fullscreen_active ) ) &&
			       settings::FeatureSettings::listed( feature_t::ss_fullscreen_active );
		}

		// ss_pipsplit is held at 2 while wanted and the player's own value comes back afterwards; a player already on 2
		// isn't held, and a change while held is set back.
		bool test_pipsplit_hold( ) {
			pipsplit_hold_t hold{ };

			// not wanted: nothing is touched.
			if( !( pipsplit_step( false, 1, hold ) == -1 && !hold.m_holding ) )
				return false;

			// wanted: set to 2, the player's 1 saved.
			if( !( pipsplit_step( true, 1, hold ) == 2 && hold.m_holding && hold.m_saved == 1 ) )
				return false;

			// held: left while on 2, set back when changed.
			if( !( pipsplit_step( true, 2, hold ) == -1 ) )
				return false;

			if( !( pipsplit_step( true, 0, hold ) == 2 && hold.m_saved == 1 ) )
				return false;

			// no longer wanted: the player's value comes back, once.
			if( !( pipsplit_step( false, 2, hold ) == 1 && !hold.m_holding ) )
				return false;

			if( !( pipsplit_step( false, 1, hold ) == -1 ) )
				return false;

			// a player already on 2 isn't held.
			if( !( pipsplit_step( true, 2, hold ) == -1 && !hold.m_holding ) )
				return false;

			return pipsplit_step( false, 2, hold ) == -1;
		}

		// the field at an xref offset of the recorded bytes.
		std::int32_t field_at( const std::uint8_t* bytes, std::ptrdiff_t offset ) {
			std::int32_t value{ };
			std::memcpy( &value, bytes + offset, sizeof( value ) );

			return value;
		}

		// the crosshair's scale for a wanted size, and the sizes it gives.
		bool crosshair_math_holds( ) {
			// 0 and the stock size: the stock scale; screen pixels as they are.
			if( !( crosshair_scale_for( 0, 21, 0, 1440 ) == 1.0f && crosshair_scale_for( -5, 21, 1080, 1440 ) == 1.0f &&
			       crosshair_scale_for( 21, 21, 0, 1440 ) == 1.0f && crosshair_scale_for( 42, 21, 0, 1440 ) == 2.0f &&
			       crosshair_scale_for( 21, 0, 0, 1440 ) == 1.0f ) )
				return false;

			// 1080p pixels: times the height over 1080; an unknown height counts as 1080.
			if( !( crosshair_scale_for( 21, 21, 1080, 1080 ) == 1.0f &&
			       std::fabs( crosshair_scale_for( 21, 21, 1080, 1440 ) - 4.0f / 3.0f ) < 1e-6f &&
			       crosshair_scale_for( 42, 21, 1080, 540 ) == 1.0f &&
			       crosshair_scale_for( 42, 21, 1080, 0 ) == 2.0f ) )
				return false;

			// the sizes grow with the scale.
			const crosshair_sizes_t stock{ 10, 6, 10, 1.0f };
			const crosshair_sizes_t big = scaled_crosshair( stock, crosshair_scale_for( 21, 21, 1080, 1440 ) );
			if( !( big.m_dot_gap == 13 && big.m_bracket_x == 8 && big.m_bracket_y == 13 &&
			       std::fabs( big.m_bracket_scale - 4.0f / 3.0f ) < 1e-6f ) )
				return false;

			const crosshair_sizes_t same = scaled_crosshair( stock, 1.0f );
			if( !( same.m_dot_gap == 10 && same.m_bracket_x == 6 && same.m_bracket_y == 10 &&
			       same.m_bracket_scale == 1.0f ) )
				return false;

			// an odd size draws the dots exactly that many pixels across.
			const crosshair_sizes_t odd = scaled_crosshair( stock, crosshair_scale_for( 31, 21, 0, 1080 ) );

			return 2 * odd.m_dot_gap + 1 == 31;
		}

		// ApplySchemeSettings' bytes and field offsets in client.dll.
		bool crosshair_on_windows( const game::fixes_signatures_t& game ) {
			// CHUDQuickInfo::ApplySchemeSettings at 0x1028bca0, through the
			// store of the brackets' scale.
			static constexpr std::uint8_t windows[]{
			    0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x56, 0x50, 0x8b, 0xf1, 0xe8, 0x01, 0x0a, 0x3c,
			    0x00, 0x8b, 0x16, 0xf3, 0x0f, 0x10, 0x05, 0xa0, 0x0c, 0x74, 0x10, 0xb8, 0x0a, 0x00,
			    0x00, 0x00, 0x89, 0x86, 0x80, 0x01, 0x00, 0x00, 0x89, 0x86, 0x88, 0x01, 0x00, 0x00,
			    0x8b, 0x82, 0xac, 0x00, 0x00, 0x00, 0x6a, 0x00, 0x8b, 0xce, 0xc7, 0x86, 0x84, 0x01,
			    0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x11, 0x86, 0x8c, 0x01, 0x00, 0x00 };
			return matches_recorded( game.crosshair_apply_scheme, windows, sizeof( windows ) ) &&
			       field_at( windows, game.xref_crosshair_dot_gap ) == 0x180 &&
			       field_at( windows, game.xref_crosshair_bracket_x ) == 0x184 &&
			       field_at( windows, game.xref_crosshair_bracket_y ) == 0x188 &&
			       field_at( windows, game.xref_crosshair_bracket_scale ) == 0x18c;
		}

		// the same in client.so.
		bool crosshair_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the same at 0xbc5060.
			static constexpr std::uint8_t linux_bytes[]{
			    0x53, 0x83, 0xec, 0x10, 0x8b, 0x5c, 0x24, 0x18, 0xff, 0x74, 0x24, 0x1c, 0x53, 0xe8, 0x6e,
			    0x9f, 0x35, 0x00, 0x8b, 0x03, 0xc7, 0x83, 0x7c, 0x01, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00,
			    0xc7, 0x83, 0x80, 0x01, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x84, 0x01, 0x00,
			    0x00, 0x0a, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x88, 0x01, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f };

			return matches_recorded( game.crosshair_apply_scheme, linux_bytes, sizeof( linux_bytes ) ) &&
			       field_at( linux_bytes, game.xref_crosshair_dot_gap ) == 0x17c &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_x ) == 0x180 &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_y ) == 0x184 &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_scale ) == 0x188;
		}

		// the crosshair's size math, both clients' signatures with their size fields' offsets (docs/re/crosshair.md),
		// and the row.
		bool test_crosshair_scale( ) {
			if( !crosshair_math_holds( ) )
				return false;

			// exactly one OS's bytes and field offsets match.
			const game::fixes_signatures_t& game       = game::portal2_fixes_signatures( );
			const bool                      on_windows = crosshair_on_windows( game );
			const bool                      on_linux   = crosshair_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the row: the stock 21 pixels across by default, up to 256.
			const crosshair_sizes_t stock{ 10, 6, 10, 1.0f };

			const auto& row = feature_info( feature_t::crosshair_pixels );
			return row.m_default == 2 * stock.m_dot_gap + 1 && row.m_maximum == 256 &&
			       row.m_run_status == run_status_t::allowed && row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::crosshair_pixels ) ) &&
			       settings::FeatureSettings::listed( feature_t::crosshair_pixels );
		}

		// the stock crosshair's dots helper (CHUDQuickInfo) against the shipped bytes, with a movable prologue; the
		// rows are off by default, allowed in runs, client rows and listed in the settings.
		bool test_stock_crosshair_dots( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			static constexpr std::uint8_t   windows[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b,
			                                           0xd9, 0xe8, 0xc0, 0xdd, 0xe4, 0xff, 0x99, 0x2b, 0xc2, 0x8b,
			                                           0xf0, 0xd1, 0xfe, 0xe8, 0x94, 0xdd, 0xe4, 0xff, 0x8b, 0x0d,
			                                           0xe4, 0xc5, 0xe5, 0x10, 0xf3, 0x0f, 0x10, 0x45, 0x0c };
			static constexpr std::uint8_t   linux_bytes[]{
                0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x1c, 0xf3, 0x0f, 0x10, 0x44, 0x24, 0x38, 0x8b,
                0x6c, 0x24, 0x30, 0x8b, 0x7c, 0x24, 0x34, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x0c, 0xe8,
                0xd0, 0xe7, 0xd7, 0xff, 0x89, 0xc2, 0xc1, 0xea, 0x1f, 0x8d, 0x34, 0x02, 0xe8 };

			// exactly one OS's bytes match, and the prologue can move.
			const bool on_windows = matches_recorded( game.crosshair_dots, windows, sizeof( windows ) );

			const bool on_linux = matches_recorded( game.crosshair_dots, linux_bytes, sizeof( linux_bytes ) );
			if( on_windows == on_linux || game.crosshair_dots_prologue < Detour::min_prologue ||
			    game.crosshair_dots_prologue > Detour::max_prologue )
				return false;

			// the two rows: off by default, client rows, listed.
			for( const feature_t which : { feature_t::custom_crosshair, feature_t::custom_quickhud } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || fixes_row( static_cast< std::size_t >( which ) ) ||
				    !settings::FeatureSettings::listed( which ) )
					return false;
			}

			return true;
		}

		constexpr test_t tests[]{
		    { "fixes_hold_fov", test_hold_fov },
		    { "fixes_hold_viewmodel_fov", test_hold_viewmodel_fov },
		    { "fixes_viewmodel_signatures", test_viewmodel_signatures },
		    { "fixes_viewmodel_options", test_viewmodel_options },
		    { "fixes_splitscreen_fullscreen", test_splitscreen_fullscreen },
		    { "fixes_pipsplit_hold", test_pipsplit_hold },
		    { "fixes_crosshair_scale", test_crosshair_scale },
		    { "fixes_stock_crosshair_dots", test_stock_crosshair_dots },
		};
	}

	test_table_t visual_fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
