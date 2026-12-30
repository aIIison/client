#include "address.h"
#include "callback.h"
#include "client/hud.h"
#include "client/shadow_manager.h"
#include "client/split_screen.h"
#include "client/view_model.h"
#include "config.h"
#include "feature_table.h"
#include "fixes_test_support.h"
#include "hud/crosshair.h"
#include "linux_build.h"
#include "opcodes.h"
#include "os.h"
#include "report_test_support.h"
#include "server/entities.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "signature_patch.h"
#include "tests.h"
#include "visuals/angle_decay.h"
#include "visuals/crosshair_scale.h"
#include "visuals/hold_fov.h"
#include "visuals/splitscreen_fullscreen.h"
#include "visuals/viewmodel_restore.h"
#include "visuals/viewmodel_shadow.h"
#include "visuals/viewmodel_sway.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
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

			std::vector< std::uint8_t > m_bytes = std::vector< std::uint8_t >( 0x600, x86::int3 );

			fov_image_t( ) {
				const std::uint8_t construct_bytes[]{ 0xf6, 0x05, 0, 0, 0, 0, 0x01, 0x75, 0x16,
				                                      0x83, 0x0d, 0, 0, 0, 0, 0x01, 0x68, 0,
				                                      0, 0, 0, 0xb9, 0, 0, 0, 0, 0xe8 };
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0, 0, 0, 0, 0x8b, 0x11, 0xf3,
				                                  0x0f, 0x10, 0x45, 0xf8, 0x8b, 0x42, 0x08, 0x83, 0xc4,
				                                  0x14, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &m_bytes[ construct ], construct_bytes, sizeof( construct_bytes ) );
				std::memcpy( &m_bytes[ write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &m_bytes[ name ], "cl_fov", 7 );
				put( construct + 17, address( name ) );
				put( construct + 22, address( reference ) );
				put( write + 2, address( reference ) );
			}

			std::uintptr_t address( std::size_t offset ) const noexcept {
				return reinterpret_cast< std::uintptr_t >( m_bytes.data( ) + offset );
			}

			void put( std::size_t offset, std::uintptr_t value ) noexcept {
				std::memcpy( &m_bytes[ offset ], &value, sizeof( value ) );
			}

			Address find( const sdk::cvar_write_t& wanted ) const noexcept {
				return cvar_write_call( m_bytes.data( ), m_bytes.data( ), m_bytes.data( ) + m_bytes.size( ), wanted );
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
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0, 0, 0, 0, 0x8b, 0x11,
				                                  0xf3, 0x0f, 0x10, 0x45, 0xf4, 0x8b, 0x42, 0x08,
				                                  0x51, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &m_bytes[ viewmodel_construct ], tail, sizeof( tail ) );
				std::memcpy( &m_bytes[ desired_construct ], tail, sizeof( tail ) );
				std::memcpy( &m_bytes[ viewmodel_write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &m_bytes[ viewmodel_name ], "cl_viewmodelfov", 16 );
				std::memcpy( &m_bytes[ viewmodel_name + 0x10 ], "fov_desired", 12 );
				put( viewmodel_construct + 1, address( viewmodel_name ) );
				put( viewmodel_construct + 6, address( viewmodel_reference ) );
				put( desired_construct + 1, address( viewmodel_name + 0x10 ) );
				put( desired_construct + 6, address( viewmodel_reference + 8 ) );
				put( viewmodel_write + 2, address( viewmodel_reference ) );
			}
		};

		// -- hold_fov --

		// the Windows client's two writes, which the images are like.
		sdk::cvar_write_t fov_write( ) noexcept {
			return held_write( held_cvar_t::fov, false );
		}

		sdk::cvar_write_t viewmodel_write( ) noexcept {
			return held_write( held_cvar_t::viewmodel_fov, false );
		}

		// the patch swaps the call for as many bytes, on both OSes.
		bool write_patch_holds( held_cvar_t cvar ) {
			std::vector< std::uint8_t > original;
			if( !cvar_write_patch( held_write( cvar, false ), skipped_call( false ), original ) ||
			    original != std::vector< std::uint8_t >{ x86::operand_group, x86::call_eax } )
				return false;

			return cvar_write_patch( held_write( cvar, true ), skipped_call( true ), original ) &&
			       original == std::vector< std::uint8_t >{ x86::operand_group, x86::call_edx_disp, 4 };
		}

		// bytes of another length than the call are refused.
		bool wrong_skips_refused( ) {
			std::vector< std::uint8_t > original;

			return !cvar_write_patch( fov_write( ), { x86::nop, x86::nop, x86::nop }, original ) &&
			       !cvar_write_patch( fov_write( ), { x86::nop }, original );
		}

		// the write is found in the copy.
		bool fov_write_found( const sdk::cvar_write_t& write ) {
			const fov_image_t image;
			return image.find( write ).as< std::uintptr_t >( ) == image.address( fov_image_t::write + 24 );
		}

		// every copy that leaves a doubt about the write is refused.
		bool fov_write_refused( const sdk::cvar_write_t& write ) {
			{
				// another ConVarRef built in the same copy (cl_viewmodelfov,
				// fov_desired on Linux) is passed over for the one named cl_fov.
				fov_image_t image;
				std::memcpy( &image.m_bytes[ fov_image_t::construct + 0x60 ], &image.m_bytes[ fov_image_t::construct ],
				             27 );
				std::memcpy( &image.m_bytes[ fov_image_t::name + 0x10 ], "cl_viewmodelfov", 16 );
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name + 0x10 ) );

				if( image.find( write ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;

				// two named cl_fov: which one the write uses is unknown.
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name ) );

				if( image.find( write ) )
					return false;
			}

			{
				// another cvar's ref.
				fov_image_t image;
				std::memcpy( &image.m_bytes[ fov_image_t::name ], "cl_fob", 7 );

				if( image.find( write ) )
					return false;
			}

			{
				// the write goes through some other ref.
				fov_image_t image;
				image.put( fov_image_t::write + 2, image.address( fov_image_t::reference + 8 ) );

				if( image.find( write ) )
					return false;
			}

			{
				// a second write in the copy: which one is cl_fov's is unknown.
				fov_image_t image;
				std::memcpy( &image.m_bytes[ fov_image_t::write + 0x80 ], &image.m_bytes[ fov_image_t::write ], 26 );

				if( image.find( write ) )
					return false;
			}

			{
				// the ref lies outside the module.
				fov_image_t image;
				image.put( fov_image_t::construct + 22, 0x10 );
				image.put( fov_image_t::write + 2, 0x10 );

				if( image.find( write ) )
					return false;
			}

			{
				// the copy reaches past the module's end.
				const fov_image_t image;
				sdk::cvar_write_t longer = write;
				longer.m_search_length   = 0x700;

				if( image.find( longer ) )
					return false;
			}

			return true;
		}

		// hold_fov finds the `call eax` only when the write goes through the
		// ConVarRef named "cl_fov", once, inside the copy and the module; and
		// it stays off before install.
		bool test_hold_fov( ) {
			if( !write_patch_holds( held_cvar_t::fov ) || !wrong_skips_refused( ) )
				return false;

			// the write is found only when there is no doubt about it.
			if( !fov_write_found( fov_write( ) ) || !fov_write_refused( fov_write( ) ) )
				return false;

			// nothing is patched before install, nor without the game's client.
			CvarHold hold;
			hold.set_enabled( true );

			if( hold.installed( ) || hold.enabled( ) || hold.install( Module{ }, held_cvar_t::fov ) ||
			    hold.install( Module{ }, held_cvar_t::viewmodel_fov ) )
				return false;

			// a row of its own: on by default, allowed in runs, outside what p2sr_performance switches.
			const auto& row = feature_info( HoldFov::which( ) );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client;
		}

		// -- hold_viewmodel_fov --

		// both writes are found in one copy; a doubtful or too distant viewmodel write is refused.
		bool viewmodel_write_found( const sdk::cvar_write_t& write ) {
			{
				// both writes found in the same copy, each at its own call.
				const viewmodel_image_t image;

				if( image.find( write ).as< std::uintptr_t >( ) !=
				        image.address( viewmodel_image_t::viewmodel_write + 22 ) ||
				    image.find( fov_write( ) ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;
			}

			{
				// the write through fov_desired's ref instead: not ours.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::viewmodel_write + 2,
				           image.address( viewmodel_image_t::viewmodel_reference + 8 ) );

				if( image.find( write ) )
					return false;
			}

			{
				// no construction named cl_viewmodelfov.
				viewmodel_image_t image;
				std::memcpy( &image.m_bytes[ viewmodel_image_t::viewmodel_name ], "cl_viewmodelfob", 16 );

				if( image.find( write ) )
					return false;
			}

			{
				// two named cl_viewmodelfov: which one the write uses is unknown.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::desired_construct + 1,
				           image.address( viewmodel_image_t::viewmodel_name ) );

				if( image.find( write ) )
					return false;
			}

			{
				// beyond the search length: not found.
				const viewmodel_image_t image;
				sdk::cvar_write_t       shorter = write;
				shorter.m_search_length         = 0x100;

				if( image.find( shorter ) )
					return false;
			}

			return true;
		}

		// hold_viewmodel_fov finds the cl_viewmodelfov write beside the cl_fov one, through the construction carrying
		// its name among several of the same shape.
		bool test_hold_viewmodel_fov( ) {
			if( !write_patch_holds( held_cvar_t::viewmodel_fov ) || !viewmodel_write_found( viewmodel_write( ) ) )
				return false;

			// its own row, like hold_fov's, and the Video page row unlocked.
			const auto& row = feature_info( HoldViewmodelFov::which( ) );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client;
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

		// client.dll and server.dll.
		bool view_model_on_windows( ) {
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

			// the entity list is at 0x107339f8.
			const found_signature_t created = find_recorded( sdk::CBasePlayer::CreateViewModel.signature( ), create );
			return fits_recorded( sdk::C_BaseViewModel::CalcViewModelLag.signature( ), recorded_view_model_lag ) &&
			       fits_recorded( sdk::CClientShadowMgr::AddShadowToReceiver.signature( ), receiver, 7 ) &&
			       created.mark( 1 ).lead( ) == Address{ 0x107339f8u };
		}

		// the same in client.so and server.so.
		bool view_model_on_linux( ) {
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

			// the entity list is at 0x11b0d9c.
			const Signature&        create  = sdk::CBasePlayer::CreateViewModel.signature( );
			const found_signature_t created = find_recorded( create, linux_create );
			return fits_recorded( sdk::C_BaseViewModel::CalcViewModelLag.signature( ), linux_lag ) &&
			       fits_recorded( sdk::CClientShadowMgr::AddShadowToReceiver.signature( ), linux_receiver, 6 ) &&
			       created.mark( 1 ).lead( ) == Address{ 0x11b0d9cu };
		}

		// the signatures against the client and server modules of both builds (docs/re/viewmodel.md).
		bool test_viewmodel_signatures( ) {
			return os::linux_build ? view_model_on_linux( ) : view_model_on_windows( );
		}

		// what the two viewmodel rows told the client.
		struct viewmodel_client_t {
			int m_sway{ -1 };
			int m_shadow{ -1 };
		};

		// keeps the viewmodel rows' values.
		void apply_viewmodel( void* context, feature_t which, int value, bool ) {
			auto& self = *static_cast< viewmodel_client_t* >( context );

			if( which == ViewmodelSway::which( ) )
				self.m_sway = value;
			else if( which == ViewmodelShadow::which( ) )
				self.m_shadow = value;
		}

		// what the entry patch refuses, and the one byte it swaps.
		bool entry_patch_edges( ) {
			const std::vector< std::uint8_t > short_return{ x86::ret };
			const std::vector< std::uint8_t > long_return{ x86::ret_imm16, 12, 0 };
			std::vector< std::uint8_t >       original;

			// no signature, no bytes, too long or wildcarded: refused. the marks in one don't count.
			if( signature_patch( nullptr, 0, short_return, original ) || signature_patch( "55 8B", 0, { }, original ) ||
			    signature_patch( "55", 0, long_return, original ) ||
			    signature_patch( "55 ? EC", 0, long_return, original ) || !original.empty( ) )
				return false;

			return signature_patch( "[1: 55 8B] EC", 0, short_return, original ) &&
			       original == std::vector< std::uint8_t >{ x86::push_ebp };
		}

		// which shadow receivers are skipped, and when the view model is restored.
		bool viewmodel_decisions_hold( ) {
			if( !skips_shadow_receiver( sdk::SHADOW_RECEIVER_STUDIO_MODEL, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( sdk::SHADOW_RECEIVER_BRUSH_MODEL, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( sdk::SHADOW_RECEIVER_STATIC_PROP, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( sdk::SHADOW_RECEIVER_STUDIO_MODEL, "models/props/metal_box.mdl" ) ||
			    skips_shadow_receiver( sdk::SHADOW_RECEIVER_STUDIO_MODEL, "?" ) ||
			    skips_shadow_receiver( sdk::SHADOW_RECEIVER_STUDIO_MODEL, nullptr ) )
				return false;

			if( !restores_view_model( true, 1, false ) || restores_view_model( false, 1, false ) ||
			    restores_view_model( true, 2, false ) || restores_view_model( true, 1, true ) )
				return false;

			return true;
		}

		// the two options off by default, the fix on and not listed; all allowed.
		bool viewmodel_option_rows_hold( ) {
			// no_weapon_sway does what SAR's allowed sar_disable_weapon_sway does,
			// so it counts in runs; the verifiers approved the shadow row.
			for( const feature_t which : { ViewmodelSway::which( ), ViewmodelShadow::which( ) } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || !settings::FeatureSettings::listed( which ) )
					return false;
			}

			const auto& fix = feature_info( ViewmodelRestore::which( ) );
			if( fix.m_default != 1 || fix.m_maximum != 1 || fix.m_run_status != run_status_t::allowed ||
			    fix.m_group != feature_group_t::client ||
			    settings::FeatureSettings::listed( ViewmodelRestore::which( ) ) )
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
			       !config.toggle( shadow ) && client.m_sway == 0 && client.m_shadow == 0 &&
			       config.find( "feature_fix_viewmodel" ) == invalid_setting ) )
				return false;

			// no note under either row.
			char sway_note[ 128 ]{ };
			char shadow_note[ 128 ]{ };
			if( !( !rows.row_state( sway, sway_note, sizeof( sway_note ) ) &&
			       sway_note[ 0 ] == 0 &&
			       !rows.row_state( shadow, shadow_note, sizeof( shadow_note ) ) &&
			       shadow_note[ 0 ] == 0 ) )
				return false;

			// the switches.
			settings::SettingsModel model( config );
			model.set_row_state( member_callback< &settings::FeatureSettings::row_state >, &rows );

			return model.toggle( sway ) && client.m_sway == 1 && model.toggle( shadow ) && client.m_shadow == 1 &&
			       model.toggle( sway ) && client.m_sway == 0;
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
		// the Portal gun section; the fix on and not listed. all allowed.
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

		// the controlled robot's slot gets the whole screen and the other a 1 by 1 viewport past its corner; the
		// signatures against both clients (docs/re/splitscreen.md); the row is on, allowed, a fix, and listed.
		bool test_splitscreen_fullscreen( ) {
			if( !fullscreen_rects_hold( ) )
				return false;

			// both OSes have the layout with a movable prologue, and both signatures have what is read from them.
			const marked_signature_t layout =
			    parse_marks( sdk::ComputeSplitscreenRendererViewports.signature( ).text( ) );
			const marked_signature_t view = parse_marks( sdk::GetSplitScreenViewPlayer.signature( ).text( ) );
			if( layout.m_prologue != ( os::linux_build ? 5 : 6 ) || !layout.m_numbered[ 0 ].m_size ||
			    !view.m_numbered[ 0 ].m_size || !view.m_numbered[ 1 ].m_size )
				return false;

			// the row: on, allowed, a fix, and listed.
			const auto& row = feature_info( SplitscreenFullscreen::which( ) );
			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       settings::FeatureSettings::listed( SplitscreenFullscreen::which( ) );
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

		// the offsets of the dots' distance, the brackets' width and height and their scale, which follow each other.
		bool size_fields_hold( const found_signature_t& apply_scheme, std::int32_t first ) noexcept {
			for( std::int32_t index = 0; index < 4; ++index )
				if( apply_scheme.mark( index + 1 ).value< std::int32_t >( ) != first + index * 4 )
					return false;

			return true;
		}

		// client.dll.
		bool crosshair_on_windows( ) {
			// CHUDQuickInfo::ApplySchemeSettings at 0x1028bca0, through the
			// store of the brackets' scale.
			static constexpr std::uint8_t windows[]{
			    0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x56, 0x50, 0x8b, 0xf1, 0xe8, 0x01, 0x0a, 0x3c,
			    0x00, 0x8b, 0x16, 0xf3, 0x0f, 0x10, 0x05, 0xa0, 0x0c, 0x74, 0x10, 0xb8, 0x0a, 0x00,
			    0x00, 0x00, 0x89, 0x86, 0x80, 0x01, 0x00, 0x00, 0x89, 0x86, 0x88, 0x01, 0x00, 0x00,
			    0x8b, 0x82, 0xac, 0x00, 0x00, 0x00, 0x6a, 0x00, 0x8b, 0xce, 0xc7, 0x86, 0x84, 0x01,
			    0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x11, 0x86, 0x8c, 0x01, 0x00, 0x00 };

			return size_fields_hold( find_recorded( sdk::CHUDQuickInfo::ApplySchemeSettings.signature( ), windows ),
			                         0x180 );
		}

		// the same in client.so.
		bool crosshair_on_linux( ) {
			// client.so: the same at 0xbc5060.
			static constexpr std::uint8_t linux_bytes[]{
			    0x53, 0x83, 0xec, 0x10, 0x8b, 0x5c, 0x24, 0x18, 0xff, 0x74, 0x24, 0x1c, 0x53, 0xe8, 0x6e,
			    0x9f, 0x35, 0x00, 0x8b, 0x03, 0xc7, 0x83, 0x7c, 0x01, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00,
			    0xc7, 0x83, 0x80, 0x01, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x84, 0x01, 0x00,
			    0x00, 0x0a, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x88, 0x01, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f };

			return size_fields_hold( find_recorded( sdk::CHUDQuickInfo::ApplySchemeSettings.signature( ), linux_bytes ),
			                         0x17c );
		}

		// the crosshair's size math, both clients' signatures with their size fields' offsets (docs/re/crosshair.md),
		// and the row.
		bool test_crosshair_scale( ) {
			if( !crosshair_math_holds( ) || !( os::linux_build ? crosshair_on_linux( ) : crosshair_on_windows( ) ) )
				return false;

			// the row: the stock 21 pixels across by default, up to 256.
			const crosshair_sizes_t stock{ 10, 6, 10, 1.0f };

			const auto& row = feature_info( CrosshairScale::which( ) );
			return row.m_default == 2 * stock.m_dot_gap + 1 && row.m_maximum == 256 &&
			       row.m_run_status == run_status_t::allowed && row.m_group == feature_group_t::client &&
			       settings::FeatureSettings::listed( CrosshairScale::which( ) );
		}

		// the stock crosshair's dots helper against both clients; the rows are off by default, allowed in runs, client
		// rows and listed in the settings.
		bool test_stock_crosshair_dots( ) {
			static constexpr std::uint8_t windows[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b,
			                                         0xd9, 0xe8, 0xc0, 0xdd, 0xe4, 0xff, 0x99, 0x2b, 0xc2, 0x8b,
			                                         0xf0, 0xd1, 0xfe, 0xe8, 0x94, 0xdd, 0xe4, 0xff, 0x8b, 0x0d,
			                                         0xe4, 0xc5, 0xe5, 0x10, 0xf3, 0x0f, 0x10, 0x45, 0x0c };
			static constexpr std::uint8_t linux_bytes[]{
			    0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x1c, 0xf3, 0x0f, 0x10, 0x44, 0x24, 0x38, 0x8b,
			    0x6c, 0x24, 0x30, 0x8b, 0x7c, 0x24, 0x34, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x0c, 0xe8,
			    0xd0, 0xe7, 0xd7, 0xff, 0x89, 0xc2, 0xc1, 0xea, 0x1f, 0x8d, 0x34, 0x02, 0xe8 };

			const Signature& dots = sdk::CHUDQuickInfo::DrawDots.signature( );
			if( !( os::linux_build ? fits_recorded( dots, linux_bytes, 7 ) : fits_recorded( dots, windows, 6 ) ) )
				return false;

			// the two rows: off by default, client rows, listed.
			for( const feature_t which : { crosshair::Crosshair::which( ), crosshair::CustomQuickhud::which( ) } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client ||
				    !settings::FeatureSettings::listed( which ) )
					return false;
			}

			return true;
		}

		// -- what a demo says of the holds and the angle decay rows --

		// one hold on two made-up copies of the write, with its row.
		struct held_row_t {
			explicit held_row_t( const char* name, held_cvar_t cvar ) : m_name{ name } {
				cvar_write_patch( held_write( cvar ), skipped_call( ), m_call );

				for( std::vector< std::uint8_t >& copy : m_copies )
					copy = m_call;

				m_hold.install( { m_copies[ 0 ].data( ), m_copies[ 1 ].data( ) }, cvar );
			}

			void report( Report& report ) const {
				m_hold.report( report, m_name, m_on, "off" );
			}

			std::string after( bool on ) {
				m_on = on;
				m_hold.set_enabled( on );

				return states_of( *this )[ m_name ];
			}

			const char*                 m_name;
			bool                        m_on{ };
			std::vector< std::uint8_t > m_call;
			std::vector< std::uint8_t > m_copies[ CvarHold::copy_count ];
			CvarHold                    m_hold;
		};

		// the row stays the same while its patch goes in, fails at the second copy, and goes in again.
		bool test_hold_reports( ) {
			held_row_t fov{ "hold_fov", held_cvar_t::fov };
			held_row_t gun{ "hold_viewmodel_fov", held_cvar_t::viewmodel_fov };

			const bool off = states_of( fov )[ "hold_fov" ] == "off copies=2 held=0";
			const bool on  = fov.after( true ) == "on copies=2 held=2" && gun.after( true ) == "on copies=2 held=2" &&
			                fov.after( false ) == "off copies=2 held=0";

			// something else stands in the second copy: the first is put back.
			fov.m_copies[ 1 ][ 0 ] = x86::nop;
			const bool failed      = fov.after( true ) == "failed copies=2 held=0" && fov.m_copies[ 0 ] == fov.m_call;
			const bool sibling     = states_of( gun )[ "hold_viewmodel_fov" ] == "on copies=2 held=2";

			fov.m_copies[ 1 ]    = fov.m_call;
			const bool recovered = fov.after( true ) == "on copies=2 held=2";

			// another tool takes a copy over: nobody knows what it does with ours.
			fov.m_copies[ 0 ][ 0 ] = x86::int3;
			const bool lost        = fov.after( false ) == "unknown copies=2 held=0";

			fov.m_copies[ 0 ] = fov.m_call;
			const bool again  = fov.after( true ) == "on copies=2 held=2";

			return off && on && failed && sibling && recovered && lost && again;
		}

		// the two rows on a made-up ApplyMouse, which only has to be long enough to hook, and a call in it.
		struct decay_rows_t {
			static constexpr std::size_t call_at{ 32 };
			static constexpr std::size_t prologue{ 5 };

			decay_rows_t( ) {
				const std::size_t size = os::page_size( );
				m_code                 = static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );

				std::memset( m_code, x86::nop, size );
				m_code[ call_at ] = x86::call_rel32;
				install( prologue );
			}

			~decay_rows_t( ) {
				m_view.remove( );
				os::free_pages( m_code, os::page_size( ) );
			}

			decay_rows_t( const decay_rows_t& )            = delete;
			decay_rows_t& operator=( const decay_rows_t& ) = delete;

			// too short a prologue can't be hooked.
			void install( std::size_t moved ) {
				const Address code{ m_code };
				m_view.install( { found_signature_t{ code, moved, {} } }, { code.add( call_at ), x86::branch_size } );
			}

			void report( Report& report ) const {
				m_view.report_minor( report, m_minor, "off" );
				m_view.report_small( report, m_small, "off" );
			}

			void set( bool minor, bool small_angles ) {
				m_minor = minor;
				m_small = small_angles;
				m_view.set_minor_enabled( minor );
				m_view.set_small_enabled( small_angles );
			}

			// Linux has no arc cosine to replace, so its row always says so.
			bool say( const char* minor, const char* small_angles ) const {
				states_t states = states_of( *this );

				return states[ "no_minor_angle_decay" ] == ( os::linux_build ? "unsupported" : minor ) &&
				       states[ "no_small_angle_decay" ] == small_angles;
			}

			std::uint8_t* m_code{ };
			AngleDecay    m_view;
			bool          m_minor{ };
			bool          m_small{ };
		};

		bool test_angle_decay_reports( ) {
			decay_rows_t rows;
			const bool   off = rows.say( "off", "off" );

			rows.set( true, true );
			const bool on = rows.say( "on", "on" );

			rows.set( false, true );
			const bool one = rows.say( "off", "on" );

			// the arc cosine's call isn't what it was, and then it is again.
			rows.m_code[ decay_rows_t::call_at ] = x86::nop;
			rows.set( true, true );
			const bool minor_failed = rows.say( "failed", "on" );

			rows.m_code[ decay_rows_t::call_at ] = x86::call_rel32;
			rows.set( true, true );
			const bool recovered = rows.say( "on", "on" );

			// ApplyMouse can't be hooked, and then it can.
			rows.set( false, false );
			rows.install( 1 );
			rows.set( true, true );
			const bool small_failed = rows.say( "on", "failed" );

			rows.set( false, false );
			rows.install( decay_rows_t::prologue );
			rows.set( true, true );
			const bool both = rows.say( "on", "on" );

			// another tool changed the call after us.
			rows.m_code[ decay_rows_t::call_at ] = x86::nop;
			rows.set( false, true );
			const bool lost = rows.say( "unknown", "on" );

			rows.set( false, false );
			return off && on && one && minor_failed && recovered && small_failed && both && lost;
		}

		constexpr test_t tests[]{
		    { "fixes_hold_reports", test_hold_reports },
		    { "fixes_angle_decay_reports", test_angle_decay_reports },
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

	const add_tests_t add{ tests };
}
