#pragma once

#include "fullgame/fullgame.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the Vault and Container Ride saves a single player run may start from
// (#393, #398): finding them in the client's folder and in the game's own
// save folder, checking that a file is a save of sp_a1_intro1, copying the
// player's own into the client's folder, and where in a new game the client
// makes one. The client never ships or downloads the community's files.
// Nothing here touches the game; the functions read and write files, so they
// run when the Fullgame screen opens or on its worker, never per frame.
namespace p2sr::fullgame {
	// the map every run save is made on.
	inline constexpr const char* run_save_map{ "sp_a1_intro1" };

	// the names runners keep the community's saves under in the game's save
	// folder (srconfigs: `load containerridesave`, `load vault`), in
	// start_choices' order; null for a new game.
	inline constexpr const char* game_save_names[]{ nullptr, "containerridesave", "vault" };
	static_assert( sizeof( game_save_names ) / sizeof( game_save_names[ 0 ] ) == start_choice_count, "one game save name per start choice" );

	// where in a new game of sp_a1_intro1 Make one saves, in start_choices'
	// order; the run's own start input (start_choices' m_rule) comes after
	// it, so loading the save gives the run's start with nothing skipped:
	// - Container Ride: transition_out_of_container_rl.Trigger, as the
	//   container breaks through the wall; camera_1.TeleportPlayerToProxy
	//   follows 2.7 s later (the map's own I/O).
	// - Vault: @glados.RunScriptCode(sp_a1_intro1_vault_start()), which the
	//   announcer's first relaxation vault line fires as it starts;
	//   GladosRelaxationVaultPowerUp() follows at the end of its fourth
	//   (scripts/vscripts/choreo/glados_scenetable_include.nut).
	// the new game's entry (a new game makes no save) is unused.
	inline constexpr rule_t save_points[]{
	    sp_start,
	    input_rule( run_save_map, "transition_out_of_container_rl", "Trigger" ),
	    input_rule( run_save_map, "@glados", "RunScriptCode", "sp_a1_intro1_vault_start()" ),
	};
	static_assert( sizeof( save_points ) / sizeof( save_points[ 0 ] ) == start_choice_count, "one save point per start choice" );

	// whether an entity input is the rule's (target, input and, when the
	// rule has one, parameter; ASCII case ignored, as the I/O system does).
	bool input_matches( const rule_t& rule, const char* target_name, const char* input_name, const char* parameter ) noexcept;

	// what a file is as a run save.
	enum class save_check_t : std::int32_t {
		ok,          // a Source save of sp_a1_intro1
		unreadable,  // missing, or it couldn't be read
		not_a_save,  // no Source save header
		other_map,   // a save of another map
	};

	// checks the start of a file (the first bytes are enough). A Source
	// save (docs/re/practice.md, "Save files") starts with "JSAV", the
	// version, a size, the symbol count and the symbol table's size; the
	// table's names follow, then the GameHeader block, whose mapName field
	// names the map the save was made on.
	save_check_t check_save( const void* bytes, std::size_t size ) noexcept;

	// the same for a file, reading only its start.
	save_check_t check_save_file( const std::string& path );

	// one start's save.
	struct run_save_t {
		bool         m_found;
		std::int64_t m_age_seconds;  // since it was made
	};

	// the client's run saves, in start_choices' order: a new game is always
	// there; a save once <run_saves>/<m_save>.sav passes the check. A folder
	// that is null, empty or missing has none.
	using run_saves_t = std::array< run_save_t, start_choice_count >;
	run_saves_t find_run_saves( const char* run_saves );

	// a save of the player's in the game's save folder.
	struct own_save_t {
		bool         m_found;
		std::string  m_path;  // UTF-8, '/' separators
		std::int64_t m_age_seconds;
	};

	// the player's own saves of each start in the game's save folder: the
	// newest <game_save_names>.sav (any case) one folder below it, where
	// the game keeps one folder per account. Only listed: no file is opened
	// until the player chooses one.
	using own_saves_t = std::array< own_save_t, start_choice_count >;
	own_saves_t find_own_saves( const char* saves );

	// what copying a save of the player's into the client's folder did.
	enum class import_result_t : std::int32_t {
		copied,
		unreadable,
		not_a_save,
		other_map,
		unwritable,
	};

	// copies source to <run_saves>/<name>.sav when it is a save of
	// sp_a1_intro1, keeping its time, so the screen says when it was made.
	// source is only read. For the screen's worker.
	import_result_t import_save( const std::string& source, const char* run_saves, const char* name );
}
