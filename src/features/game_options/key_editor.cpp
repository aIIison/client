// the key map's edits: giving, changing, taking and swapping what keys do, everywhere or in one place.
#include "key_editor.h"

#include "settings/settings_keys.h"
#include "text.h"

#include <algorithm>

namespace p2sr::game_options {
	namespace {
		std::string key_name( std::int32_t code ) {
			const char* const name = settings::key_display_name( code );
			return name ? name : "The key";
		}

		// " in challenge mode"; empty for everywhere.
		std::string where( const settings::place_t& place ) {
			if( place.empty( ) )
				return { };

			// a map keeps its name's capital.
			std::string label = settings::place_label( place );
			if( place.m_where != settings::only_in::anywhere )
				label[ 0 ] = lowercase( label[ 0 ] );

			return " in " + label;
		}

		// whether an action's place is under every tab that another one is under, so it can do a job there.
		bool covers( const settings::place_t& place, const settings::place_t& other ) {
			if( place.empty( ) || !other.m_maps.empty( ) )
				return place.m_where == other.m_where && place.m_maps == other.m_maps;

			for( std::size_t index = 0; index < map_place_count; ++index ) {
				const auto tab = static_cast< map_place_t >( index );
				if( place_in( other, tab ) && !place_in( place, tab ) )
					return false;
			}

			return true;
		}
	}

	// -- giving a key something to do --

	bool KeyEditor::give( std::int32_t code, const std::string& command, map_place_t place, bool beside ) {
		if( !custom_actions::ownable( code ) || command.empty( ) )
			return false;

		const std::string text = key_name( code ) + " does " + m_map.name_of( command ).m_label +
		                         where( place_of( place ) );
		const auto before = m_model.before_edit( );

		// the only thing it does there, unless it stays beside what it has.
		bool done = beside ||
		            ( place == map_place_t::everywhere ? m_model.bind( code, "" ) : take_place_jobs( code, place ) );

		const bool taken = beside && m_map.face( code, place ).m_lit;
		const bool usual = !beside && place != map_place_t::everywhere && command == m_model.command_on( code );

		// what it does everywhere needs no job there.
		done = done && ( usual || add_job( code, command, place_of( place ), taken ) );

		return finish( before, text, done );
	}

	// one step for Undo. an edit that failed on the way is taken back at once.
	bool KeyEditor::finish( const GameOptionsModel::before_t& before, const std::string& text, bool done ) {
		const std::uint32_t edits = m_model.undo_serial( );
		m_model.keep_undo( before, text.c_str( ) );

		if( !done && m_model.undo_serial( ) != edits )
			m_model.undo( );

		m_model.relist( );

		return done;
	}

	bool KeyEditor::add_job( std::int32_t code, const std::string& command, const settings::place_t& place,
	                         bool runs_too ) {
		if( place.empty( ) )
			return add_everywhere( code, command );
		if( !m_model.custom_actions( ) )
			return false;

		const std::uint32_t action = action_for( command, place );
		if( action == 0 )
			return false;

		if( runs_too )
			actions( ).set_runs_too( action, true );

		return actions( ).add_key( action, code );
	}

	bool KeyEditor::add_everywhere( std::int32_t code, const std::string& command ) {
		std::uint32_t id{ };
		const bool    custom = m_model.custom_actions( ) && custom_actions::parse_action_bind( command.c_str( ), id );

		// one that works in a place only has its keys itself.
		const custom_actions::action_t* const action = custom ? actions( ).find( id ) : nullptr;
		if( action && !action->m_place.empty( ) )
			return actions( ).add_key( id, code );

		return m_model.also_bind( code, command.c_str( ) );
	}

	// the action that does a command in a place: the player's own, or a new one for this key. 0 when the list is full.
	std::uint32_t KeyEditor::action_for( const std::string& command, const settings::place_t& place ) {
		std::uint32_t id{ };
		if( custom_actions::parse_action_bind( command.c_str( ), id ) )
			return action_there( id, place );

		id = make_action( command );
		put_in( id, place );

		return id;
	}

	// a new action that does one command, or nothing for none: it holds the key back.
	std::uint32_t KeyEditor::make_action( const std::string& command ) {
		const std::string label = command.empty( ) ? nothing_name : m_map.name_of( command ).m_label;
		const std::string name  = actions( ).free_name( label.c_str( ) );

		const std::uint32_t id = actions( ).add( name.c_str( ) );
		if( id != 0 && !command.empty( ) )
			actions( ).add_step( id, { custom_actions::step_kind_t::game_action, command, "" } );

		return id;
	}

	// another one that does the same, without a key. 0 when the list is full.
	std::uint32_t KeyEditor::copy_of( std::uint32_t action ) {
		const custom_actions::action_t* const found = actions( ).find( action );
		if( !found )
			return 0;

		// one made here goes by its command, and so does its copy.
		const std::string* const single = single_command( *found );
		if( !own( *found ) && ( single || does_nothing( *found ) ) )
			return make_action( single ? std::string{ *single } : "" );

		return actions( ).duplicate( action );
	}

	void KeyEditor::put_in( std::uint32_t action, const settings::place_t& place ) {
		actions( ).set_maps( action, place.m_maps );
		actions( ).set_condition( action, place.m_where );
	}

	// whether an action is the player's own, not one made here for a command.
	bool KeyEditor::own( const custom_actions::action_t& action ) const {
		return m_map.name_of( action_job( action ) ).m_kind == job_kind_t::own;
	}

	std::uint32_t KeyEditor::action_there( std::uint32_t action, const settings::place_t& place ) {
		const custom_actions::action_t* const found = actions( ).find( action );
		if( !found )
			return 0;

		if( covers( found->m_place, place ) )
			return action;

		// one without a key gets its place now. one that is in use elsewhere stays, and its copy works here.
		const std::string bind   = custom_actions::action_bind( action );
		const bool        unused = found->m_place.empty( ) && m_model.keys_of( bind.c_str( ) ).empty( );

		const std::uint32_t id = unused ? action : copy_of( action );
		put_in( id, place );

		return id;
	}

	// -- changing and removing one job --

	const key_job_t* KeyEditor::job_of( std::int32_t code, std::size_t job ) const noexcept {
		const bound_key_t* const key = m_map.key( code );
		return key && job < key->m_jobs.size( ) ? &key->m_jobs[ job ] : nullptr;
	}

	bool KeyEditor::change( std::int32_t code, std::size_t job, const std::string& command, map_place_t tab ) {
		const key_job_t* const found = job_of( code, job );
		if( !found || command.empty( ) )
			return false;

		// the new one works where the old one did, or in the tab's part of that.
		const key_job_t         old   = *found;
		const settings::place_t place = place_under( old.m_place, tab );
		const std::string       text  = key_name( code ) + " does " + m_map.name_of( command ).m_label + where( place );
		const auto              before = m_model.before_edit( );

		// a job for a place goes on beside what else the key does there, if it did.
		bool done = take_there( code, old, tab );
		done      = done && add_job( code, command, place, old.m_runs_too );

		return finish( before, text, done );
	}

	bool KeyEditor::remove( std::int32_t code, std::size_t job, map_place_t tab ) {
		const key_job_t* const found = job_of( code, job );
		if( !found )
			return false;

		const key_job_t   old    = *found;
		const std::string text   = m_map.name_of( old ).m_label + " taken off " + key_name( code );
		const auto        before = m_model.before_edit( );
		const bool        done   = take_there( code, old, tab );

		return finish( before, text, done );
	}

	bool KeyEditor::take_job( std::int32_t code, const key_job_t& job ) {
		if( job.m_source == key_source_t::remap )
			return actions( ).remove_step( job.m_action, job.m_step );

		const bool done = take_key( code, job );
		if( job.m_own_key )
			drop_unused( job.m_action );

		return done;
	}

	// the key without the job, off the game's bind or off the action.
	bool KeyEditor::take_key( std::int32_t code, const key_job_t& job ) {
		if( !job.m_own_key )
			return m_model.take_off( code, job.m_command.c_str( ) );

		return actions( ).remove_key( job.m_action, code );
	}

	// takes a job off its key under a tab. what it does in its other places stays on the key.
	bool KeyEditor::take_there( std::int32_t code, const key_job_t& job, map_place_t tab ) {
		const bool              placed = job.m_source == key_source_t::action;
		const settings::place_t left   = placed ? place_without( job.m_place, tab ) : settings::place_t{ };
		if( left.empty( ) )
			return take_job( code, job );

		// the action itself goes on in the places left when this is its only key, else a copy does.
		const std::string name = settings::engine_key_name( code );
		const bool        only = m_model.keys_of( job.m_command.c_str( ) ) == name;

		const std::uint32_t action = only ? job.m_action : copy_of( job.m_action );
		if( action == 0 || !take_key( code, job ) )
			return false;

		put_in( action, left );
		actions( ).set_runs_too( action, job.m_runs_too );

		return actions( ).add_key( action, code );
	}

	// an action made here for one job goes with its last key; the player's own stay.
	void KeyEditor::drop_unused( std::uint32_t action ) {
		const custom_actions::action_t* const found = actions( ).find( action );
		if( !found || own( *found ) )
			return;

		const std::string bind = custom_actions::action_bind( action );
		if( m_model.keys_of( bind.c_str( ) ).empty( ) )
			actions( ).erase( action );
	}

	// -- clearing a key --

	bool KeyEditor::clear( std::int32_t code, map_place_t place ) {
		const bound_key_t* const found = m_map.key( code );
		if( !found )
			return false;

		const bound_key_t key    = *found;
		const std::string text   = "Cleared " + key_name( code ) + where( place_of( place ) );
		const auto        before = m_model.before_edit( );
		bool              done   = true;

		if( place != map_place_t::everywhere ) {
			const bool only_there = m_map.face( code, place ).m_lit;
			done = only_there ? take_place_jobs( code, place ) : add_job( code, "", place_of( place ), false );
		}
		else {
			done = m_model.bind( code, "" );

			// a step taken away moves the ones after it, so the last goes first.
			for( auto job = key.m_jobs.rbegin( ); job != key.m_jobs.rend( ); ++job ) {
				if( job->m_own_key || job->m_source == key_source_t::remap )
					done = take_job( code, *job ) && done;
			}
		}

		return finish( before, text, done );
	}

	bool KeyEditor::take_place_jobs( std::int32_t code, map_place_t place ) {
		const bound_key_t* const found = m_map.key( code );
		if( !found )
			return true;

		const bound_key_t key  = *found;
		bool              done = true;

		for( const key_job_t& job : key.m_jobs ) {
			if( job.m_source == key_source_t::action && !job.m_place.empty( ) && place_in( job.m_place, place ) )
				done = take_there( code, job, place ) && done;
		}

		return done;
	}

	// -- swapping two keys --

	bool KeyEditor::swap( std::int32_t from, std::int32_t to, map_place_t place ) {
		if( from == to || !custom_actions::ownable( from ) || !custom_actions::ownable( to ) )
			return false;

		const bool        moves = !m_map.key( to );
		const std::string text  = ( moves ? key_name( from ) + " moved to " + key_name( to )
		                                  : "Swapped " + key_name( from ) + " and " + key_name( to ) ) +
		                         where( place_of( place ) );
		const auto before = m_model.before_edit( );
		const bool done   = place == map_place_t::everywhere ? swap_everything( from, to )
		                                                     : swap_there( from, to, place );

		return finish( before, text, done );
	}

	bool KeyEditor::swap_everything( std::int32_t from, std::int32_t to ) {
		// the binds.
		const std::string from_bind = m_model.command_on( from );
		const std::string to_bind   = m_model.command_on( to );

		bool done = m_model.bind( from, to_bind.c_str( ) );
		done      = m_model.bind( to, from_bind.c_str( ) ) && done;

		if( !m_model.custom_actions( ) )
			return done;

		// the actions' own keys and their "Key does..." steps.
		const std::string                             from_name = settings::engine_key_name( from );
		const std::string                             to_name   = settings::engine_key_name( to );
		const std::vector< custom_actions::action_t > old       = actions( ).actions( );

		for( std::size_t index = 0; index < old.size( ); ++index ) {
			custom_actions::action_t action = old[ index ];

			for( std::int32_t& code : action.m_keys ) {
				if( code == from || code == to )
					code = code == from ? to : from;
			}

			for( custom_actions::step_t& step : action.m_steps ) {
				const bool remap = step.m_kind == custom_actions::step_kind_t::key_remap;
				if( remap && ( step.m_row == from_name || step.m_row == to_name ) )
					step.m_row = step.m_row == from_name ? to_name : from_name;
			}

			if( !( action == old[ index ] ) )
				done = actions( ).put( index, action ) && done;
		}

		return done;
	}

	bool KeyEditor::swap_there( std::int32_t from, std::int32_t to, map_place_t place ) {
		if( !m_model.custom_actions( ) )
			return false;

		jobs_there_t from_jobs = jobs_there( from, place );
		jobs_there_t to_jobs   = jobs_there( to, place );

		// each loses what it has only there, and gets the other's.
		if( !lift( from, from_jobs, place ) || !lift( to, to_jobs, place ) )
			return false;

		m_model.relist( );

		const bool given = give_there( to, from_jobs, place );

		return give_there( from, to_jobs, place ) && given;
	}

	KeyEditor::jobs_there_t KeyEditor::jobs_there( std::int32_t code, map_place_t place ) const {
		jobs_there_t             jobs;
		const bound_key_t* const key = m_map.key( code );
		if( !key )
			return jobs;

		for( const key_job_t& job : key->m_jobs ) {
			if( job.m_own_key && !job.m_place.empty( ) && place_in( job.m_place, place ) )
				jobs.m_own.push_back( job );
		}

		for( const std::size_t index : m_map.running( *key, place ) ) {
			const key_job_t& job = key->m_jobs[ index ];
			if( !job.m_own_key )
				jobs.m_normal.push_back( job.m_command );
		}

		return jobs;
	}

	// takes the actions of a place off their key, to go on another. one that works in other places too stays there, and
	// a copy of it for this one goes.
	bool KeyEditor::lift( std::int32_t code, jobs_there_t& jobs, map_place_t place ) {
		for( key_job_t& job : jobs.m_own ) {
			if( place_without( job.m_place, place ).empty( ) ) {
				actions( ).remove_key( job.m_action, code );
				continue;
			}

			const std::uint32_t copy = copy_of( job.m_action );
			if( copy == 0 )
				return false;

			put_in( copy, place_under( job.m_place, place ) );
			actions( ).set_runs_too( copy, job.m_runs_too );

			if( !take_there( code, job, place ) )
				return false;

			job.m_action = copy;
		}

		return true;
	}

	bool KeyEditor::give_there( std::int32_t code, const jobs_there_t& jobs, map_place_t place ) {
		const std::vector< std::string > normal = settings::bind_parts( m_model.command_on( code ) );
		bool                             done   = true;

		// an action that does what the key does anyway has no use.
		for( const key_job_t& job : jobs.m_own ) {
			const custom_actions::action_t* const found  = actions( ).find( job.m_action );
			const std::string* const              single = found ? single_command( *found ) : nullptr;

			if( single && normal.size( ) == 1 && normal[ 0 ] == *single )
				drop_unused( job.m_action );
			else
				done = actions( ).add_key( job.m_action, code ) && done;
		}

		if( jobs.m_normal == normal )
			return done;

		// the first of the bind's commands takes the key there, the others run with it.
		for( std::size_t index = 0; index < jobs.m_normal.size( ); ++index )
			done = add_job( code, jobs.m_normal[ index ], place_of( place ), index > 0 ) && done;

		// a key that did nothing there leaves this one with nothing.
		if( jobs.m_own.empty( ) && jobs.m_normal.empty( ) )
			done = add_job( code, "", place_of( place ), false ) && done;

		return done;
	}

	// -- how and where a job works --

	// the action behind a job. one of the game's binds gets an action in its place on the key.
	std::uint32_t KeyEditor::action_of( std::int32_t code, const key_job_t& job ) {
		if( job.m_source == key_source_t::remap || !m_model.custom_actions( ) )
			return 0;
		if( job.m_source == key_source_t::action )
			return job.m_action;

		const std::string   command = job.m_command;
		const std::uint32_t action  = make_action( command );
		const std::string   bind    = custom_actions::action_bind( action );

		const bool moved = action != 0 && m_model.take_off( code, command.c_str( ) ) &&
		                   m_model.also_bind( code, bind.c_str( ) );

		return moved ? action : 0;
	}

	bool KeyEditor::set_mode( std::int32_t code, std::size_t job, custom_actions::mode_t mode ) {
		const key_job_t* const found = job_of( code, job );
		if( !found )
			return false;

		const std::string   name   = m_map.name_of( *found ).m_label;
		const auto          before = m_model.before_edit( );
		const std::uint32_t action = action_of( code, *found );
		const bool          done   = action != 0 && set_action_mode( action, mode );

		return finish( before, "Changed how " + name + " works", done );
	}

	bool KeyEditor::set_action_mode( std::uint32_t action, custom_actions::mode_t mode ) {
		const custom_actions::action_t* const edited = actions( ).find( action );
		if( !edited )
			return false;

		const custom_actions::action_t& found = *edited;

		const bool command = found.m_steps.size( ) == 1 &&
		                     found.m_steps[ 0 ].m_kind == custom_actions::step_kind_t::game_action;
		if( !command )
			return actions( ).set_mode( action, mode );

		// one made here for a command is no longer just that as a toggle.
		const std::string name   = m_map.name_of( found.m_steps[ 0 ].m_row ).m_label;
		const std::string toggle = name + " toggle";

		if( mode == custom_actions::mode_t::toggle && single_command( found ) )
			actions( ).rename( action, actions( ).free_name( toggle.c_str( ) ).c_str( ) );

		// and is again while held: a command lasts as long as its key is down by itself.
		if( mode == custom_actions::mode_t::hold && found.m_name.compare( 0, toggle.size( ), toggle ) == 0 ) {
			actions( ).rename( action, actions( ).free_name( name.c_str( ) ).c_str( ) );
			mode = custom_actions::mode_t::press;
		}

		return actions( ).set_mode( action, mode );
	}

	bool KeyEditor::set_place( std::int32_t code, std::size_t job, const settings::place_t& place ) {
		const key_job_t* const found = job_of( code, job );
		if( !found )
			return false;

		const std::string   text   = "Changed where " + m_map.name_of( *found ).m_label + " works";
		const auto          before = m_model.before_edit( );
		const std::uint32_t action = action_of( code, *found );
		const bool          done   = action != 0 && move_action( action, place );

		return finish( before, text, done );
	}

	bool KeyEditor::set_condition( std::uint32_t action, settings::condition_t condition ) {
		const custom_actions::action_t* const found = m_model.custom_actions( ) ? actions( ).find( action ) : nullptr;
		if( !found )
			return false;

		settings::place_t place = found->m_place;
		place.m_where           = condition;

		const std::string text   = "Changed where " + found->m_name + " works";
		const auto        before = m_model.before_edit( );
		const bool        done   = move_action( action, place );

		return finish( before, text, done );
	}

	bool KeyEditor::move_action( std::uint32_t action, const settings::place_t& place ) {
		put_in( action, place );

		return settle( action );
	}

	bool KeyEditor::set_runs_too( std::int32_t code, std::size_t job, bool runs_too ) {
		const key_job_t* const found = job_of( code, job );
		if( !found || found->m_source != key_source_t::action || found->m_place.empty( ) )
			return false;

		const std::uint32_t action = found->m_action;
		const std::string   text   = m_map.name_of( *found ).m_label +
		                         ( runs_too ? " runs beside the usual job" : " takes the usual job's place" );
		const auto before = m_model.before_edit( );

		// keys on the game's binds always run with the rest of the bind.
		bool done = settle( action );
		done      = actions( ).set_runs_too( action, runs_too ) && done;

		return finish( before, text, done );
	}

	// -- the actions themselves --

	std::uint32_t KeyEditor::new_action( ) {
		if( !m_model.custom_actions( ) )
			return 0;

		const auto          before = m_model.before_edit( );
		const std::string   name   = actions( ).free_name( "New action" );
		const std::uint32_t action = actions( ).add( name.c_str( ) );

		finish( before, "Added " + name, action != 0 );

		return action;
	}

	// moves an action's keys where its place says: into the action, or to the game's binds.
	bool KeyEditor::settle( std::uint32_t action ) {
		const custom_actions::action_t* const found = m_model.custom_actions( ) ? actions( ).find( action ) : nullptr;
		if( !found )
			return false;

		const custom_actions::action_t now  = *found;
		const std::string              bind = custom_actions::action_bind( action );
		bool                           done = true;

		// a place's action has its keys itself.
		if( !now.m_place.empty( ) ) {
			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				if( !settings::bind_has( m_model.command_on( code ), bind.c_str( ) ) )
					continue;

				done = actions( ).add_key( action, code ) && done;
				done = m_model.take_off( code, bind.c_str( ) ) && done;
			}

			return done;
		}

		// everywhere is the game's bind: of the command itself for an action made for one.
		const std::string* const single  = single_command( now );
		const std::string        command = single && !own( now ) ? *single : bind;

		for( const std::int32_t code : now.m_keys ) {
			// one that held the key back has nothing to do everywhere.
			if( !does_nothing( now ) )
				done = m_model.also_bind( code, command.c_str( ) ) && done;

			done = actions( ).remove_key( action, code ) && done;
		}

		if( !now.m_keys.empty( ) )
			drop_unused( action );

		return done;
	}
}
