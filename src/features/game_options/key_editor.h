#pragma once

#include "game_options_model.h"
#include "key_map.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the key map's edits. a job for everywhere is the game's own bind; a job for a place is a custom action with that
// place and the key (custom_actions/place_keys.h). each edit is one step for the model's Undo.
namespace p2sr::game_options {
	class KeyEditor {
	public:
		explicit KeyEditor( GameOptionsModel& model ) noexcept : m_model( model ), m_map( model ) {
		}

		// gives a key something to do in a place, a row's command or a custom action's bind: instead of what it does
		// there, or beside it.
		bool give( std::int32_t code, const std::string& command, map_place_t place, bool beside );

		// one of its jobs goes, by the job's place in the key's entry. under a tab only that place's part of it does.
		bool remove( std::int32_t code, std::size_t job, map_place_t tab );

		// everywhere: the key does nothing any more. in a place: what it does only there goes, and a key that has
		// nothing of its own there does nothing there.
		bool clear( std::int32_t code, map_place_t place );

		// two keys change jobs: all of them, or in a place what each does there.
		bool swap( std::int32_t from, std::int32_t to, map_place_t place );

		// how one of its jobs works, and where, by the job's place in the key's entry. a command of the game's gets a
		// custom action for it; one that works everywhere again goes back to the game's binds.
		bool set_mode( std::int32_t code, std::size_t job, custom_actions::mode_t mode );
		bool set_place( std::int32_t code, std::size_t job, const settings::place_t& place );

		// whether the key's normal jobs run in the job's place too.
		bool set_runs_too( std::int32_t code, std::size_t job, bool runs_too );

		// the player's own actions: "Only in", and a new one (0 when the list is full).
		bool          set_condition( std::uint32_t action, settings::condition_t condition );
		std::uint32_t new_action( );

	private:
		custom_actions::CustomActions& actions( ) const noexcept {
			return *m_model.custom_actions( );
		}

		// " instead of Jump", or empty for a key that did nothing there.
		std::string instead_of( std::int32_t code, map_place_t place ) const;

		bool finish( const GameOptionsModel::before_t& before, const std::string& text, bool done );

		// the edits' parts, without Undo.
		bool          add_job( std::int32_t code, const std::string& command, const settings::place_t& place, bool runs_too );
		bool          add_everywhere( std::int32_t code, const std::string& command );
		std::uint32_t make_action( const std::string& command );
		std::uint32_t copy_of( std::uint32_t action );
		std::uint32_t action_for( const std::string& command, const settings::place_t& place );
		std::uint32_t action_there( std::uint32_t action, const settings::place_t& place );
		void          put_in( std::uint32_t action, const settings::place_t& place );
		bool          take_key( std::int32_t code, const key_job_t& job );
		bool          take_job( std::int32_t code, const key_job_t& job );
		bool          take_there( std::int32_t code, const key_job_t& job, map_place_t tab );
		bool          take_place_jobs( std::int32_t code, map_place_t place );
		void          drop_unused( std::uint32_t action );

		bool             own( const custom_actions::action_t& action ) const;
		const key_job_t* job_of( std::int32_t code, std::size_t job ) const noexcept;
		std::uint32_t    action_of( std::int32_t code, const key_job_t& job );
		bool             set_action_mode( std::uint32_t action, custom_actions::mode_t mode );
		bool             move_action( std::uint32_t action, const settings::place_t& place );
		bool             settle( std::uint32_t action );

		// swap's: everything the keys have, or what they do in a place.
		bool swap_everything( std::int32_t from, std::int32_t to );
		bool swap_there( std::int32_t from, std::int32_t to, map_place_t place );

		// what a key does in a place, taken off it to be given to another.
		struct jobs_there_t {
			std::vector< key_job_t >   m_own;     // the actions it has for places
			std::vector< std::string > m_normal;  // the bind's commands, when they run there
		};

		jobs_there_t jobs_there( std::int32_t code, map_place_t place ) const;
		bool         lift( std::int32_t code, jobs_there_t& jobs, map_place_t place );
		bool         give_there( std::int32_t code, const jobs_there_t& jobs, map_place_t place );

		GameOptionsModel& m_model;
		KeyMap            m_map;
	};
}
