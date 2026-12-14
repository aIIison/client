#pragma once

#include "events.h"
#include "game_state.h"
#include "http.h"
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
namespace p2sr {
	class Config;
}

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

	// whether a rule kind has a zone: zone, portal and jump.
	bool has_zone( rule_kind_t kind ) noexcept;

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

	// what the segment after a set's last split is called: its stop rule, or
	// "Finish" for a set without one.
	const char* finish_name( const trigger_set_t& set ) noexcept;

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

	// the upstream commit a base folder holds, kept as upstream_file next to
	// its map files. commits are ordered by m_committed_at (the committer
	// date, unix seconds), so an older shipped set never replaces a newer
	// download.
	struct upstream_commit_t {
		std::string  m_commit;  // 40 hex digits
		std::int64_t m_committed_at{ };
	};

	inline constexpr const char* upstream_file{ "upstream.json" };

	// 40 lowercase hex digits, as git names a commit.
	bool is_commit( const std::string& text ) noexcept;

	// <folder>/upstream_file; false, with out empty, when it is missing or damaged.
	bool        read_upstream( const std::string& folder, upstream_commit_t& out );
	std::string write_upstream( const upstream_commit_t& commit );

	// writes sets into folder as one <map>.triggers.json per map, plus
	// upstream_file. false with the reason for a map with two categories
	// or a file that can't be written. shared by tools/triggers_import and
	// the online update.
	bool write_base( const std::vector< trigger_set_t >& sets, const upstream_commit_t& commit, const std::string& folder, std::string& error );

	// what install_base did.
	struct base_install_t {
		std::size_t m_sets{ };        // shipped map files found
		std::size_t m_updated{ };     // written into user data this time
		std::size_t m_failed{ };      // shipped files that couldn't be read or written
		std::string m_commit;         // the installed set's upstream commit
		bool        m_kept_newer{ };  // a newer online update is installed, so the shipped set was left out
		std::string m_problem;        // the first failure; empty when every set is current
	};

	// brings <user data>/triggers/base/ up to the shipped set in the folder
	// shipped (<core folder>/triggers/base): a map file is written when it is
	// missing, can't be read, or holds another source commit than the
	// shipped one, and map files the shipped set doesn't have are removed.
	// when the installed set came online from a later commit than the
	// shipped one, nothing changes. triggers/user/ is never touched. false
	// when anything couldn't be read or written; result says what.
	bool install_base( const char* shipped, const char* user_data, base_install_t& result );

	// ---- online updates -----------------------------------------------------------

	// one GET; the same shape as os::http_get, so tests can answer instead.
	using fetch_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

	// how often update_base goes online at most.
	inline constexpr std::int64_t base_update_interval{ 24 * 60 * 60 };

	struct base_update_options_t {
		fetch_fn_t              m_fetch;  // null: os::http_get
		void*                   m_fetch_context;
		const char*             m_user_agent;
		std::int64_t            m_now;     // unix seconds
		const std::atomic_bool* m_cancel;  // optional; set to give up between and during requests
	};

	// what update_base did.
	struct base_update_t {
		bool        m_checked{ };  // went online this time; false when it did within base_update_interval
		bool        m_updated{ };  // a newer commit was installed
		std::string m_commit;      // the upstream commit installed after the check
		std::string m_problem;     // why the check or the update failed; the installed set is then as it was
	};

	// at most once per base_update_interval (<user data>/triggers/update.json
	// keeps the last check), asks GitHub for base_upstream's latest commit;
	// when it is later than the installed one, downloads its category files,
	// converts them with import_upstream and replaces <user data>/triggers/base/
	// as a whole. any failure leaves the installed set as it was.
	// triggers/user/ is never read or written. blocking: call it on a worker.
	bool update_base( const char* user_data, const base_update_options_t& options, base_update_t& result );

	// whether the online update is on: the "triggers_base_updates" setting, on by
	// default, added to config when it isn't there yet.
	bool base_updates_enabled( Config& config );

	// runs install_base once on a worker, then update_base when given
	// options, so startup never waits on disk or the network.
	class BaseInstaller {
	public:
		BaseInstaller( ) = default;
		~BaseInstaller( );
		BaseInstaller( const BaseInstaller& )            = delete;
		BaseInstaller& operator=( const BaseInstaller& ) = delete;

		// false when the worker couldn't start (result( ) says why) or one
		// still runs. update is copied; null makes no network request.
		bool start( const char* shipped, const char* user_data, const base_update_options_t* update = nullptr );

		// cancels a download and waits for the worker; the results stay. safe to call twice.
		void stop( );

		bool done( ) const noexcept {
			return m_done.load( std::memory_order_acquire );
		}

		// valid once done( ).
		const base_install_t& result( ) const noexcept {
			return m_result;
		}

		// valid once done( ); empty when no update was asked for.
		const base_update_t& update_result( ) const noexcept {
			return m_update_result;
		}

		bool update_asked( ) const noexcept {
			return m_update_asked;
		}

	private:
		std::thread           m_thread;
		std::atomic_bool      m_done{ };
		std::atomic_bool      m_cancel{ };
		base_install_t        m_result;
		base_update_t         m_update_result;
		base_update_options_t m_update{ };
		bool                  m_update_asked{ };
		std::string           m_user_agent;
		std::string           m_shipped;
		std::string           m_user_data;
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

	// ---- replaying a recorded run ------------------------------------------------

	// where the player stood on one tick of a recorded run (feet, as
	// player_state_t::m_position).
	struct replay_point_t {
		std::int32_t m_tick;
		vector_t     m_position;
	};

	// the split times a set gives a recorded run (#256): the level starts on
	// the first point's tick, then zone rules are matched point by point, as
	// on_state does in the game. split ticks count from the set's start (its
	// load start rule). positions are all a recording gives here, so a set
	// that splits or starts on anything but load and zone rules (entity
	// inputs, portals, jumps, crouch flying, flags, the level end) can't be
	// replayed and gives 0; flags and end rules that only stop the run are
	// skipped, since the run's final time comes from the boards. returns the
	// split count, 0 when the set never starts. loads the set: not for the
	// frame path.
	std::size_t replay_splits( const trigger_set_t& set, const char* category, const replay_point_t* points, std::size_t count, split_t* splits, std::size_t capacity );

	// whether replay_splits can judge every rule of the set from positions,
	// so a run's demo gives its exact split times.
	bool replayable( const trigger_set_t& set ) noexcept;

	// what else a recorded run shows (#1146): an entity rule's input
	// reaching its entity (m_rule), or else a portal placed.
	struct replay_event_t {
		std::int32_t  m_tick;
		const rule_t* m_rule;
		std::int32_t  m_player;  // a portal's: 0 or 1
		std::int32_t  m_portal;  // 0 primary, 1 secondary
		vector_t      m_position;
	};

	// replay_splits with the run's events, in tick order, matched before
	// the point of their tick. every rule is matched: a rule nothing judges
	// (judged_rule) never fires, so the caller decides whether that leaves
	// the splits right (demo_rules.h).
	std::size_t replay_splits( const trigger_set_t& set, const char* category, const replay_point_t* points, std::size_t count, const replay_event_t* events,
	                           std::size_t events_count, split_t* splits, std::size_t capacity );

	// whether positions alone judge rule: a load or zone rule, or a flags
	// or end rule that only stops the run (skipped: the boards have the
	// final time).
	bool replayable_rule( const trigger_set_t& set, const rule_t& rule ) noexcept;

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

		// a map loaded: read its set from disk (the user's file, else the base set) and
		// match it, judged for this session like set( ). a null or empty map only clears.
		// false when the set's file is broken, which the player should hear about;
		// status( ) says why. not for the frame path: it reads the disk.
		bool load_map( const char* user_data, const char* map, bool coop, const char* category );

		// the loaded map's set in a line, for p2sr_status; empty before any map.
		const char* status( ) const noexcept {
			return m_status;
		}

		bool active( ) const noexcept {
			return m_active;
		}

		bool running( ) const noexcept {
			return m_running;
		}

		// the names of the loaded set's split rules in the set's order (the
		// route), up to capacity; none while no set applies. they
		// stay valid until the set changes, which revision( ) counts.
		std::size_t split_names( const char** names, std::size_t capacity ) const noexcept;

		const char* finish_name( ) const noexcept {
			return triggers::finish_name( m_set );
		}

		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

		// how far the set got, as a savestate saw it (#619): the practice
		// tools keep one per savestate, and a load puts it back so the rules
		// that fired after the save fire again.
		struct progress_t {
			std::uint32_t m_revision;  // the set it belongs to
			bool          m_running;
			std::int32_t  m_start_tick;
			std::size_t   m_count;
			bool          m_fired[ max_rules ];
		};
		void save_progress( progress_t& progress ) const noexcept;
		// false, changing nothing, when the set changed since.
		bool restore_progress( const progress_t& progress ) noexcept;

		// a player started to crouch fly.
		void crouch_fly( std::int32_t player, std::int32_t tick );

		// for tests and tools: listen without an Events table (replay_splits).
		void listen( const listener_t& listener ) noexcept {
			m_listener = listener;
		}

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
		static void on_crouch_fly_event( void* context, const crouch_fly_event_t& event );
		static void on_frame_event( void* context, const frame_event_t& event );

		// entity inputs are heard only while the active set has a rule for
		// one: the engine formats each input for its listeners, and maps send
		// many a tick (#761).
		void listen_inputs( );

		Events*                     m_events{ };
		listener_t                  m_listener{ };
		trigger_set_t               m_set;
		std::vector< rule_state_t > m_states;
		bool                        m_active{ };
		bool                        m_listening_inputs{ };
		bool                        m_running{ };
		char                        m_status[ 160 ]{ };
		std::int32_t                m_start_tick{ };
		bool                        m_jump_held[ 2 ]{ };
		std::uint32_t               m_revision{ };
	};
}
