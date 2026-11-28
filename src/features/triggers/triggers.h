#pragma once

#include "events.h"
#include "game_state.h"
#include "timer/timer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// mtriggers: custom split triggers for single maps. A trigger set is one
// category (named splits for a map or a few alias maps) in our readable
// <map>.triggers.json format (docs/triggers.md); it imports from and exports
// to SAR's sar_speedrun_cc_* syntax so the community set converts without
// loss. The Matcher turns engine events into start, split and stop calls.
//
// Sets are loaded when a map loads, so loading may allocate; matching an
// event never does.
namespace p2sr::triggers {
	// the format version this build reads and writes.
	inline constexpr int format_version{ 1 };

	// what a rule watches. SAR's rule type names are in parentheses.
	enum class rule_kind_t : std::uint8_t {
		load,        // the level starts (load)
		entity,      // an entity receives an input (entity)
		zone,        // a player is inside a box (zone)
		portal,      // a portal is placed inside a box (portal)
		flags,       // a player touches the CM end flags (flags)
		end,         // the level ends (end)
		crouch_fly,  // a player crouch flies (fly)
		jump,        // a player jumps inside a box (jump)
		count
	};

	// what a rule does when it fires.
	enum class action_t : std::uint8_t {
		inherit,      // the set's default action
		start,        // start, unless already running
		force_start,  // start again even when running
		split,
		stop,
		pause,
		resume,
		count
	};

	// a box: center, full size on each axis, turned by angle degrees about
	// the vertical axis. a point on the edge is outside, as in SAR.
	struct zone_t {
		vector_t m_center{ };
		vector_t m_size{ };
		float    m_angle{ };
	};

	// one rule. strings are what the format holds; empty means "any".
	struct rule_t {
		std::string  m_name;
		rule_kind_t  m_kind{ rule_kind_t::load };
		action_t     m_action{ action_t::inherit };
		std::int32_t m_player{ -1 };  // 0 or 1; -1 for either player

		// entity: target name or class name (at least one), input name, and
		// an optional parameter. a trailing '*' matches any rest of the name.
		std::string m_target_name;
		std::string m_class_name;
		std::string m_input_name;
		std::string m_parameter;
		bool        m_has_parameter{ };

		// zone, portal and jump.
		zone_t       m_zone{ };
		std::int32_t m_portal{ -1 };  // portal only: 0 blue (primary), 1 orange (secondary), -1 either

		// only fires after the rule with this name fired in the same run.
		std::string m_after;

		// SAR's cycle: fire only on ticks start, start + every, ... (every = 0: off).
		std::int32_t m_cycle_start{ };
		std::int32_t m_cycle_every{ };
	};

	// when a set applies; the defaults apply always.
	struct conditions_t {
		std::int32_t               m_coop{ -1 };  // 1 only in coop, 0 only in single player, -1 both
		std::vector< std::string > m_categories;  // e.g. "cm"; empty for every category
	};

	// where a set came from: the base sets are installed by commit (install_base).
	struct source_t {
		std::string m_upstream;  // e.g. "p2sr/portal2-mtriggers"
		std::string m_commit;
		std::string m_file;  // the path inside the upstream repository
	};

	struct trigger_set_t {
		std::int32_t               m_version{ format_version };
		std::string                m_name;  // the category name, e.g. "Doors"
		std::vector< std::string > m_maps;  // every map file name the set applies to
		action_t                   m_default_action{ action_t::split };
		conditions_t               m_conditions;
		source_t                   m_source;
		std::vector< rule_t >      m_rules;
	};

	// ---- names ------------------------------------------------------------------

	// our names ("crouch_fly", "force_start") and SAR's ("fly"); null for count.
	const char* kind_name( rule_kind_t kind ) noexcept;
	const char* sar_kind_name( rule_kind_t kind ) noexcept;
	const char* action_name( action_t action ) noexcept;

	// false for an unknown name. sar accepts SAR's spelling ("fly").
	bool parse_kind( const char* name, rule_kind_t& kind, bool sar = false ) noexcept;
	bool parse_action( const char* name, action_t& action ) noexcept;

	// ---- matching helpers -------------------------------------------------------

	// whether point is inside the zone (see zone_t).
	bool in_zone( const zone_t& zone, const vector_t& point ) noexcept;

	// exact, or the pattern's text before a trailing '*' starts the name.
	bool name_matches( const std::string& pattern, const char* name ) noexcept;

	// ---- the file format --------------------------------------------------------

	// read a set from <map>.triggers.json text. false with a message for bad
	// JSON, a newer version, unknown names or a rule missing what its kind needs.
	bool read_set( const char* text, std::size_t size, trigger_set_t& set, std::string& error );

	// write a set as readable JSON (two-space indents, one rule per block).
	std::string write_set( const trigger_set_t& set );

	// check what read_set checks, for sets built in code or imported.
	bool validate( const trigger_set_t& set, std::string& error );

	// ---- SAR's syntax -----------------------------------------------------------

	// read a SAR cfg: sar_speedrun_cc_start / _rule / _finish blocks and the
	// sar_on_load category hookups. A file may hold several categories. false
	// with a message (file line included) for anything not understood.
	bool import_sar( const char* text, std::size_t size, std::vector< trigger_set_t >& sets, std::string& error );

	// write a set back in SAR's syntax, hookup included.
	std::string export_sar( const trigger_set_t& set );

	// ---- where sets live --------------------------------------------------------

	// <user data>/triggers/base/<map>.triggers.json is the shipped base set,
	// <user data>/triggers/user/<map>.triggers.json the player's own; a user
	// file replaces the base file for that map as a whole.
	std::string base_path( const char* user_data, const char* map );
	std::string user_path( const char* user_data, const char* map );

	// the set for a map: the user file when there is one, else the base file.
	// false when neither exists; false with a message when one exists but
	// can't be used (then the other is not tried, so a broken edit shows).
	bool load_for_map( const char* user_data, const char* map, trigger_set_t& set, std::string& error );

	// ---- the base set -----------------------------------------------------------

	// the community set the client ships, converted from this upstream.
	inline constexpr const char* base_upstream{ "p2sr/portal2-mtriggers" };

	// every category file in a portal2-mtriggers checkout (the mtriggers.cfg
	// files only exec the others) through import_sar, each set's source filled
	// with base_upstream, commit and the file's path in the checkout. false
	// with the file and the message for the first file that doesn't import.
	bool import_upstream( const char* checkout, const char* commit, std::vector< trigger_set_t >& sets, std::string& error );

	// what install_base did.
	struct base_install_t {
		std::size_t m_sets{ };     // shipped map files found
		std::size_t m_updated{ };  // written into user data this time
		std::size_t m_failed{ };   // shipped files that couldn't be read or written
		std::string m_commit;      // the shipped set's upstream commit
		std::string m_problem;     // the first failure; empty when every set is current
	};

	// brings <user data>/triggers/base/ up to the shipped set in the folder
	// shipped (<core folder>/triggers/base): a map file is written when it is
	// missing, can't be read, or holds another source commit than the
	// shipped one. triggers/user/ is never touched. false when anything
	// couldn't be read or written; result says what.
	bool install_base( const char* shipped, const char* user_data, base_install_t& result );

	// runs install_base once on a worker, so startup never waits on disk.
	class BaseInstaller {
	public:
		BaseInstaller( ) = default;
		~BaseInstaller( );
		BaseInstaller( const BaseInstaller& )            = delete;
		BaseInstaller& operator=( const BaseInstaller& ) = delete;

		// false when the worker couldn't start (result( ) says why) or one still runs.
		bool start( const char* shipped, const char* user_data );

		// waits for the worker; the result stays. safe to call twice.
		void stop( );

		bool done( ) const noexcept {
			return m_done.load( std::memory_order_acquire );
		}

		// valid once done( ).
		const base_install_t& result( ) const noexcept {
			return m_result;
		}

	private:
		std::thread      m_thread;
		std::atomic_bool m_done{ };
		base_install_t   m_result;
		std::string      m_shipped;
		std::string      m_user_data;
	};

	// ---- the matcher ------------------------------------------------------------

	// what the matcher calls when rules fire. any may be null.
	struct listener_t {
		void ( *m_start )( void* context, std::int32_t tick );
		void ( *m_split )( void* context, const char* name, std::int32_t tick );
		void ( *m_stop )( void* context, std::int32_t tick );
		void ( *m_pause )( void* context, std::int32_t tick );
		void ( *m_resume )( void* context, std::int32_t tick );
		void* m_context;
	};

	// a listener that sends split rules to the CM timer (#12). start, stop,
	// pause and resume stay with the game's own CM timer there; categories
	// timed entirely by triggers come with fullgame (3.7).
	listener_t timer_listener( timer::Timer& timer ) noexcept;

	class Matcher {
	public:
		// generous: the biggest community set has about 20 rules.
		static constexpr std::size_t max_rules{ 128 };

		Matcher( ) = default;
		~Matcher( );
		Matcher( const Matcher& )            = delete;
		Matcher& operator=( const Matcher& ) = delete;

		// listens to the engine's events; false when any listener couldn't be added.
		bool install( Events& events, const listener_t& listener );
		void remove( );

		// the set to match from now on (copied); false when it has more than
		// max_rules rules or fails validate. coop says whether the session is
		// coop, category which category runs ("cm"), for the set's conditions.
		bool set( const trigger_set_t& set, bool coop, const char* category );
		void clear( );

		bool active( ) const noexcept {
			return m_active;
		}

		bool running( ) const noexcept {
			return m_running;
		}

		// crouch flying isn't an engine event yet; whoever detects it calls this.
		void crouch_fly( std::int32_t player, std::int32_t tick );

		// for tests and tools: feed events without an Events table.
		void on_level_start( std::int32_t tick );
		void on_level_end( std::int32_t tick );
		void on_entity_input( const entity_input_event_t& event );
		void on_portal( std::int32_t player, std::int32_t portal, const vector_t& position, std::int32_t tick );
		void on_flags( std::int32_t player, std::int32_t tick );
		void on_state( const game_state_t& state );

	private:
		// per rule, sized when the set is chosen: no allocation per event.
		struct rule_state_t {
			bool         m_fired;  // once per run
			std::int32_t m_after;  // index of the rule it waits for, -1 for none
		};

		bool         eligible( std::size_t index, std::int32_t player ) const noexcept;
		void         fire( std::size_t index, std::int32_t tick );
		std::int32_t cycle_tick( const rule_t& rule, std::int32_t tick ) const noexcept;

		static void on_level_start_event( void* context, const level_start_event_t& event );
		static void on_level_end_event( void* context, const level_end_event_t& event );
		static void on_entity_input_event( void* context, const entity_input_event_t& event );
		static void on_portal_event( void* context, const portal_placed_event_t& event );
		static void on_flags_event( void* context, const cm_flags_event_t& event );
		static void on_frame_event( void* context, const frame_event_t& event );

		Events*                     m_events{ };
		listener_t                  m_listener{ };
		trigger_set_t               m_set;
		std::vector< rule_state_t > m_states;
		bool                        m_active{ };
		bool                        m_running{ };
		std::int32_t                m_start_tick{ };
		bool                        m_jump_held[ 2 ]{ };
	};
}
