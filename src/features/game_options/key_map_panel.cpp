// what the chosen key does: its jobs, each with an x and its rare options under More, and Add another.
#include "key_map_screen.h"

#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>
#include <iterator>

namespace p2sr::game_options {
	namespace {
		using custom_actions::mode_t;

		const char* mode_text( mode_t mode ) noexcept {
			switch( mode ) {
			case mode_t::press:
				return "Each press";
			case mode_t::toggle:
				return "On and off with each press";
			case mode_t::hold:
				return "While held";
			}

			return "";
		}

		// a game action that lasts while its key is down: it can be a toggle instead.
		bool held_command( const std::string& command ) noexcept {
			return !command.empty( ) && command[ 0 ] == '+' && command.compare( 0, 5, "+p2sr" ) != 0;
		}

		std::int32_t base_of( std::size_t job ) noexcept {
			return ( static_cast< std::int32_t >( job ) + 1 ) * map_control::job_stride;
		}
	}

	// -- what shows --

	const bound_key_t* KeyMapScreen::chosen_key( ) const noexcept {
		return m_map.key( chosen_code( ) );
	}

	const custom_actions::action_t* KeyMapScreen::own_action( const key_job_t& job ) const noexcept {
		if( job.m_source != key_source_t::action || !m_model.custom_actions( ) )
			return nullptr;

		const custom_actions::action_t* const action    = m_model.custom_actions( )->find( job.m_action );
		const bool                            made_here = !action || single_command( *action ) || does_nothing( *action );

		return made_here ? nullptr : action;
	}

	void KeyMapScreen::publish_panel( ) {
		// "X does", "X in challenge mode".
		std::string title = m_map.face( chosen_code( ), place( ) ).m_job.empty( ) ? "does nothing" : "does";

		if( place( ) != map_place_t::everywhere )
			title = in_place( place( ) );
		if( chosen_code( ) == settings::key_escape )
			title = "opens the menu";
		if( chosen_code( ) == settings::key_none )
			title = "Pick a key";

		copy_text( m_key_name, short_key_name( chosen_code( ) ) );
		copy_text( m_title, title );

		m_lines.clear( );
		publish_jobs( );
		publish_maps( );

		// Add another, under the jobs.
		m_can_add = takes_action( ) && m_job_count > 0;
		m_adding  = m_adding && m_can_add;
		if( m_can_add )
			m_lines.push_back( { map_control::add } );

		// what the keyboard is on may be gone.
		bool there = false;
		for( const std::vector< std::int32_t >& line : m_lines )
			there = there || std::find( line.begin( ), line.end( ), m_control ) != line.end( );

		if( m_zone == zone_t::panel && !there )
			enter_panel( );
	}

	// what the picked action does, or else what to do next and what a place's tab changes.
	std::string KeyMapScreen::help_text( ) const {
		const char* const action = action_text( );
		if( action[ 0 ] )
			return action;

		if( chosen_code( ) == settings::key_none )
			return "Click a key or press it, then click what it should do. Or click an action first, then press its "
			       "key.";
		if( place( ) != map_place_t::everywhere )
			return "Changes here only count " + in_place( place( ) ) + ".";

		return "A click on an action puts it here. Drag this key onto another one to swap them.";
	}

	void KeyMapScreen::publish_jobs( ) {
		m_job_count  = 0;
		m_chip_count = 0;
		m_warns      = false;
		m_note[ 0 ]  = '\0';

		const bound_key_t* const key = chosen_key( );

		if( key ) {
			for( std::size_t index = 0; index < key->m_jobs.size( ); ++index ) {
				if( m_job_count < m_jobs.size( ) && shown_here( key->m_jobs[ index ] ) )
					show_job( key->m_jobs[ index ], index, m_open == static_cast< std::int32_t >( index ) );
			}

			if( place( ) == map_place_t::everywhere )
				copy_text( m_note, key->m_note );

			m_warns = m_map.several_actions( key->m_code, place( ) );
		}

		if( m_refused )
			copy_text( m_note, "That couldn't be done: the key can't take it, or your custom actions are full." );
		else if( m_wait == wait_t::swap )
			copy_text( m_note, "Press the key to swap with, or click it above. Esc cancels." );
	}

	// a place shows what the key does there and everywhere; Everywhere shows it all.
	bool KeyMapScreen::shown_here( const key_job_t& job ) const noexcept {
		return place( ) == map_place_t::everywhere || job.m_place.empty( ) || place_in( job.m_place, place( ) );
	}

	void KeyMapScreen::show_job( const key_job_t& job, std::size_t index, bool open ) {
		const bool       remap      = job.m_source == key_source_t::remap;
		const bool       usual      = place( ) != map_place_t::everywhere && job.m_place.empty( );
		const key_face_t face       = m_map.face( chosen_code( ), place( ) );
		const bool       only_usual = usual && !face.m_lit && !face.m_warning;

		job_view_t& view = m_jobs[ m_job_count++ ];
		view             = { };
		view.m_base      = base_of( index );
		copy_text( view.m_name, m_map.name_of( job ).m_label );
		copy_text( view.m_detail, detail_of( job ) );

		// under a place, what the key does everywhere can only be held back there; the rest is that tab's.
		view.m_more   = !remap && !usual;
		view.m_remove = !remap && ( !usual || only_usual );
		view.m_go_to  = remap;
		view.m_edit   = !usual && own_action( job );

		// its place, unless that is just the one picked.
		const std::string label = settings::place_label( job.m_place );
		if( label != map_place_label( place( ) ) )
			copy_text( view.m_place, label );

		view.m_mode     = -1;
		view.m_runs_too = -1;
		view.m_open     = open && view.m_more;
		show_controls( view );

		if( view.m_open ) {
			show_mode( job, view );
			show_place( job, view );
			m_lines.push_back( { map_control::swap } );
		}
	}

	// the keyboard's way through a job's buttons.
	void KeyMapScreen::show_controls( const job_view_t& view ) {
		std::vector< std::int32_t > line;

		if( view.m_go_to )
			line.push_back( view.m_base + map_control::go_to );
		if( view.m_edit )
			line.push_back( view.m_base + map_control::edit );
		if( view.m_more )
			line.push_back( view.m_base + map_control::open );
		if( view.m_remove )
			line.push_back( view.m_base + map_control::remove );

		if( !line.empty( ) )
			m_lines.push_back( line );
	}

	// how it works: each press, a toggle, or while the key is down; -1 when there is nothing to choose.
	std::int32_t KeyMapScreen::mode_of( const key_job_t& job ) const noexcept {
		if( const custom_actions::action_t* const own = own_action( job ) )
			return static_cast< std::int32_t >( own->m_mode );

		// one command lasts while its key is down, or is over at once.
		const std::string* command = &job.m_command;

		if( job.m_source == key_source_t::action ) {
			const custom_actions::action_t* const action = m_model.custom_actions( )->find( job.m_action );
			command                                      = action ? single_command( *action ) : nullptr;
		}

		return command && held_command( *command ) ? static_cast< std::int32_t >( mode_t::hold ) : -1;
	}

	void KeyMapScreen::show_mode( const key_job_t& job, job_view_t& view ) {
		view.m_mode  = mode_of( job );
		view.m_press = own_action( job ) != nullptr;
		if( view.m_mode < 0 )
			return;

		const std::int32_t          first = view.m_base + map_control::mode;
		std::vector< std::int32_t > line{ first + 1, first + 2 };

		if( view.m_press )
			line.insert( line.begin( ), first );

		m_lines.push_back( line );
	}

	// the robot and the maps it is only for, and what becomes of the key's usual job there.
	void KeyMapScreen::show_place( const key_job_t& job, job_view_t& view ) {
		if( !m_model.custom_actions( ) )
			return;

		std::vector< std::int32_t > line;

		for( std::size_t index = 0; index < std::size( settings::condition_names ); ++index ) {
			const settings::condition_name_t& name = settings::condition_names[ index ];
			if( !( name.m_bit & settings::only_in::colours ) )
				continue;

			chip_t& chip = m_chips[ m_chip_count++ ];
			chip.m_index = static_cast< std::int32_t >( index );
			chip.m_on    = ( job.m_place.m_where & name.m_bit ) != 0;
			copy_text( chip.m_label, name.m_label );

			line.push_back( view.m_base + map_control::place + chip.m_index );
		}

		line.push_back( view.m_base + map_control::maps );
		m_lines.push_back( line );

		if( !job.m_place.m_maps.empty( ) )
			copy_text( view.m_maps, settings::maps_text( job.m_place.m_maps ) );

		// the usual job stays off there, or runs too.
		const std::string usual = usual_job( );
		if( !job.m_own_key || job.m_place.empty( ) || usual.empty( ) )
			return;

		view.m_runs_too = job.m_runs_too ? 1 : 0;
		copy_text( view.m_usual, usual );
		m_lines.push_back( { view.m_base + map_control::stays_off, view.m_base + map_control::runs_too } );
	}

	// what the key does where nothing else is set: its first job for everywhere, or empty.
	std::string KeyMapScreen::usual_job( ) const {
		const bound_key_t* const key = chosen_key( );
		if( !key )
			return { };

		for( const key_job_t& job : key->m_jobs ) {
			if( job.m_source != key_source_t::remap && job.m_place.empty( ) )
				return m_map.name_of( job ).m_label;
		}

		return { };
	}

	// the line under a job's name.
	std::string KeyMapScreen::detail_of( const key_job_t& job ) const {
		if( job.m_source == key_source_t::remap )
			return "While " + job.m_where + " is on";

		const bool here = place( ) != map_place_t::everywhere;
		if( job.m_place.empty( ) ) {
			const bool replaced = here && m_map.face( chosen_code( ), place( ) ).m_lit;
			return replaced ? "Everywhere else" : "Everywhere";
		}

		// an action's steps, where its place is open; else how it works.
		const custom_actions::action_t* const own = own_action( job );
		if( here )
			return own ? m_page.m_steps( m_page.m_context, job.m_action ) : "Only here";

		std::string       detail = own ? std::string{ mode_text( own->m_mode ) } + ". " : "";
		const std::string usual  = usual_job( );

		if( usual.empty( ) )
			detail += "The key does nothing elsewhere.";
		else if( job.m_runs_too )
			detail += "There it runs together with " + usual + ".";
		else
			detail += "There it takes the place of " + usual + ".";

		return detail;
	}

	// -- a control --

	void KeyMapScreen::act( std::int32_t control ) {
		// the keyboard goes on from a control that was clicked while it is here.
		if( m_zone == zone_t::panel )
			m_control = control;

		if( control >= map_control::map_row )
			toggle_map( static_cast< std::size_t >( control - map_control::map_row ) );
		else if( control >= map_control::job_stride )
			act_on_job( static_cast< std::size_t >( control / map_control::job_stride - 1 ),
			            control % map_control::job_stride );
		else if( control == map_control::add )
			start_adding( );
		else if( control == map_control::swap )
			wait_for( wait_t::swap );
	}

	void KeyMapScreen::act_on_job( std::size_t job, std::int32_t control ) {
		const bound_key_t* const key = chosen_key( );
		if( !key || job >= key->m_jobs.size( ) )
			return;

		const auto shown = static_cast< std::int32_t >( job );

		switch( control ) {
		case map_control::open:
			open_job( m_open == shown ? -1 : shown );
			publish( );
			return;

		case map_control::remove:
			remove_job( job );
			return;

		case map_control::go_to:
		case map_control::edit:
			m_page.m_edit_action( m_page.m_context, key->m_jobs[ job ].m_action );
			return;

		case map_control::maps:
			m_choosing_maps  = !m_choosing_maps;
			m_map_query[ 0 ] = '\0';

			// letters go on into its search.
			m_zone    = zone_t::panel;
			m_control = base_of( job ) + map_control::maps;
			publish( );
			return;

		default:
			change_job( job, control );
			return;
		}
	}

	// under a place, the job a key has everywhere is only held back there.
	void KeyMapScreen::remove_job( std::size_t job ) {
		const bool usual = place( ) != map_place_t::everywhere && chosen_key( )->m_jobs[ job ].m_place.empty( );
		const bool done  = usual ? m_editor.clear( chosen_code( ), place( ) )
		                         : m_editor.remove( chosen_code( ), job, place( ) );

		open_job( -1 );
		edited( done );
	}

	// how it works, where, and whether the usual job runs too.
	void KeyMapScreen::change_job( std::size_t job, std::int32_t control ) {
		const std::int32_t code = chosen_code( );
		const key_job_t    old  = chosen_key( )->m_jobs[ job ];

		if( control == map_control::stays_off || control == map_control::runs_too ) {
			edited( m_editor.set_runs_too( code, job, control == map_control::runs_too ) );
			return;
		}

		// a colour chip.
		const auto chip = static_cast< std::size_t >( control - map_control::place );

		if( control >= map_control::place && chip < std::size( settings::condition_names ) ) {
			settings::place_t place = old.m_place;
			place.m_where ^= settings::condition_names[ chip ].m_bit;

			change_place( job, place );
			return;
		}

		// a way to work, unless it does already.
		const std::int32_t mode = control - map_control::mode;
		if( mode < 0 || mode >= custom_actions::mode_count || mode == mode_of( old ) )
			return;

		const bool done = m_editor.set_mode( code, job, static_cast< mode_t >( mode ) );

		reopen( old );
		edited( done );
	}

	void KeyMapScreen::change_place( std::size_t job, const settings::place_t& place ) {
		const key_job_t old  = chosen_key( )->m_jobs[ job ];
		const bool      done = m_editor.set_place( chosen_code( ), job, place );

		reopen( old );
		edited( done );
	}

	void KeyMapScreen::toggle_map( std::size_t index ) {
		const bound_key_t* const key = chosen_key( );
		if( !key || m_open < 0 || static_cast< std::size_t >( m_open ) >= key->m_jobs.size( ) )
			return;

		const auto        job   = static_cast< std::size_t >( m_open );
		settings::place_t place = key->m_jobs[ job ].m_place;

		if( m_map_search.toggle( place.m_maps, index ) )
			change_place( job, place );
	}

	// -- the job that is open --

	void KeyMapScreen::open_job( std::int32_t job ) {
		m_open           = job;
		m_choosing_maps  = false;
		m_map_query[ 0 ] = '\0';
	}

	// the job just edited stays open. it may stand elsewhere in the key's entry now, one of the game's as an action.
	void KeyMapScreen::reopen( const key_job_t& old ) {
		m_open = -1;

		const bound_key_t* const key = chosen_key( );
		if( !key || !m_model.custom_actions( ) )
			return;

		// a game command that got an action has the newest one.
		const auto&         actions = m_model.custom_actions( )->actions( );
		const std::uint32_t newest  = actions.empty( ) ? 0 : actions.back( ).m_id;
		const std::uint32_t action  = old.m_action != 0 ? old.m_action : newest;
		const std::string   name    = m_map.name_of( old ).m_label;

		for( std::size_t index = 0; index < key->m_jobs.size( ); ++index ) {
			const key_job_t& job   = key->m_jobs[ index ];
			const bool       same  = job.m_source == key_source_t::action && job.m_action == action;
			const bool       named = job.m_source != key_source_t::remap && m_map.name_of( job ).m_label == name;

			if( same || named )
				m_open = static_cast< std::int32_t >( index );
		}

		// it left the place that shows.
		const bool left = m_open >= 0 &&
		                  !place_in( key->m_jobs[ static_cast< std::size_t >( m_open ) ].m_place, place( ) );
		if( left )
			m_place = static_cast< std::int32_t >( map_place_t::everywhere );
	}

	// -- the maps of its place --

	void KeyMapScreen::publish_maps( ) {
		const bound_key_t* const key  = chosen_key( );
		const auto               open = static_cast< std::size_t >( m_open );

		m_choosing_maps = m_choosing_maps && key && m_open >= 0 && open < key->m_jobs.size( );
		if( !m_choosing_maps ) {
			m_map_search.clear( );
			return;
		}

		m_map_search.find( key->m_jobs[ open ].m_place.m_maps, m_map_query );

		for( std::size_t row = 0; row < m_map_search.count( ); ++row )
			m_lines.push_back( { map_control::map_row + m_map_search.rows( )[ row ].m_index } );
	}

	void KeyMapScreen::search_maps( const char* query ) {
		copy_text( m_map_query, query );
		publish( );
	}

	void KeyMapScreen::field_key( std::int32_t key ) {
		m_field_key = key;
	}
}
