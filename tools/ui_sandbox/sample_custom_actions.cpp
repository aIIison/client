#include "sample_custom_actions.h"

#include "../../tests/private_member.h"
#include "files.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace p2sr::tests {
	namespace {
		// what the step search lists, and the picture of the keys.
		std::vector< custom_actions::pick_row_t > custom_actions::CustomActionsPage::* g_picks{ };
		std::size_t custom_actions::CustomActionsPage::* g_pick_count{ };
		game_options::KeyMapScreen game_options::GameOptionsScreen::* g_key_map{ };
	}

	template struct private_member_t< g_picks, &custom_actions::CustomActionsPage::m_picks >;
	template struct private_member_t< g_pick_count, &custom_actions::CustomActionsPage::m_pick_count >;
	template struct private_member_t< g_key_map, &game_options::GameOptionsScreen::m_key_map >;
}

namespace p2sr::sandbox {
	SampleCustomActions::SampleCustomActions( Client& client, SampleGameOptions& options )
	    : m_client( client ), m_options( options ), m_actions( client.get< custom_actions::CustomActions >( ) ),
	      m_page( client.get< custom_actions::CustomActionsPage >( ) ) {
	}

	SampleCustomActions::~SampleCustomActions( ) {
		m_page.remove( );
		m_actions.remove( );
	}

	bool SampleCustomActions::prepare( ) {
		// without the actions that the last run left.
		remove_file( m_client.user_data( ) + "/" + custom_actions::CustomActions::file_name );

		m_actions.install( );
		m_page.install( );

		// a zoom while held, a crouch toggle and a quieter coop, the first two on keys.
		const std::uint32_t zoom   = m_actions.add( "Crouch zoom" );
		const std::uint32_t crouch = m_actions.add( "Crouch toggle" );
		const std::uint32_t quiet  = m_actions.add( "Quiet music" );
		const std::uint32_t scroll = m_actions.add( "Scroll jump" );
		const bool          held   = add_zoom( zoom ) && add_crouch_toggle( crouch );
		const bool          added  = held && add_quiet_music( quiet ) && add_scroll_jump( scroll );

		m_options.add_bind( "MOUSE4", custom_actions::action_bind( zoom ).c_str( ) );
		m_options.add_bind( "c", custom_actions::action_bind( crouch ).c_str( ) );

		// a Settings row's key, for Your keys.
		m_options.add_bind( "g", "p2sr_toggle fullgame_chapter_splits" );

		return added && m_actions.problem( ).empty( ) && m_page.problem( ).empty( );
	}

	bool SampleCustomActions::add_zoom( std::uint32_t id ) {
		using namespace custom_actions;

		const bool options = m_actions.add_step( id, { step_kind_t::option, "cl_fov", "60" } ) &&
		                     m_actions.add_step( id, { step_kind_t::option, "sensitivity", "0.3" } );

		return m_actions.set_mode( id, mode_t::hold ) && options &&
		       m_actions.add_step( id, { step_kind_t::game_action, "+duck", "" } );
	}

	bool SampleCustomActions::add_crouch_toggle( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_mode( id, mode_t::toggle ) &&
		       m_actions.add_step( id, { step_kind_t::game_action, "+duck", "" } );
	}

	bool SampleCustomActions::add_quiet_music( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_condition( id, settings::only_in::coop ) &&
		       m_actions.add_step( id, { step_kind_t::option, "snd_musicvolume", "0" } ) &&
		       m_actions.add_step( id, { step_kind_t::option, "volume", "20" } );
	}

	bool SampleCustomActions::add_scroll_jump( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_mode( id, mode_t::hold ) &&
		       m_actions.add_step( id, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) &&
		       m_actions.add_step( id, { step_kind_t::key_remap, "MWHEELDOWN", "+duck" } );
	}

	bool SampleCustomActions::start( const std::string& state ) {
		if( state == "keys" )
			return show_keys( );

		if( state == "map" )
			return show_map( );

		game_options::GameOptionsScreen& page = m_options.screen( );
		if( !page.open( ) || !page.select_section( page.action_section( ) ) )
			return false;

		if( state == "editor" )
			show_editor( );

		if( state == "remap_key" || state == "remap" )
			return show_remap( state == "remap" );

		return true;
	}

	// a runner's keys, three of them different in challenge mode and one in coop, with X chosen.
	bool SampleCustomActions::show_map( ) {
		constexpr const char* binds[][ 2 ]{
		    { "w", "+forward" },
		    { "CTRL", "+duck" },
		    { "SHIFT", "+p2sr_hold slow_walk" },
		    { "ALT", "" },
		    { "TAB", "+remote_view; +mouse_menu_taunt" },
		    { "q", "+mouse_menu" },
		    { "t", "+voicerecord" },
		    { "f", "+mouse_menu_taunt" },
		    { "g", "" },
		    { "z", "p2sr_snap next" },
		    { "x", "p2sr_snap reset" },
		    { "c", "" },
		    { "b", "p2sr_timescale" },
		    { "F7", "p2sr_trigger edit" },
		    { "F8", "p2sr_trigger zone" },
		    { "F9", "p2sr_goto" },
		    { "MOUSE3", "+zoom" },
		    { "MOUSE4", "+remote_view" },
		    { "MOUSE5", "p2sr_load" },
		};

		game_options::GameOptionsScreen& page = m_options.screen( );

		for( const auto& bind : binds )
			page.model( ).bind( settings::key_named( bind[ 0 ] ), bind[ 1 ] );

		// the jobs for a place, on their keys.
		const std::uint32_t ghost = m_actions.add( "Ghost on/off" );
		m_actions.add_step( ghost, { custom_actions::step_kind_t::setting, "ghost_enabled", "1" } );

		constexpr const char* place_keys[]{ "x", "c", "n", nullptr, "g" };

		for( std::size_t index = 0; index < m_actions.actions( ).size( ) && index < std::size( place_keys ); ++index ) {
			const std::uint32_t id = m_actions.actions( )[ index ].m_id;
			if( !place_keys[ index ] )
				continue;

			if( index != 2 )
				m_actions.set_condition( id, settings::only_in::challenge_mode );

			m_actions.add_key( id, settings::key_named( place_keys[ index ] ) );
		}

		if( !page.open( ) )
			return false;

		( page.*tests::g_key_map ).select_key( settings::key_named( "x" ) );

		return true;
	}

	// the last of Your keys' entries, the scroll wheel's remaps among them.
	bool SampleCustomActions::show_keys( ) {
		using game_options::GameOptionsModel;

		m_options.screen( ).show_map( false );

		GameOptionsModel& model = m_options.screen( ).model( );
		model.refresh( );

		std::size_t last = GameOptionsModel::key_base;
		while( model.bound_key( last + 1 ) )
			++last;

		return m_options.screen( ).reveal( game_options::GameOptionsScreen::key_section,
		                                   static_cast< std::int32_t >( last ) );
	}

	// the editor on the first action, its step search open, after a second game action was picked.
	void SampleCustomActions::show_editor( ) {
		m_page.edit( 0 );
		m_page.open_picker( );
		m_page.search( "a" );

		const auto& picks   = m_page.*tests::g_picks;
		const auto  end     = picks.begin( ) + static_cast< std::ptrdiff_t >( m_page.*tests::g_pick_count );
		const auto  refused = std::find_if( picks.begin( ), end, []( const auto& pick ) { return pick.m_refused; } );

		if( refused != end )
			m_page.pick( static_cast< std::size_t >( refused->m_index ) );
	}

	// the "Key does..." step: waiting for its key on the scrolling action, then (search) the search of what the
	// key does, after Mouse wheel up.
	bool SampleCustomActions::show_remap( bool search ) {
		// the other actions out of the way, so the editor fits the picture.
		for( std::uint32_t id = 1; id <= 3; ++id )
			m_actions.erase( id );

		m_page.refresh( );
		m_page.edit( 0 );
		m_page.open_picker( );
		m_page.search( "key" );

		// a remap step needs a key picked; a search looks for the second one.
		if( m_page.*tests::g_pick_count == 0 )
			return false;

		const auto first = static_cast< std::size_t >( ( m_page.*tests::g_picks )[ 0 ].m_index );
		if( !m_page.pick( first ) )
			return false;

		if( !search )
			return true;

		if( !m_page.remap_captured( settings::key_named( "MWHEELUP" ) ) )
			return false;

		m_page.search( "ju" );

		return true;
	}
}
