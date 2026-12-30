#include "angle_decay.h"

#include "client.h"
#include "client/entities.h"
#include "console.h"
#include "fixes.h"
#include "os.h"
#include "report.h"
#include "run/run_mode.h"
#include "x86.h"

#include <cstdlib>
#include <cstring>
#include <vector>

namespace p2sr {

	AngleDecay* AngleDecay::m_instance{ };

	namespace {
		// the argument at index as a number, or fallback when there are fewer.
		float number_or( const sdk::CCommand& command, int index, float fallback ) noexcept {
			return command.ArgC( ) > index ? static_cast< float >( std::atof( command.Arg( index ) ) ) : fallback;
		}
	}

	float precise_acos( float cosine ) noexcept {
		return std::acos( cosine );
	}

	AngleDecay::~AngleDecay( ) {
		remove( );
	}

	bool AngleDecay::install( sdk::IClientEntityList* entities ) {
		// a function that is hooked isn't found.
		remove( );

		// ApplyMouse, and in it the two calls that find the player's up vector.
		const auto apply_mouse = &sdk::C_Paint_Input::ApplyMouse;
		if( !apply_mouse || !&sdk::C_BasePlayer::GetLocalPlayer || !&sdk::C_Portal_Player::GetPortalPlayerLocalData )
			return false;

		// the arc cosine's call, which only the Windows game has.
		marked_code_t acos_call{ };
		if( sdk::C_Paint_Input::apply_mouse_acos.ported( ) ) {
			acos_call = sdk::C_Paint_Input::apply_mouse_acos.find( ).mark( 1 );
			if( !acos_call.lead( ) )
				return false;
		}

		if( !install( apply_mouse, acos_call ) )
			return false;

		// only the test needs the input object, so the rows work without it.
		m_entities = entities;
		m_input    = &sdk::input;

		return true;
	}

	bool AngleDecay::install( const apply_mouse_hook_t::address_t& apply_mouse, const marked_code_t& acos_call ) {
		remove( );

		if( m_instance )
			return false;

		if( acos_call.m_start ) {
			if( !build_thunk( ) )
				return false;

			m_acos_call = acos_call.m_start.as< std::uint8_t* >( );
			std::memcpy( m_acos_original, m_acos_call, sizeof( m_acos_original ) );
		}

		// everything was found, so it counts as installed from here on.
		m_function = apply_mouse;
		m_instance = this;

		return true;
	}

	bool AngleDecay::build_thunk( ) {
		// the game passes the argument in st0 and wants the result there, and precise_acos is a cdecl function. its
		// float comes back in st0 already, so the code is: sub esp, 4; fstp dword [esp]; call precise_acos; add esp,
		// 4; ret. nothing in ApplyMouse keeps a caller-saved register across the call (docs/re/angle_decay.md).
		const std::size_t size  = os::page_size( );
		auto* const       thunk = static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write ) );
		if( !thunk )
			return false;

		// put the code together: up to the call, the call, and the rest.
		std::vector< std::uint8_t > code{ x86::arithmetic_rm_imm8, x86::sub_esp, 4,
		                                  x86::float_group, x86::fstp_sib, x86::at_esp };
		const auto                  call = x86::relative_call( Address{ thunk + code.size( ) },
		                                                       Address{ reinterpret_cast< void* >( &precise_acos ) } );
		code.insert( code.end( ), call.begin( ), call.end( ) );
		code.insert( code.end( ), { x86::arithmetic_rm_imm8, x86::add_esp, 4, x86::ret } );
		std::memcpy( thunk, code.data( ), code.size( ) );

		// from here on the page is only run, never written.
		os::protection_t ignored{ };
		if( call.empty( ) || !os::protect( thunk, size, os::protection_t::read_execute, &ignored ) ) {
			os::free_pages( thunk, size );
			return false;
		}

		os::flush_instruction_cache( thunk, size );

		m_thunk      = thunk;
		m_thunk_size = size;

		return true;
	}

	void AngleDecay::remove( ) {
		set_small_enabled( false );

		// the page has to stay while another tool's later patch keeps ours in place.
		if( m_acos_patch.remove( ) ) {
			if( m_thunk )
				os::free_pages( m_thunk, m_thunk_size );

			m_thunk      = nullptr;
			m_thunk_size = 0;
		}

		// nothing here counts as found any more.
		m_function  = { };
		m_acos_call = nullptr;
		m_input     = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void AngleDecay::set_minor_enabled( bool enabled ) {
		if( !minor_available( ) )
			return;

		// off: the game's own call again. the game test reads these lines.
		if( !enabled ) {
			if( !m_acos_patch.installed( ) )
				return;

			if( m_acos_patch.remove( ) )
				console_detail( "[p2sr] no_minor_angle_decay: the view's arc cosine is the game's again\n" );
			else
				m_minor_lost = !m_acos_patch.installed( );

			return;
		}

		if( m_acos_patch.installed( ) || !m_thunk )
			return;

		// on: the call goes to our code.
		const std::vector< std::uint8_t > original( std::begin( m_acos_original ), std::end( m_acos_original ) );
		if( !m_acos_patch.install( m_acos_call, original, m_thunk ) )
			return;

		m_minor_lost = false;
		console_detail( "[p2sr] no_minor_angle_decay: the view's arc cosine is computed in float\n" );
	}

	void AngleDecay::set_small_enabled( bool enabled ) {
		// off: ApplyMouse runs without us again.
		if( !enabled ) {
			if( !m_ApplyMouse.installed( ) )
				return;

			if( m_ApplyMouse.remove( ) )
				console_detail( "[p2sr] no_small_angle_decay: off\n" );
			else
				m_small_lost = !m_ApplyMouse.installed( );

			return;
		}

		if( !installed( ) || m_ApplyMouse.installed( ) )
			return;

		// on: ApplyMouse goes through us.
		if( !m_ApplyMouse.install< &ApplyMouse >( m_function ) )
			return;

		m_small_lost = false;
		console_detail( "[p2sr] no_small_angle_decay: an axis the mouse didn't move keeps its angle\n" );
	}

	void AngleDecay::report_minor( Report& report, bool wanted, const char* idle ) const {
		// a game that computes it in float already has nothing to replace.
		const bool        applies = sdk::C_Paint_Input::apply_mouse_acos.ported( );
		const char* const word    = effect_word( wanted, minor_enabled( ), m_minor_lost, idle );

		report.state( "no_minor_angle_decay", applies ? word : "unsupported" );
	}

	void AngleDecay::report_small( Report& report, bool wanted, const char* idle ) const {
		report.state( "no_small_angle_decay", effect_word( wanted, small_enabled( ), m_small_lost, idle ) );
	}

	bool AngleDecay::upright( int slot ) const noexcept {
		sdk::C_BaseEntity* const player = m_entities && slot >= 0 ? m_entities->GetClientEntity( slot + 1 ) : nullptr;
		if( !player )
			return false;

		const auto* const local_data =
		    sdk::C_Portal_Player::GetPortalPlayerLocalData( static_cast< sdk::C_Portal_Player* >( player ) );
		return local_data && local_data->m_Up.m_z == 1.0f;
	}

	bool AngleDecay::hold_still( int passes, float mouse_y, float ( &angles )[ 3 ] ) const {
		// ApplyMouse does nothing without a local player.
		sdk::CInput* const input = installed( ) && m_input ? *m_input : nullptr;
		if( !input || !sdk::C_BasePlayer::GetLocalPlayer( -1 ) )
			return false;

		// ApplyMouse writes the mouse into a user command. the game's is smaller than this.
		alignas( 16 ) std::uint8_t command[ 0x100 ]{ };

		for( int pass = 0; pass < passes; ++pass )
			input->ApplyMouse( 0, angles, command, 0.0f, mouse_y );

		return true;
	}

	void AngleDecay::ApplyMouse( sdk::C_Paint_Input* input, int slot, float* angles, void* command, float mouse_x,
	                             float mouse_y ) {
		// nothing to put back: only the game's own.
		AngleDecay* const self = m_instance;
		if( !self || !angles ) {
			m_ApplyMouse.original( input, slot, angles, command, mouse_x, mouse_y );
			return;
		}

		// let the game turn the view, then put back what the mouse didn't ask for.
		const float before[ 3 ]{ angles[ 0 ], angles[ 1 ], angles[ 2 ] };
		m_ApplyMouse.original( input, slot, angles, command, mouse_x, mouse_y );

		float after[ 3 ]{ angles[ 0 ], angles[ 1 ], angles[ 2 ] };
		hold_unmoved_angles( before, after, mouse_x, mouse_y, self->upright( slot ), small_angle_decay_min_pitch );
		angles[ 0 ] = after[ 0 ];
		angles[ 1 ] = after[ 1 ];
	}

	// -- no_small_angle_decay --

	SmallAngleDecay::SmallAngleDecay( )
	    : Feature{ "no_small_angle_decay",
	               "stop the view drifting after small turns: an axis the mouse didn't move this frame keeps its angle, "
	               "as SAR's sar_patch_small_angle_decay does" } {
		row( "Fixes", "No small angle decay",
		     "The view doesn't drift while the mouse is still, with or without a snap." );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	void SmallAngleDecay::install( ) {
		Fixes& fixes = get< Fixes >( );

		fixes.commands( ).add( "p2sr_angle_decay_test",
		                       "Development: run the game's ApplyMouse this many times with the mouse still on a view at "
		                       "the pitch clamp, as the angle decay rows have it, and print where the view ends: "
		                       "p2sr_angle_decay_test <passes>.",
		                       &test_command );

		if( !m_view.install( fixes.interfaces( ).entity_list( ) ) )
			fail( "the client's ApplyMouse wasn't found on this build; the view drifts as the game has it" );
	}

	void SmallAngleDecay::remove( ) {
		m_view.remove( );
	}

	void SmallAngleDecay::set_enabled( bool on ) {
		m_view.set_small_enabled( on );
	}

	void SmallAngleDecay::report( Report& report ) const {
		m_view.report_small( report, on( ), state_word( ) );
	}

	void SmallAngleDecay::test_command( const sdk::CCommand& command ) {
		// refused in run mode, though it changes nothing in the game: the angles are the command's own.
		if( !g_client.get< run_mode::RunMode >( ).may_develop( "p2sr_angle_decay_test" ) )
			return;

		// the arguments, or a view at the pitch clamp and a mouse that doesn't move.
		const int   passes  = command.ArgC( ) > 1 ? std::atoi( command.Arg( 1 ) ) : 0;
		const float pitch   = number_or( command, 2, angle_decay_test_pitch );
		const float mouse_y = number_or( command, 3, 0.0f );
		float       angles[ 3 ]{ pitch, angle_decay_test_yaw, 0.0f };

		// run the passes, and print where the view ends.
		const AngleDecay& view = g_client.get< SmallAngleDecay >( ).view( );
		if( passes <= 0 || !view.hold_still( passes, mouse_y, angles ) ) {
			console_print( "[p2sr] angle_decay test: needs a level, a positive pass count and the fixes' signatures "
			               "(p2sr_angle_decay_test <passes> [pitch] [mouse y])\n" );

			return;
		}

		console_print(
		    "[p2sr] angle_decay test: %d passes, mouse y %g, from %.6f %.6f to %.6f %.6f (minor %s, small %s)\n",
		    passes, mouse_y, pitch, angle_decay_test_yaw, angles[ 0 ], angles[ 1 ], view.minor_enabled( ) ? "on" : "off",
		    view.small_enabled( ) ? "on" : "off" );
	}

	// -- no_minor_angle_decay --

	MinorAngleDecay::MinorAngleDecay( )
	    : Feature{ "no_minor_angle_decay",
	               "stop the view drifting from the pitch clamp: the game's pitch arc cosine is computed precisely in "
	               "float, as SAR's sar_patch_minor_angle_decay does (Windows)" } {
		row( "Fixes", "No minor angle decay",
		     "The view doesn't drift while you look straight up or down, with or without a snap." );
		goes_in( stage_t::first_frame );
		after< SmallAngleDecay >( );
	}

	void MinorAngleDecay::install( ) {
		if( !get< SmallAngleDecay >( ).view( ).minor_available( ) )
			fail( sdk::C_Paint_Input::apply_mouse_acos.ported( )
			          ? "the client's ApplyMouse or its arc cosine call wasn't found on this build; the view drifts as "
			            "the game has it"
			          : "not applicable here: this OS's game computes the pitch in float already" );
	}

	void MinorAngleDecay::set_enabled( bool on ) {
		get< SmallAngleDecay >( ).view( ).set_minor_enabled( on );
	}

	void MinorAngleDecay::report( Report& report ) const {
		get< SmallAngleDecay >( ).view( ).report_minor( report, on( ), state_word( ) );
	}

}
