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
		explicit KeyEditor( GameOptionsModel& model ) noexcept
		    : m_model( model )
		    , m_map( model ) {
		}

		// gives a key something to do in a place, a row's command or a custom action's bind: instead of what it does
		// there, or beside it.
		bool give( std::int32_t code, const std::string& command, map_place_t place, bool beside );

		// another thing instead of one of its jobs, by the job's place in the key's entry.
		bool change( std::int32_t code, std::size_t job, const std::string& command, map_place_t place );
		bool remove( std::int32_t code, std::size_t job );

		// everywhere: the key does nothing any more. in a place: what it does only there goes, and a key that has
		// nothing of its own there does nothing there.
		bool clear( std::int32_t code, map_place_t place );

		// two keys change jobs: all of them, or in a place what each does there.
		bool swap( std::int32_t from, std::int32_t to, map_place_t place );

		// how a job's custom action works, and where. an action without a place left works everywhere: its keys go to
		// the game's binds.
		bool set_mode( std::uint32_t action, custom_actions::mode_t mode );
		bool set_place( std::uint32_t action, const settings::place_t& place );

		// whether the normal jobs of its keys run in its place too.
		bool set_runs_too( std::uint32_t action, bool runs_too );

		// moves an action's keys where its place says: into the action, or to the game's binds. false for none.
		bool settle( std::uint32_t action );

	private:
		custom_actions::CustomActions& actions( ) const noexcept {
			return *m_model.custom_actions( );
		}

		bool finish( const GameOptionsModel::before_t& before, const std::string& text, bool done );

		// the edits' parts, without Undo.
		bool          add_job( std::int32_t code, const std::string& command, map_place_t place, bool runs_too );
		bool          add_everywhere( std::int32_t code, const std::string& command );
		std::uint32_t action_for( const std::string& command, map_place_t place );
		std::uint32_t action_there( std::uint32_t action, map_place_t place );
		bool          take_job( std::int32_t code, const key_job_t& job );
		bool          take_place_jobs( std::int32_t code, map_place_t place );
		void          drop_unused( std::uint32_t action );

		// swap's: everything the keys have, or what they do in a place.
		bool swap_everything( std::int32_t from, std::int32_t to );
		bool swap_there( std::int32_t from, std::int32_t to, map_place_t place );

		// what a key does in a place, taken off it to be given to another.
		struct jobs_there_t {
			std::vector< std::uint32_t > m_own;     // the actions it has only there
			std::vector< std::string >   m_normal;  // the bind's commands, when they run there
		};

		jobs_there_t jobs_there( std::int32_t code, map_place_t place ) const;
		bool         give_there( std::int32_t code, const jobs_there_t& jobs, map_place_t place );

		std::string where( map_place_t place ) const;  // " in challenge mode"; empty for everywhere

		GameOptionsModel& m_model;
		KeyMap            m_map;
	};
}
