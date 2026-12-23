#pragma once

#include "callback.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "store.h"
#include "run/timer.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the coop link (docs/re/coop.md "Timer and split sync"): when both
// coop players run the client, the host's challenge mode timer is the one
// both show. the host sends its start, splits and stop as sync lines over the
// client's own channel (EngineBridge::send_coop_sync, only to a guest that
// said hello); the guest's timer follows them (Timer::follow_*). each player
// also shares its PB for the chamber, the host in its lines and the guest in
// a userinfo setting the host reads, so each side can compare the shared run
// with the partner's PB. a handful of lines per attempt, nothing per frame,
// and nothing ever goes to a stock partner. coop fullgame runs follow the
// host's fullgame timer the same way: a guest sees no entity inputs,
// so its own can't start or end one. the protocol is the free functions
// below plus Link's state, so the tests run it over a fake channel.
namespace p2sr::coop {
	// the userinfo setting each P2SR player keeps its PB for the chamber in,
	// once both know each other: "<map>,<pb>,<split 0>,<split 1>,...", ticks,
	// -1 for none, the map escaped like a token. set once per change of map
	// or PB (docs/re/coop.md: a connection takes at most 1000 settings).
	inline constexpr const char* pb_setting{ "p2sr_coop_pb" };
	inline constexpr std::size_t max_pb_setting{ 200 };

	// the guest's answer to a progress reset: "<session>.<request>" of the
	// host's line it took. one setting per reset.
	inline constexpr const char* reset_setting{ "p2sr_coop_reset" };

	// the coop spawn fix's: its setting, "1" while this player's fix
	// follows the host's schedules, and the kind of the host's lines for it.
	inline constexpr const char* spawn_setting{ "p2sr_coop_spawn" };
	inline constexpr const char* spawn_line_kind{ "spawn" };

	// the host's Run / Practice mode: "mode run" or "mode practice".
	// the host sends it once its guest is known to run P2SR and again on
	// every switch; the guest's mode follows it, and the guest can't switch
	// on its own while a host leads. like the spawn lines, it rides on the
	// link whether or not the link's own row is on. a client without this
	// kind refuses it, and its host never leads its mode.
	inline constexpr const char* mode_line_kind{ "mode" };
	// frames between two tries when the host's mode line couldn't go out.
	inline constexpr std::uint32_t mode_retry_frames{ 60 };

	// a guest's restart request, for what the host's server can't
	// restart by itself: a coop fullgame run, which the host's client
	// resets (a chamber needs none: the server takes mp_restart_level
	// from either player, docs/re/restart.md). the guest sets its
	// restart_setting to "<session>.<request>", its own session and a
	// count, one setting per request; the host reads it every
	// restart_poll_frames frames while its guest runs P2SR, acts on a new
	// value once and answers "restart <session>.<request> <answer>". a
	// value the host finds when the guest becomes known is an older
	// connection's and is only noted. like the mode line it rides on the
	// link whether or not the link's own row is on; a client without the
	// kind refuses the answer and never asks.
	inline constexpr const char*   restart_setting{ "p2sr_coop_restart" };
	inline constexpr const char*   restart_line_kind{ "restart" };
	inline constexpr std::uint32_t restart_poll_frames{ 6 };

	// the host's answer to a restart request.
	enum class restart_answer_t : std::uint8_t {
		done,     // the host restarted, as its own Restart key does
		busy,     // the host is in a menu or loading, so it ignored it
		refused,  // the host's Restart can't act here (its p2sr_restart says why)
	};

	// the answer's word in the line, and back; false for an unknown word.
	const char* restart_answer_name( restart_answer_t answer ) noexcept;
	bool        parse_restart_answer( const char* text, restart_answer_t& answer ) noexcept;

	// a guest's bookmark load, which only the host's server can carry
	// out. the guest sends a request its host's server runs
	// (link_sources_t::m_ask, coop_ask_command): "teleport <session>.<request>
	// <x> <y> <z> <pitch> <yaw> <roll> <vx> <vy> <vz>", its own session and a
	// count, and only to a host of coop_teleport_protocol or later. it is a
	// string command on the connection's reliable stream, so there is no cap
	// per connection; a server drops a client that sends more than 40 string
	// commands in a second (docs/re/coop.md), so a guest asks at most
	// max_teleports_per_second times a second. the host acts on each request
	// once and answers "teleport <session>.<request> <answer>".
	inline constexpr const char*   teleport_line_kind{ "teleport" };
	inline constexpr std::uint32_t max_teleports_per_second{ 10 };
	// no coordinate, angle or speed in a request is larger than this.
	inline constexpr float max_teleport_value{ 1000000.0f };

	// where the guest's player goes, looking where, moving how fast.
	struct teleport_request_t {
		vector_t m_position{ };
		vector_t m_angles{ };
		vector_t m_velocity{ };
	};

	// the answer's word in the line, and back; false for an unknown word.
	const char* teleport_answer_name( coop_teleport_answer_t answer ) noexcept;
	bool        parse_teleport_answer( const char* text, coop_teleport_answer_t& answer ) noexcept;

	// whether text is a request's id, "<session>.<request>".
	bool request_id( const char* text ) noexcept;

	// the guest's request line with id "<session>.<request>"; 0 when it
	// doesn't fit max_coop_line.
	std::size_t format_teleport_request( const char* id, const teleport_request_t& request, char* buffer,
	                                     std::size_t size ) noexcept;

	// the host's reading of it, the words after its kind. strict: false
	// unless they are an id of digits around one dot and nine numbers, each
	// finite and within max_teleport_value.
	bool parse_teleport_request( std::int32_t count, const char* const* arguments, char* id, std::size_t id_size,
	                             teleport_request_t& request ) noexcept;

	// ---- sync lines ----------------------------------------------------------

	// a host line, after "p2sr_coop_sync ":
	//   start <session> <attempt> <tick> <pb>
	//   split <session> <attempt> <index> <ticks> <pb at split> <name>
	//   stop <session> <attempt> <ticks> <finished> <splits>
	// session and attempt are the run id: the session is new each time the
	// host's client starts, the attempt counts its attempts across maps, so a
	// line for an older attempt is dropped. ticks are server ticks (start) or
	// the run's time (split, stop), never wall clock. pb is the host's PB, -1
	// without one; the name is one escaped token.
	//
	// the host's fullgame run, numbered apart from its CM attempts:
	//   fullgame_start <session> <attempt> <tick> <category>
	//   fullgame_split <session> <attempt> <index> <ticks> <name>
	//   fullgame_level <session> <attempt> <splits> <ticks> <tick> <map>
	//   fullgame_stop <session> <attempt> <ticks> <finished> <splits>
	//   fullgame_resume <session> <attempt> <splits> <ticks> <tick> <map>
	// a level line comes with each level the run goes on in: the run's time
	// is ticks at server tick tick on map (a level's ticks start over), after
	// that many splits. a host that times coop levels by the rules
	// (fullgame::Timer::coop_rules) counts a level from its coop_level_resume
	// and sends a resume line there too, the same count at the resume's tick:
	// the guest's level counts from it (Timer::follow_resume). the
	// category is fullgame::category_t's id. a client without these kinds
	// refuses them, so the protocol stays the same; kinds are only appended.
	//
	// the host's progress reset, numbered by its own requests:
	//   reset_progress <session> <request>
	// it comes after the reset's own messages on the same ordered stream, so
	// a guest that has it has its progress written; it answers in its
	// reset_setting. a client without this kind refuses it and never
	// answers, so its host shows the partner as unconfirmed.
	enum class sync_kind_t : std::uint8_t {
		start,
		split,
		stop,
		fullgame_start,
		fullgame_split,
		fullgame_level,
		fullgame_stop,
		reset_progress,
		fullgame_resume,
	};

	struct sync_line_t {
		sync_kind_t   m_kind;
		std::uint32_t m_session;
		std::uint32_t m_attempt;  // reset_progress: the host's request
		// start: the server tick the attempt started on; fullgame_level, fullgame_resume: the tick its time is at
		std::int32_t m_tick;
		std::int32_t m_index;  // split: 0 for the attempt's first
		// split: the run's time at it; stop: the final time; fullgame_level, fullgame_resume: the run's time at m_tick
		std::int32_t m_ticks;
		std::int32_t m_pb_ticks;  // start: the host's PB; split: the host's PB time at this split; no_time without
		std::int32_t
		     m_splits;    // stop: how many splits the attempt had; fullgame_level, fullgame_resume: splits before it
		bool m_finished;  // stop: reached the end
		char m_name[ max_store_split_name ];  // split; fullgame_start: the category's id
		char m_map[ max_store_map ];          // fullgame_level, fullgame_resume
	};

	// text as one console token: letters, digits, '_', '.' and '-' stay,
	// every other byte is %XX, so the guest's command parser never breaks it
	// apart. stops before a byte that wouldn't fit, so a long name is cut,
	// never broken. returns the characters written; the buffer is always
	// terminated when size > 0.
	std::size_t encode_token( const char* text, char* buffer, std::size_t size ) noexcept;

	// undoes encode_token; false for a broken escape or a result that
	// doesn't fit.
	bool decode_token( const char* token, char* buffer, std::size_t size ) noexcept;

	// a line as the host sends it; 0 when it doesn't fit max_coop_line (a
	// split's name is cut to fit instead).
	std::size_t format_sync_line( const sync_line_t& line, char* buffer, std::size_t size ) noexcept;

	// a line as the guest gets it: its arguments after the command name.
	// strict: false for an unknown kind, a wrong count or a bad number.
	bool parse_sync_line( std::int32_t count, const char* const* arguments, sync_line_t& line ) noexcept;

	// ---- the PB setting --------------------------------------------------------

	// a PB for pb_setting: the chamber, its time and its splits' times in
	// order, as many as fit max_pb_setting. 0 when even the map doesn't fit.
	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count,
	                               char* buffer, std::size_t size ) noexcept;

	// the partner's PB from its setting, only when it is for this map.
	// split times beyond capacity are dropped.
	bool parse_pb_setting( const char* value, const char* map, std::int32_t& pb_ticks, std::int32_t* splits,
	                       std::size_t capacity, std::size_t& count ) noexcept;

	// ---- the link ----------------------------------------------------------------

	// what the link uses; Link::install takes it. the functions are the
	// engine bridge's coop channel in the client, fakes in the tests.
	struct link_sources_t {
		Events*       m_events;
		timer::Timer* m_timer;
		void*         m_context;

		// the coop session as the engine bridge knows it.
		coop_role_t ( *m_role )( void* context );
		coop_partner_t ( *m_partner )( void* context );

		// the host's half: one line to its P2SR guest (send_coop_sync).
		bool ( *m_send )( void* context, const char* line );

		// this player's userinfo setting (setinfo), and the guest's as its
		// host reads it ("" when unknown).
		bool ( *m_set_setting )( void* context, const char* name, const char* value );
		const char* ( *m_partner_setting )( void* context, const char* name );

		// the host's session id; 0 takes it from the clock.
		std::uint32_t m_session;

		// the fullgame timer; may be null: CM runs only.
		fullgame::Timer* m_fullgame;

		// this player's Run / Practice mode, which a host sends its guest;
		// null: the mode isn't shared.
		run_mode_t ( *m_mode )( void* context );

		// the partner's coop protocol, 0 unless it runs P2SR; null:
		// 0, so a guest's bookmarks never go through the link.
		std::int32_t ( *m_protocol )( void* context ){ };

		// the guest's half of its requests: one line its P2SR host's
		// server runs (send_coop_ask). null: the guest asks nothing.
		bool ( *m_ask )( void* context, const char* line ){ };
	};

	class Link {
	public:
		Link( ) = default;
		~Link( );
		Link( const Link& )            = delete;
		Link& operator=( const Link& ) = delete;

		// listens to the timer's and the level's events; false when any
		// listener couldn't be added or a source is missing.
		bool install( const link_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_sources.m_events != nullptr;
		}

		// off: the host sends nothing and the guest takes no line, so each
		// player times alone.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the guest's half: one host line, its arguments after the command
		// name (EngineBridge's coop sync listener). false when it wasn't
		// taken: not a linked guest, a bad line or an older attempt's.
		bool receive( std::int32_t count, const char* const* arguments );

		static void sync_listener( void* context, std::int32_t count, const char* const* arguments ) {
			static_cast< Link* >( context )->receive( count, arguments );
		}

		// the host's half of a progress reset: asks its P2SR guest to
		// confirm request, after the game's own reset ran. false unless the
		// guest runs P2SR and the line went out.
		bool send_reset( std::uint32_t request );

		// the guest's answer to request came.
		bool reset_confirmed( std::uint32_t request ) const;

		// the guest's half: called when the host's reset line came, so the
		// guest's lobby shows its progress as reset. null stops.
		using reset_fn_t = void ( * )( void* context );
		void set_reset_listener( reset_fn_t listener, void* context ) noexcept {
			m_reset_listener = listener;
			m_reset_context  = context;
		}

		// the host swap (host_swap.h) rides on the link. the host's
		// half: a line "swap_host <message>" to its P2SR guest. the guest's:
		// its swap_setting, which the host reads ("" when unknown or not
		// linked). post works for either side while linked; the host posts
		// too, so the engine reads the guest's value of that name.
		bool        send_swap( const char* message );
		bool        post_swap( const char* value );
		const char* partner_swap( ) const;

		// the guest's half: gets the words of a host's swap line after its
		// kind. null stops; while none listens, the line is refused.
		using swap_fn_t = bool ( * )( void* context, std::int32_t count, const char* const* arguments );
		void set_swap_listener( swap_fn_t listener, void* context ) noexcept {
			m_swap_listener = listener;
			m_swap_context  = context;
		}

		// the coop spawn fix (fixes/coop/coop_spawn.h) rides on the link
		// too, whether or not the link's own row is on: the fix is always on.
		// the host's half: a line "spawn <message>" to its P2SR guest. each
		// side's spawn_setting says whether its fix follows schedules; the
		// host reads the guest's ("" when unknown).
		bool        send_spawn( const char* message );
		bool        post_spawn( const char* value );
		const char* partner_spawn( ) const;

		// the guest's half: gets the words of a host's spawn line after its
		// kind. null stops; while none listens, the line is refused.
		void set_spawn_listener( swap_fn_t listener, void* context ) noexcept {
			m_spawn_listener = listener;
			m_spawn_context  = context;
		}

		// the host's mode. the guest's half: whether a P2SR host leads
		// this player's mode, which it does from its first mode line until
		// the coop session ends. the listener gets each line's mode on the
		// frame after it came; null stops, and while none listens, the line
		// is refused.
		bool host_leads_mode( ) const;

		using mode_fn_t = void ( * )( void* context, run_mode_t mode );
		void set_mode_listener( mode_fn_t listener, void* context ) noexcept {
			m_mode_listener = listener;
			m_mode_context  = context;
		}

		// a guest's restart. the guest's half: asks its P2SR host to
		// restart; false unless the host runs P2SR and the setting went
		// out. each call is a new request.
		bool request_restart( );

		// the host's half: the restart a new request runs, on the host's
		// frame. null answers every request with refused.
		using restart_fn_t = restart_answer_t ( * )( void* context );
		void set_restart_listener( restart_fn_t listener, void* context ) noexcept {
			m_restart_listener = listener;
			m_restart_context  = context;
		}

		// the guest's half: the answer to its latest request, once. null stops.
		using restart_answer_fn_t = void ( * )( void* context, restart_answer_t answer );
		void set_restart_answer_listener( restart_answer_fn_t listener, void* context ) noexcept {
			m_restart_answer_listener = listener;
			m_restart_answer_context  = context;
		}

		// requests the host acted on (host), or asked (guest).
		std::uint32_t restarts( ) const noexcept {
			return m_restarts;
		}

		// a guest's bookmark. the guest's half: why it can't ask its
		// host to move its player now, for the player; null when it can.
		const char* teleport_problem( ) const;

		// the guest's half: asks the host to move this player; false when
		// teleport_problem says why not or the line didn't go out. each call
		// is a new request.
		bool request_teleport( const teleport_request_t& request );

		// the host's half: one request line of its guest, its arguments after
		// the command name (EngineBridge's coop ask listener). false when it
		// wasn't taken: not the host of a guest of the teleport protocol, or
		// a bad line.
		bool receive_ask( std::int32_t count, const char* const* arguments );

		static void ask_listener( void* context, std::int32_t count, const char* const* arguments ) {
			static_cast< Link* >( context )->receive_ask( count, arguments );
		}

		// the host's half: what a request does. null answers every request
		// with off.
		using teleport_fn_t = coop_teleport_answer_t ( * )( void* context, const teleport_request_t& request );
		void set_teleport_listener( teleport_fn_t listener, void* context ) noexcept {
			m_teleport_listener = listener;
			m_teleport_context  = context;
		}

		// the guest's half: the answer to its latest request, once. null stops.
		using teleport_answer_fn_t = void ( * )( void* context, coop_teleport_answer_t answer );
		void set_teleport_answer_listener( teleport_answer_fn_t listener, void* context ) noexcept {
			m_teleport_answer_listener = listener;
			m_teleport_answer_context  = context;
		}

		// requests the host carried out (host), or asked on this connection
		// (guest).
		std::uint32_t teleports( ) const noexcept {
			return m_teleports;
		}

		// the partner's PB for the chamber running, and its time at the
		// shared attempt's split index; no_time when unknown. the partner's
		// delta at a split is the attempt's time there minus that.
		std::int32_t partner_pb_ticks( ) const noexcept {
			return m_partner_pb;
		}

		std::int32_t partner_pb_split( std::size_t index ) const noexcept {
			return index < m_partner_split_count ? m_partner_splits[ index ] : no_time;
		}

		std::int32_t partner_delta( std::size_t index ) const noexcept;

		// lines sent (host) or taken (guest), and lines dropped as stale.
		std::uint32_t lines( ) const noexcept {
			return m_lines;
		}

		std::uint32_t dropped( ) const noexcept {
			return m_dropped;
		}

		// one line for p2sr_status.
		void print_status( print_fn_t print, void* context ) const;

	private:
		bool listen( Events& events );

		// print_status's lines.
		void print_link( coop_role_t role, coop_partner_t partner, print_fn_t print, void* context ) const;
		void print_restarts( coop_role_t role, coop_partner_t partner, print_fn_t print, void* context ) const;

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_coop_resume( const coop_level_resume_event_t& event );
		void on_timer_start( const timer_start_event_t& event );
		void on_timer_split( const timer_split_event_t& event );
		void on_timer_finish( const timer_finish_event_t& event );
		void on_timer_reset( const timer_reset_event_t& event );
		void on_frame( const frame_event_t& event );

		void fullgame_started( std::int32_t tick );
		void attempt_started( std::int32_t tick );

		// the host's mode line: a new coop session starts over; the
		// host sends its mode when the guest is new or the mode changed.
		void mode_follow_role( );
		void host_send_mode( );
		bool guest_take_mode( std::int32_t count, const char* const* arguments );

		// receive's parts: the lines that aren't an attempt's, a progress
		// reset's, and a CM attempt's.
		bool receive_other( std::int32_t count, const char* const* arguments, bool& taken );
		bool guest_take_spawn( std::int32_t count, const char* const* arguments );
		bool guest_take_swap( std::int32_t count, const char* const* arguments );
		void take_reset( const sync_line_t& line );
		bool guest_attempt_receive( const sync_line_t& line );
		void guest_take_split( const sync_line_t& line );

		// the guest's restart request: the host reads it on its frames,
		// the guest takes the answer line.
		void host_poll_restart( );
		void answer_restart( const char* id );
		bool guest_take_restart( std::int32_t count, const char* const* arguments );

		// the guest's bookmark: a new connection starts the counts
		// over; the guest takes the answer line.
		void         teleport_follow_role( );
		void         count_teleports( float frame_time );
		bool         guest_take_teleport( std::int32_t count, const char* const* arguments );
		std::int32_t partner_protocol( ) const;

		// the partner runs the client and the link is on, as role.
		bool linked( coop_role_t role ) const;

		// the partner runs the client, as role, the link on or not.
		bool connected( coop_role_t role ) const;

		// a line of a kind with a listener of its own, and the answer to a
		// request of the guest.
		bool send_words( const char* kind, const char* message );
		void send_answer( const char* kind, const char* id, const char* answer );

		// a role change starts over.
		void follow_role( );

		// the host: sends what the guest hasn't had of the running attempt.
		void        host_flush( );
		bool        host_send( const sync_line_t& line );
		sync_line_t host_line( sync_kind_t kind ) const;
		bool        host_send_start( );
		bool        host_send_split( const timer::live_split_t& split );
		void        host_stop( std::int32_t ticks, bool finished );

		// the guest: applies what it has of the host's attempt, in order.
		void guest_advance( );

		// the same for a fullgame run; a role change ends a followed one.
		void        host_fullgame_flush( );
		sync_line_t fullgame_line( sync_kind_t kind ) const;
		bool        host_fullgame_send_start( const fullgame::Timer& timer );
		void        host_fullgame_stop( std::int32_t ticks, bool finished );
		bool        guest_fullgame_receive( const sync_line_t& line );
		bool        guest_level_stale( const sync_line_t& line ) const;
		void        guest_take_level( const sync_line_t& line );
		void        guest_fullgame_advance( );
		void        guest_apply_level( );
		void        fullgame_role_changed( );

		// shares this player's PB once per change; the host reads the guest's.
		void publish_pb( );
		void read_partner_pb( );
		void clear_partner_pb( );

		// the reset's answer, "<session>.<request>", into buffer.
		void reset_answer( std::uint32_t session, std::uint32_t request, char* buffer, std::size_t size ) const;

		std::atomic_bool m_enabled{ true };
		link_sources_t   m_sources{ };
		reset_fn_t       m_reset_listener{ };
		void*            m_reset_context{ };
		swap_fn_t        m_swap_listener{ };
		void*            m_swap_context{ };
		swap_fn_t        m_spawn_listener{ };
		void*            m_spawn_context{ };
		mode_fn_t        m_mode_listener{ };
		void*            m_mode_context{ };

		// the guest's restart request. the host: whether it has the
		// setting itself for this guest (the engine reads only such names),
		// whether it noted the value the guest came with, the guest's value
		// last seen, and frames to the next read. the guest: its request
		// count and the id it waits an answer for.
		restart_fn_t        m_restart_listener{ };
		void*               m_restart_context{ };
		restart_answer_fn_t m_restart_answer_listener{ };
		void*               m_restart_answer_context{ };
		bool                m_restart_ready{ };
		bool                m_restart_known{ };
		char                m_restart_seen[ 32 ]{ };
		std::uint32_t       m_restart_wait{ };
		std::uint32_t       m_restart_request{ };
		char                m_restart_pending[ 32 ]{ };
		std::uint32_t       m_restarts{ };

		// the guest's bookmark. the connection's role; the guest: its
		// request count (never reset, so an id is never used twice), the id it
		// waits an answer for, and its requests in the second that runs (the
		// window's seconds so far). both: m_teleports.
		teleport_fn_t        m_teleport_listener{ };
		void*                m_teleport_context{ };
		teleport_answer_fn_t m_teleport_answer_listener{ };
		void*                m_teleport_answer_context{ };
		float                m_teleport_window{ };
		std::uint32_t        m_teleport_window_count{ };
		coop_role_t          m_teleport_role{ coop_role_t::none };
		std::uint32_t        m_teleport_request{ };
		char                 m_teleport_pending[ 32 ]{ };
		std::uint32_t        m_teleports{ };

		// the host's mode line: the session's role it belongs to, whether
		// the guest has the mode sent, and the frames to wait before trying
		// again after a send failed. the guest: whether the host leads.
		coop_role_t   m_mode_role{ coop_role_t::none };
		bool          m_mode_sent{ };
		run_mode_t    m_sent_mode{ run_mode_t::run };
		std::uint32_t m_mode_wait{ };
		bool          m_host_mode{ };
		bool          m_mode_pending{ };  // the guest: a host line to apply on the next frame
		run_mode_t    m_pending_mode{ run_mode_t::run };
		coop_role_t   m_role{ coop_role_t::none };
		std::uint32_t m_lines{ };
		std::uint32_t m_dropped{ };
		char          m_published[ max_pb_setting + 1 ]{ };

		// the host's attempt as sent.
		struct host_attempt_t {
			std::uint32_t m_attempt;
			bool          m_running;
			std::int32_t  m_start_tick;
			std::int32_t  m_pb_ticks;
			bool          m_start_sent;
			std::size_t   m_splits_sent;
			bool          m_stop_sent;
		};
		host_attempt_t m_host{ };

		// the guest's view of the host's attempt: lines as they came, applied
		// to the timer in order (a split waits for the start, the stop for
		// every split before it).
		struct guest_split_t {
			bool         m_received;
			std::int32_t m_ticks;
			char         m_name[ max_store_split_name ];
		};
		struct guest_attempt_t {
			bool                                          m_known;
			std::uint32_t                                 m_session;
			std::uint32_t                                 m_attempt;
			bool                                          m_closed;  // the level it ran in ended
			bool                                          m_start;
			std::int32_t                                  m_start_tick;
			bool                                          m_start_applied;
			std::array< guest_split_t, max_store_splits > m_splits;
			std::size_t                                   m_applied;
			bool                                          m_stop;
			std::int32_t                                  m_stop_ticks;
			bool                                          m_stop_finished;
			std::int32_t                                  m_stop_splits;
			bool                                          m_stop_applied;
		};
		guest_attempt_t m_guest{ };
		bool            m_in_level{ };

		// the host's fullgame run as sent: the latest level and resume lines
		// wait until the splits before them went out.
		struct host_level_t {
			bool         m_set;
			bool         m_sent;
			std::int32_t m_splits;
			std::int32_t m_ticks;
			std::int32_t m_tick;
			char         m_map[ max_store_map ];
		};
		struct host_fullgame_t {
			std::uint32_t m_attempt;
			bool          m_running;
			std::int32_t  m_start_tick;
			bool          m_start_sent;
			std::size_t   m_splits_sent;
			host_level_t  m_level;
			host_level_t  m_resume;
			bool          m_stop_sent;
		};
		void            host_fullgame_level( std::int32_t tick, const char* map, host_level_t& level );
		bool            host_fullgame_send( sync_kind_t kind, host_level_t& level );
		host_fullgame_t m_host_fullgame{ };

		// the guest's view of the host's fullgame run, applied in order: a
		// split waits for the start, the level line for the splits before
		// it (only the latest one counts), the stop for every split.
		struct guest_fullgame_t {
			bool                                          m_known;
			std::uint32_t                                 m_session;
			std::uint32_t                                 m_attempt;
			bool                                          m_start;
			std::int32_t                                  m_start_tick;
			char                                          m_category[ max_store_split_name ];
			bool                                          m_start_applied;
			std::array< guest_split_t, max_store_splits > m_splits;
			std::size_t                                   m_applied;
			bool                                          m_level;
			bool                                          m_level_resume;  // the latest is the host's resume line
			bool                                          m_level_applied;
			std::int32_t                                  m_level_splits;
			std::int32_t                                  m_level_ticks;
			std::int32_t                                  m_level_tick;
			char                                          m_level_map[ max_store_map ];
			bool                                          m_stop;
			std::int32_t                                  m_stop_ticks;
			bool                                          m_stop_finished;
			std::int32_t                                  m_stop_splits;
			bool                                          m_stop_applied;
		};
		guest_fullgame_t m_guest_fullgame{ };

		// the partner's PB for the chamber, see partner_pb_ticks.
		std::int32_t                                 m_partner_pb{ no_time };
		std::array< std::int32_t, max_store_splits > m_partner_splits{ };
		std::size_t                                  m_partner_split_count{ };
	};
}
