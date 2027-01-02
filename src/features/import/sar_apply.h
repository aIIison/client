#pragma once

#include "sar_plan.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace p2sr {
	class Client;
}

// applying a SAR setup import and taking it back. before Apply changes anything it keeps what each bind, row,
// value by place and trigger file was in <user data>/sar_import/undo.json; a second import keeps the oldest
// values, so one Undo goes back to before the first. runs on a button, never per frame.
namespace p2sr::sar_import {
	// what Apply did.
	struct applied_t {
		std::size_t                m_binds{ };
		std::size_t                m_settings{ };
		std::size_t                m_actions{ };
		std::size_t                m_triggers{ };  // trigger files written
		std::size_t                m_places{ };    // values by place added
		std::vector< std::string > m_failed;       // what was refused, one line each
	};

	// a key the import bound that a cfg binds again (autoexec's files at
	// every start, a file the player runs by hand): while the key still
	// holds the file's bind, the client binds it back to the import's.
	struct kept_bind_t {
		std::int32_t m_code{ };
		std::string  m_file_bind;  // what the file binds the key to
		std::string  m_bind;       // what the import bound it to
	};

	// what the snapshot says about the last import, read once at start and
	// after Apply or Undo; never per frame.
	struct import_state_t {
		bool                       m_undo{ };  // an import can be undone
		std::int64_t               m_time{ };  // when it was applied, unix time; 0 when unknown
		std::vector< kept_bind_t > m_keep;
	};

	import_state_t import_state( const std::string& user_data );

	// binds each kept key back to the import's bind while it holds its file's; the number bound. A key the player has
	// since bound to something else is left alone. After the game ran its start configs, and at each map load for
	// files run by hand.
	std::size_t keep_binds( const std::vector< kept_bind_t >& keep, Client& client );

	// the lines of a plan the player can leave out in the review, each named so the choice holds when the plan is made
	// again for other files: a key by its code, an action and a trigger set by their names, a setting and a value by
	// place by their row (and place) and where the setup says them.
	std::string line_id( const bind_change_t& change );
	std::string line_id( const setting_change_t& change );
	std::string line_id( const action_plan_t& action );
	std::string line_id( const triggers::trigger_set_t& set );
	std::string line_id( const place_change_t& change );

	// the plan without the lines left out (line_id). A key whose custom
	// action is left out goes with it; the other keys find their actions in
	// the new order.
	plan_t chosen_plan( const plan_t& plan, const std::set< std::string >& left_out );

	std::string undo_path( const std::string& user_data );

	// whether an import can be undone: its snapshot is there.
	bool can_undo( const std::string& user_data );

	// false with why when the snapshot couldn't be written; then nothing
	// changed. Parts the client refuses are listed in m_failed and the rest
	// still goes in.
	bool apply_plan( const plan_t& plan, Client& client, applied_t& result, std::string& error );

	// puts back everything the snapshot holds, then removes it; false with
	// why when there is none or it can't be read.
	bool undo_import( Client& client, std::string& error );
}
