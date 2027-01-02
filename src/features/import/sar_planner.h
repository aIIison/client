#pragma once

#include "cfg_text.h"
#include "console/console.h"
#include "custom_actions/step_rows.h"
#include "game_options/cvar_rows.h"
#include "game_options/remembered_cvar.h"
#include "practice/practice.h"
#include "sar_condition.h"
#include "sar_plan.h"
#include "sar_tables.h"
#include "settings/setting_binds.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

// the planner behind make_plan, shared by the sar_plan*.cpp files.
namespace p2sr::sar_import {
	using custom_actions::step_kind_t;
	using custom_actions::step_row_t;
	using custom_actions::step_t;
	using custom_actions::value_kind_t;

	// the client rows' names the import sets.
	inline constexpr const char* fullbright_row{ game_options::CvarRows::fullbright_setting };
	inline constexpr const char* brightness_row{ game_options::CvarRows::brightness_setting };
	inline constexpr const char* slow_walk_row{ game_options::CvarRows::slow_walk_setting };
	inline constexpr const char* slow_speed_row{ game_options::CvarRows::slow_speed_setting };
	inline constexpr const char* funnel_row{ "feature_funnel_into_portals" };
	inline constexpr const char* dialogue_row{ "feature_dialogue_mute" };
	inline constexpr const char* split_screen_row{ "feature_ss_fullscreen_active" };
	inline constexpr const char* notify_row{ console::Console::notify_lines_setting };
	inline constexpr const char* timescale_row{ practice::timescale_setting };

	// a row a step sets, and whether it only goes with the bind's (the
	// brightness that goes with Fullbright) as a plain setting.
	struct mapped_t {
		step_t m_step;
		bool   m_side{ };
	};

	// what one press of a bind does in the client's terms.
	struct outcome_t {
		std::vector< mapped_t >    m_steps;
		std::vector< std::string > m_presses;    // game actions held: "+jump"
		std::vector< std::string > m_releases;   // and let go of: "-jump"
		std::vector< std::string > m_commands;   // other commands, with their words
		bool                       m_client{ };  // one of them is the client's, in place of the game's or SAR's
		std::string                m_unmapped;   // why a part can't come over; empty when all can
	};

	// what one part of a key's bind becomes.
	struct part_t {
		enum class kind_t : std::uint8_t {
			keep,     // stays as it is
			replace,  // m_text instead
			action,   // m_action's bind instead
			skip,     // stays, and m_why is listed
		};

		kind_t                          m_kind{ kind_t::keep };
		std::string                     m_text;
		action_plan_t                   m_action;
		std::string                     m_what;
		std::string                     m_why;
		std::vector< setting_change_t > m_side;  // plain settings that go with it
	};

	// a key and its bind at the game's next start.
	struct bound_key_t {
		std::int32_t m_code;
		std::string  m_bind;
		std::string  m_file;  // the file that binds it; empty for the game's own bind
		std::size_t  m_line;
	};

	class Planner {
	public:
		Planner( const script_t& script, const reader_t& reader, Client& client );

		plan_t make( bool all_aliases );

	private:
		struct branch_t {
			condition_node_t m_condition;
			std::string      m_command;
		};

		// the values by place the loads ask for, and the rows one of them switches on only there.
		struct loads_t {
			std::vector< place_change_t > m_places;
			std::vector< std::string >    m_switched_on;
		};

		// -- the plan, its rows' changes and the keys' binds (sar_plan.cpp).

		const step_row_t* row( step_kind_t kind, const std::string& name ) const;

		// a Settings row or else a game option by that name.
		const step_row_t* any_row( const std::string& name ) const;
		std::string       row_label( const std::string& name ) const;
		std::string       current( const std::string& name ) const;
		std::string       cvar_now( const std::string& name ) const;
		std::string       svar( const char* name ) const;

		// an svar the player set themselves, not srconfigs' default; empty for none.
		std::string player_svar( const char* name ) const;

		// a row to a value as a plain change, when the row is there.
		bool make_change( const step_t& step, const std::string& from, setting_change_t& change ) const;

		// keeps the latest change of each row, unless it changes nothing.
		void        add_change( const setting_change_t& change );
		static bool same_value( const std::string& left, const std::string& right );
		void        skip( const std::string& what, const std::string& reason, const std::string& from );

		// every key's bind at the game's next start: the files' binds over
		// the game's.
		void read_binds( );

		// the keys whose bind holds a word (+scrollup) as one of its commands.
		std::vector< std::int32_t > keys_with( const char* word ) const;
		static std::string          key_line( std::int32_t code, const std::vector< std::string >& words );

		// one command of a key's bind and what takes its place; whats gets what the key now does.
		void add_part( const bound_key_t& key, const cfg_command_t& command, const part_t& part, bind_change_t& change,
		               std::vector< std::string >& whats, bool& any_skipped );
		void plan_binds( );

		// the player's svars and cvars, for reading a condition.
		condition_world_t world( ) const;
		void              plan_triggers( );
		void              plan_skipped( );

		// -- cvars and svars as the client's rows (sar_plan_cvars.cpp).

		// a SAR cvar through the table; false with why.
		bool map_sar_cvar( const sar_cvar_t* known, const std::string& value, std::vector< mapped_t >& out,
		                   std::string& why ) const;

		// the client steps for a cvar set to a value; false with why.
		bool map_cvar( const std::string& name, const std::string& value, std::vector< mapped_t >& out,
		               std::string& why ) const;

		// "cl_forwardspeed 90 42": a cvar with more words after its value
		// (a sar_alias passes a key's code on), which the game sets to
		// the first. false when the name is no row's cvar.
		bool        cvar_with_more( const effect_t& effect, outcome_t& out ) const;
		static void merge_steps( const std::vector< mapped_t >& steps, outcome_t& out );

		// the client's command for an effect, added once; false when there is none.
		static bool add_client_command( const std::string& command, outcome_t& out );

		// a key bound to another command, as a step of the client's.
		static void add_rebind( const effect_t& effect, outcome_t& out );

		// a press's effects as the client's steps; the same row set twice
		// (mat_ambient_light_r, _g and _b) counts once.
		outcome_t outcome_of( const std::vector< effect_t >& effects ) const;
		void      plan_cvars( );

		// a cvar without a row: the review says why. srconfigs' own are only counted.
		void skip_line( const cvar_line_t& line, const std::string& why );

		// srconfigs' svars that set a client row.
		void plan_svars( );

		// the viewsnaps: the player's own values for srconfigs' svars.
		void plan_viewsnaps( );

		// a route choice svar's value: the route row offering "<svar>=<value>".
		void plan_route_pick( const char* svar, const std::string& given );

		// -- sar_on_load rules as values by place (sar_plan_loads.cpp).

		void plan_loads( );

		// cond C x: x where C; conds C1 x1 C2 x2 e: x1 where C1, x2 where
		// not C1 and C2, e where neither; a plain command at every load.
		static bool load_branches( const std::vector< std::string >& words, std::vector< branch_t >& branches );
		void        load_branch( const branch_t& branch, const std::string& from, loads_t& loads );

		// a place goes on the row's values by place: a Settings row's switch or number, or a game option the
		// client keeps in a setting of its own (the FPS cap, the fields of view), for maps, where the player
		// plays or a fullgame category (amc, ac and solocoop are coop's full game).
		void add_place( const std::string& command, const scope_t& scope, const step_t& step,
		                const setting_change_t& change, loads_t& loads );

		// -- one command of a bind, srconfigs' words included (sar_plan_words.cpp).

		static part_t skipped( const std::string& why );
		static part_t replaced( const std::string& text, const std::string& what );

		// a command Keys & mouse has a row for, worded as there.
		part_t      key_part( const char* command ) const;
		part_t      action_part( const std::string& name, custom_actions::mode_t mode, std::vector< step_t > steps,
		                         const std::string& from ) const;
		std::string action_summary( const custom_actions::action_t& action ) const;

		// a command as Keys & mouse names it ("Jump" for +jump); itself without a row there.
		std::string action_label( const std::string& command ) const;

		// a setting bind, worded as the Keys & mouse page does.
		std::string bind_what( settings::bind_kind_t kind, const std::string& setting ) const;
		part_t      setting_part( settings::bind_kind_t kind, const std::string& setting ) const;

		// a number toggling or held between its value now and another.
		part_t values_part( settings::bind_kind_t kind, const std::string& name, const std::string& now,
		                    const std::string& other ) const;
		part_t cond_part( const std::vector< std::string >& words, std::int32_t code, settings::condition_t place,
		                  std::size_t depth );

		// the bind's place, the srconfigs words and SAR's own words, then
		// what an alias or function does when pressed.
		part_t convert( const std::vector< std::string >& words, std::int32_t code, settings::condition_t place,
		                std::size_t depth );

		// a part with a place: a custom action that holds it.
		part_t placed( part_t part, settings::condition_t place ) const;

		// what a key would be bound to, as the custom action that does the same; keep when none can.
		part_t as_action( const part_t& part ) const;

		// the custom action that does what a setting bind of this kind does.
		part_t bound_action( settings::bind_kind_t kind, const std::string& setting ) const;
		part_t srconfigs_part( const srconfigs_alias_t& alias, const std::vector< std::string >& words ) const;

		part_t scroll_part( const srconfigs_alias_t& alias ) const;
		part_t sensitivity_part( const srconfigs_alias_t& alias, const std::string& argument ) const;

		// use-swap and supershoot: what the scroll keys do while held or switched on.
		part_t remap_part( const srconfigs_alias_t& alias ) const;

		// cm_only and its kind: the command they wrap, in that place.
		part_t only_part( const srconfigs_alias_t& alias, const std::vector< std::string >& words, std::int32_t code,
		                  settings::condition_t place, std::size_t depth );

		// Slow walk is a key held on Keys & mouse, never a switch: a
		// SAR switch for it comes over as that key, and the review says so.
		part_t slow_walk_part( bool switched ) const;
		part_t needs( const char* setting, part_t part ) const;

		// a plain setting that goes with a bind (Fullbright's brightness).
		void side( part_t& part, const char* setting, const std::string& value, const char* from ) const;

		// -- the player's own aliases and functions (sar_plan_aliases.cpp).

		part_t definition_part( const std::vector< std::string >& words, std::int32_t code );

		// the game's toggle command: the row's own toggle or values, when the client has one for the cvar.
		part_t toggle_command_part( const std::vector< std::string >& words ) const;

		// a cvar switched between two values that a key of the client's switches; keep when there is none.
		part_t switch_part( const std::vector< effect_t >& first, const std::vector< effect_t >& second ) const;
		part_t timescale_part( double one, double other ) const;

		part_t held_part( const std::vector< std::string >& words, std::int32_t code, const std::string& from );

		// an alias that only runs commands: the commands themselves.
		part_t commands_part( const outcome_t& outcome ) const;

		// every step of an outcome, then the game action it presses.
		static std::vector< step_t > action_steps( const outcome_t& outcome );

		part_t press_part( const std::string& name, const outcome_t& outcome, bool sar, const std::string& from ) const;
		part_t toggle_part( const std::string& name, const outcome_t& on, const outcome_t& off, bool sar,
		                    const std::string& from ) const;
		part_t hold_part( const std::string& name, const outcome_t& down, const outcome_t& up, bool sar,
		                  const std::string& from ) const;
		void   add_sides( part_t& part, const outcome_t& outcome ) const;

		static bool remaps( const outcome_t& outcome );

		// the key's bind at the game's start, as the files leave it.
		std::string start_bind( const std::string& key ) const;

		// a client action puts a remapped key's own bind back when let go or
		// switched off, so SAR's alias must do the same to come over.
		bool remaps_undone( const outcome_t& on, const outcome_t& off, std::string& why ) const;

		// one row toggled (or held) between a value and the one it goes back to.
		part_t one_row( const step_t& step, const std::string& back, bool hold ) const;

		// the aliases and functions no key runs, each a custom action without a key.
		void plan_unbound( );
		bool plan_alias( const std::string& name, const definition_t& definition );

		// adds the aliases and functions a line of commands runs, and what they run in turn.
		void add_run( const std::string& commands, std::set< std::string >& run ) const;

		// -- what each file's lines come to --

		line_counts_t& counts( const std::string& from );
		void           count_lines( );

		const script_t&            m_script;
		reader_t                   m_reader;
		Client&                    m_client;
		std::vector< step_row_t >  m_rows;  // every row a step can set, with its value now
		plan_t                     m_plan;
		std::vector< bound_key_t > m_keys;
		std::size_t                m_srconfigs_skipped{ };
		std::set< std::string >    m_same;  // the lines and rows counted as the same already
	};
}
