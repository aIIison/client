#pragma once

#include "callback.h"
#include "bridge/coop_logic.h"
#include "events.h"
#include "feature.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "run_id.h"
#include "store.h"
#include "run/timer.h"
#include "workshop_partner.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// the coop link (docs/re/coop.md, "Timer and split sync"): when both coop players run the client,
// the guest's timer follows the host's, for CM attempts and fullgame runs, and each side can
// compare the run with the partner's PB. a stock partner is sent nothing.
namespace p2sr::coop {
	// the userinfo setting a player shares its PB in: "<map>,<pb>,<split 0>,<split 1>,...", ticks, -1
	// for none. set once per change: a connection takes at most 1000 settings (docs/re/coop.md).
	inline constexpr const char* pb_setting{ coop_pb_setting };
	inline constexpr std::size_t max_pb_setting{ 200 };

	// the guest's answer to a progress reset: "<session>.<request>" of the host's line it took.
	inline constexpr const char* reset_setting{ coop_reset_setting };

	// the coop spawn fix: "1" while this player's fix follows the host's schedules, and the kind of the
	// host's lines for it.
	inline constexpr const char* spawn_setting{ coop_spawn_setting };
	inline constexpr const char* spawn_line_kind{ "spawn" };

	// the host's mode, "mode run" or "mode practice": sent when the guest is new and on every switch,
	// with the link's own row on or off. a client without this kind refuses it and isn't led.
	inline constexpr const char* mode_line_kind{ "mode" };

	// frames between two tries when the host's mode line couldn't go out.
	inline constexpr std::uint32_t mode_retry_frames{ 60 };

	// a guest's restart request, for a coop fullgame run, which only the host's client can reset
	// (docs/re/restart.md). the setting is "<session>.<request>"; the host answers "restart
	// <session>.<request> <answer>".
	inline constexpr const char* restart_setting{ coop_restart_setting };
	inline constexpr const char* restart_line_kind{ "restart" };

	// frames between two looks of the host at its guest's setting.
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

	// a guest's bookmark load, which only the host's server can carry out: "teleport
	// <session>.<request>", then where, looking where, how fast. the host answers "teleport
	// <session>.<request> <answer>".
	inline constexpr const char* teleport_line_kind{ "teleport" };

	// a server drops a client that sends more than 40 string commands in a second (docs/re/coop.md).
	// a guest's requests of every kind count together.
	inline constexpr std::uint32_t max_asks_per_second{ 10 };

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

	// the guest's request line, id "<session>.<request>"; 0 when it doesn't fit max_coop_line.
	std::size_t format_teleport_request( const char* id, const teleport_request_t& request, char* buffer,
	                                     std::size_t size ) noexcept;

	// the host's reading of it, the words after its kind. strict: false unless they are an id and nine
	// finite numbers within max_teleport_value.
	bool parse_teleport_request( std::int32_t count, const char* const* arguments, char* id, std::size_t id_size,
	                             teleport_request_t& request ) noexcept;

	// a savestate of the host's game, from the host: "savestate saved|loaded <slot>", or "savestate failed
	// <slot> <why>" for one its guest asked for, why as one token.
	inline constexpr const char* savestate_line_kind{ "savestate" };

	// a guest's request, "savestate <session>.<request> save|load <slot>", and the host's answer to it,
	// "savestate_answer <session>.<request> <answer> [why]".
	inline constexpr const char* savestate_answer_kind{ "savestate_answer" };

	// slots count from 1 to this.
	inline constexpr std::size_t max_savestate_slot{ 9 };

	// the host's reason, as its guest reads it.
	inline constexpr std::size_t max_savestate_reason{ 160 };

	// what a guest asks for.
	struct savestate_request_t {
		bool        m_load;
		std::size_t m_slot;
	};

	// the words of the news and of the answer, and back; false for an unknown word.
	const char* savestate_news_name( coop_savestate_news_t news ) noexcept;
	bool        parse_savestate_news( const char* text, coop_savestate_news_t& news ) noexcept;
	const char* savestate_answer_name( coop_savestate_answer_t answer ) noexcept;
	bool        parse_savestate_answer( const char* text, coop_savestate_answer_t& answer ) noexcept;

	// a slot as text; false unless it is a number from 1 to max_savestate_slot.
	bool parse_savestate_slot( const char* text, std::size_t& slot ) noexcept;

	// -- sync lines --

	// a host line, after "p2sr_coop_sync ": its kind, the session (new each time the host's client
	// starts), the attempt (counted up, so an older one's line is dropped) and the kind's own values.
	// times are ticks, never wall clock.
	enum class sync_kind_t : std::uint8_t {
		// "start <session> <attempt> <tick> <pb>", pb -1 without one.
		start,

		// "split <session> <attempt> <index> <ticks> <pb at split> <name>", the name one escaped token.
		split,

		// "stop <session> <attempt> <ticks> <finished> <splits>".
		stop,

		// the host's fullgame run, numbered apart from its CM attempts:
		// "fullgame_start <session> <attempt> <tick> <category>", the category's id.
		fullgame_start,

		// "fullgame_split <session> <attempt> <index> <ticks> <name>".
		fullgame_split,

		// "fullgame_level <session> <attempt> <splits> <ticks> <tick> <map>": the run goes on
		// in this level, its time was ticks at server tick tick, after that many splits.
		fullgame_level,

		// "fullgame_stop <session> <attempt> <ticks> <finished> <splits>".
		fullgame_stop,

		// "reset_progress <session> <request>": comes after the reset itself on the same stream, so
		// the guest's progress is written by then. it answers in its reset_setting once its game shows that.
		reset_progress,

		// as fullgame_level, at the coop_level_resume of a host that times by the rules
		// (Timer::coop_rules): the level counts from there. new kinds are only appended.
		fullgame_resume,

		// "fullgame_id <session> <attempt> <id>", the run's id as 32 hex digits: just before the start line, for both
		// players' demos. an older client ignores it.
		fullgame_id,

		// "fullgame_reconnected <session> <attempt>": the run went on after a lost connection. a guest that started its
		// game again can't know. an older client ignores it.
		fullgame_reconnected,
	};

	struct sync_line_t {
		// which line, and of which run.
		sync_kind_t   m_kind;
		std::uint32_t m_session;
		std::uint32_t m_attempt;  // reset_progress: the host's request

		// start: the server tick the attempt started on; a level line: the tick its time is at.
		std::int32_t m_tick;

		// split: 0 for the attempt's first.
		std::int32_t m_index;

		// split: the run's time at it; stop: the final time; a level line: the run's time at m_tick.
		std::int32_t m_ticks;

		// start: the host's PB; split: its PB's time at this split; no_time without one.
		std::int32_t m_pb_ticks;

		// stop: how many splits the attempt had; a level line: the splits before it.
		std::int32_t m_splits;

		// stop: reached the end.
		bool m_finished;

		// split: its name; fullgame_start: the category's id.
		char m_name[ max_store_split_name ];

		// a level line's map.
		char m_map[ max_store_map ];

		// fullgame_id: the run's id.
		run_id_t m_run_id;
	};

	// text as one console token: letters, digits, '_', '.' and '-' stay, every other byte is %XX. a
	// long text is cut, never broken; returns the characters written, always terminated when size > 0.
	std::size_t encode_token( const char* text, char* buffer, std::size_t size ) noexcept;

	// undoes encode_token; false for a broken escape or a result that doesn't fit.
	bool decode_token( const char* token, char* buffer, std::size_t size ) noexcept;

	// a line as the host sends it; 0 when it doesn't fit max_coop_line (a split's name is cut to fit
	// instead).
	std::size_t format_sync_line( const sync_line_t& line, char* buffer, std::size_t size ) noexcept;

	// a line as the guest gets it: its arguments after the command name. false for an unknown kind, a
	// wrong count or a bad number.
	bool parse_sync_line( std::int32_t count, const char* const* arguments, sync_line_t& line ) noexcept;

	// -- the PB setting --

	// a PB for pb_setting: the chamber, its time and as many of its splits' times as fit. 0 when even
	// the map doesn't fit.
	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count,
	                               char* buffer, std::size_t size ) noexcept;

	// the partner's PB from its setting, only when it is for this map. split times beyond capacity are
	// dropped.
	bool parse_pb_setting( const char* value, const char* map, std::int32_t& pb_ticks, std::int32_t* splits,
	                       std::size_t capacity, std::size_t& count ) noexcept;

	// -- the link --

	// what the link uses: the engine bridge's coop channel in the client, fakes in the tests.
	struct link_sources_t {
		// the timer that is shared, and what tells when it starts, splits and stops.
		Events*       m_events;
		timer::Timer* m_timer;
		void*         m_context;

		// the coop session as the engine bridge knows it.
		coop_role_t ( *m_role )( void* context );
		coop_partner_t ( *m_partner )( void* context );

		// the host's half: one line to its P2SR guest (send_coop_sync).
		bool ( *m_send )( void* context, const char* line );

		// this player's userinfo setting (setinfo), and the guest's as its host reads it ("" when unknown).
		bool ( *m_set_setting )( void* context, const char* name, const char* value );
		const char* ( *m_partner_setting )( void* context, const char* name );

		// the host's session id; 0 takes it from the clock.
		std::uint32_t m_session;

		// the fullgame timer; may be null: CM runs only.
		fullgame::Timer* m_fullgame;

		// this player's Run / Practice mode, which a host sends its guest; null: the mode isn't shared.
		run_mode_t ( *m_mode )( void* context );

		// the partner's coop protocol, 0 unless it runs P2SR; null: 0, so a guest's bookmarks never go
		// through the link.
		std::int32_t ( *m_protocol )( void* context ){ };

		// the guest's half of its requests: one line its P2SR host's server runs (send_coop_ask). null: it
		// asks nothing.
		bool ( *m_ask )( void* context, const char* line ){ };

		// who the partner is (lobby_state_t::m_partner_id): a host tells its guest from the next one by it. null: 0.
		std::uint64_t ( *m_partner_id )( void* context ){ };
	};

	// while it is off the host sends nothing and the guest takes no line, so each player times alone.
	class Link : public Feature< Link > {
	public:
		Link( );
		~Link( ) override;

		void        install( ) override;
		void        remove( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// listens to the timer's and the level's events; false when a source is missing or a listener
		// couldn't be added.
		bool install( const link_sources_t& sources );

		bool installed( ) const noexcept {
			return m_sources.m_events != nullptr;
		}

		// the guest's half: one host line, its arguments after the command name. false when it wasn't
		// taken: not a linked guest, a bad line or an older attempt's.
		bool receive( std::int32_t count, const char* const* arguments );

		// the host's half of a progress reset: asks its guest to confirm request, after the game's own
		// reset ran. false unless the guest runs P2SR and the line went out.
		bool send_reset( std::uint32_t request );

		// the guest's answer to request came.
		bool reset_confirmed( std::uint32_t request ) const;

		// how long a guest looks for its progress to clear after the host's reset line.
		static constexpr float reset_look_seconds{ 2.0f };

		// the guest's half: called on the frames after the host's reset line, until this player's progress is cleared
		// (true: only then the host gets its answer) or the time is up (last). null stops.
		using reset_fn_t = bool ( * )( void* context, bool last );
		void set_reset_listener( reset_fn_t listener, void* context ) noexcept {
			m_reset_listener = listener;
			m_reset_context  = context;
		}

		// the host swap (host_swap.h) rides on the link: the host sends "swap_host <message>" lines, the
		// guest answers in its swap_setting ("" when unknown). the host posts too, so the engine reads the
		// guest's value of that name.
		bool        send_swap( const char* message );
		bool        post_swap( const char* value );
		const char* partner_swap( ) const;

		// the guest's half: gets the words of a host's swap line after its kind. null stops and refuses the
		// line.
		using swap_fn_t = bool ( * )( void* context, std::int32_t count, const char* const* arguments );
		void set_swap_listener( swap_fn_t listener, void* context ) noexcept {
			m_swap_listener = listener;
			m_swap_context  = context;
		}

		// a coop workshop map's end and its Next map (workshop_partner.h), with the link's own row on or off: a line to
		// the guest or to the host, and who takes the other player's.
		bool send_workshop( const char* message );
		bool ask_workshop( const char* message );

		void set_workshop_listener( WorkshopPartner* listener ) noexcept {
			m_workshop = listener;
		}

		// the coop spawn fix (fixes/coop/coop_spawn.h) rides on it too, with the link's own row on or off:
		// "spawn <message>" lines from the host, and each side's spawn_setting ("" when unknown).
		bool        send_spawn( const char* message );
		bool        post_spawn( const char* value );
		const char* partner_spawn( ) const;

		// the guest's half: gets the words of a host's spawn line after its kind. null stops and refuses
		// the line.
		void set_spawn_listener( swap_fn_t listener, void* context ) noexcept {
			m_spawn_listener = listener;
			m_spawn_context  = context;
		}

		// the guest's half of the host's mode: whether a P2SR host leads this player's, from its first mode
		// line until the session ends. the listener gets a line's mode on the next frame; null stops and
		// refuses it.
		bool host_leads_mode( ) const;

		using mode_fn_t = void ( * )( void* context, run_mode_t mode );
		void set_mode_listener( mode_fn_t listener, void* context ) noexcept {
			m_mode_listener = listener;
			m_mode_context  = context;
		}

		// a guest's restart, its half: asks its host for one, a new request each call. false unless the
		// host runs P2SR and the setting went out.
		bool request_restart( );

		// the host's half: the restart a new request runs, on the host's frame. null answers every request
		// with refused.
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

		// the host's half: this fullgame run and its id went out to the partner's client. whether they arrived isn't known.
		bool sent_run( const run_id_t& id ) const noexcept {
			return id == m_sent_run;
		}

		// requests the host acted on (host), or asked (guest).
		std::uint32_t restarts( ) const noexcept {
			return m_restarts;
		}

		// a guest's bookmark, its half: why it can't ask its host to move its player now, for the player;
		// null when it can.
		const char* teleport_problem( ) const;

		// the guest's half: asks the host to move this player, a new request each call. false when
		// teleport_problem says why not or the line didn't go out.
		bool request_teleport( const teleport_request_t& request );

		// the host's half: one request line of its guest, its arguments after the command name. false when
		// it wasn't taken: a guest without the teleport protocol, or a bad line.
		bool receive_ask( std::int32_t count, const char* const* arguments );

		// the host's half: what a request does. null answers every request with off.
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

		// requests the host carried out (host), or asked on this connection (guest).
		std::uint32_t teleports( ) const noexcept {
			return m_teleports;
		}

		// why this session's savestates can't be used with the partner, for the player; null when they can. the
		// host's own game may still refuse one.
		const char* savestate_problem( ) const;

		// the host's half: slot was saved or loaded. keeps the attempt as its guest had it at the save, or
		// goes back to that, and tells the guest. false when the guest couldn't be told.
		bool savestate_done( bool load, std::size_t slot );

		// the host's half: the savestate its guest asked for failed.
		bool savestate_failed( std::size_t slot, const char* why );

		// the guest's half: asks the host for one, a new request each call. false when savestate_problem or
		// the limit per second keeps it back, or the line didn't go out.
		bool request_savestate( const savestate_request_t& request );

		// the host's half: what a request does. null answers every request with off.
		using savestate_fn_t = coop_savestate_reply_t ( * )( void* context, const savestate_request_t& request );
		void set_savestate_listener( savestate_fn_t listener, void* context ) noexcept {
			m_savestate_listener = listener;
			m_savestate_context  = context;
		}

		// the guest's half: the answer to its latest request, once, and the news of every savestate of the
		// host's. why is empty but for a failed one. null stops.
		using savestate_answer_fn_t = void ( * )( void* context, coop_savestate_answer_t answer, const char* why );
		using savestate_news_fn_t   = void ( * )( void* context, coop_savestate_news_t news, std::size_t slot,
                                                const char* why );
		void set_savestate_answer_listener( savestate_answer_fn_t answer, savestate_news_fn_t news,
		                                    void* context ) noexcept {
			m_savestate_answer_listener = answer;
			m_savestate_news_listener   = news;
			m_savestate_guest_context   = context;
		}

		// the partner's PB for the chamber running, and its time at a split; no_time when unknown. its
		// delta is the attempt's time there minus that.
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

	private:
		// coop_link_client.cpp: what it asks of the client, and who gets what comes over it.
		link_sources_t         client_sources( ) const;
		coop_role_t            player_role( ) const;
		std::uint64_t          partner_now( ) const;
		void                   connect( );
		void                   connect_spawn_fix( );
		restart_answer_t       restart_for_guest( );
		coop_teleport_answer_t load_guest_bookmark( const teleport_request_t& request );
		coop_savestate_reply_t use_guest_savestate( const savestate_request_t& request );
		void                   follow_host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why );

		// coop_link_requests.cpp: what the players ask each other for: a restart, a mode, a map, a teleport, a host swap.
		// coop_link_savestates.cpp: savestates in coop.
		// coop_link_fullgame.cpp: a fullgame run on both screens.

		bool listen( Events& events );

		// report's parts.
		void report_session( Report& report ) const;
		void report_clocks( Report& report ) const;

		// status's lines.
		std::string timer_status( coop_role_t role, coop_partner_t partner ) const;
		std::string restart_status( coop_role_t role, coop_partner_t partner ) const;

		// the timer's and the level's events.
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_coop_resume( const coop_level_resume_event_t& event );
		void on_cm_timer_start( const cm_timer_start_event_t& event );
		void on_timer_start( const timer_start_event_t& event );
		void on_timer_split( const timer_split_event_t& event );
		void on_timer_finish( const timer_finish_event_t& event );
		void on_timer_reset( const timer_reset_event_t& event );
		void on_frame( const frame_event_t& event );

		void fullgame_started( std::int32_t tick );
		void attempt_started( std::int32_t tick );

		// the host's mode line: sent when the guest is new or the mode changed; a new session starts over.
		void mode_follow_role( );
		void host_send_mode( );
		bool guest_take_mode( std::int32_t count, const char* const* arguments );

		// receive's parts: the lines that aren't an attempt's, a progress reset's, and a CM attempt's.
		bool receive_other( std::int32_t count, const char* const* arguments, bool& taken );
		bool guest_take_spawn( std::int32_t count, const char* const* arguments );
		bool guest_take_swap( std::int32_t count, const char* const* arguments );
		bool guest_take_workshop( std::int32_t count, const char* const* arguments );
		void take_reset( const sync_line_t& line );
		void look_for_reset( float frame_time );
		bool receive_line( std::int32_t count, const char* const* arguments );
		bool guest_attempt_receive( const sync_line_t& line );
		void guest_take_start( const sync_line_t& line );
		void guest_take_split( const sync_line_t& line );

		// the guest's restart request: the host reads it on its frames, the guest takes the answer line. one that wasn't
		// answered goes with its level.
		void withdraw_restart( );
		void host_poll_restart( const game_state_t* state );
		void follow_missing_guest( const game_state_t* state );
		void follow_new_guest( );
		void forget_guest( );
		void note_restart( );
		void answer_restart( const char* id );
		bool guest_take_restart( std::int32_t count, const char* const* arguments );

		// the guest's requests: a new connection starts the counts over, one line goes to the host under a new
		// id, and the host reads each kind.
		void         asks_follow_role( );
		void         count_asks( float frame_time );
		bool         send_ask( const char* line );
		bool         host_take_teleport( std::int32_t count, const char* const* arguments );
		bool         host_take_savestate( std::int32_t count, const char* const* arguments );
		std::int32_t partner_protocol( ) const;

		// the guest: the answers to them, and the news of the host's savestates.
		bool guest_take_teleport( std::int32_t count, const char* const* arguments );
		bool guest_take_savestate_answer( std::int32_t count, const char* const* arguments );
		bool guest_take_savestate( std::int32_t count, const char* const* arguments );

		// the attempt as it is now goes into a slot, or comes back from it.
		void keep_attempt( std::size_t slot );
		void bring_back_attempt( std::size_t slot );

		// the partner runs the client and the link is on, as role.
		bool linked( coop_role_t role ) const;

		// the partner runs the client, as role, the link on or not.
		bool connected( coop_role_t role ) const;

		// a line of a kind with a listener of its own, and the answer to a request of the guest.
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
		bool        host_fullgame_send_all( );
		sync_line_t fullgame_line( sync_kind_t kind ) const;
		bool        host_fullgame_send_start( const fullgame::Timer& timer );
		bool        host_fullgame_send_stop( );
		void        host_fullgame_stop( std::int32_t ticks, bool finished );
		bool        guest_fullgame_receive( const sync_line_t& line );
		bool        guest_level_stale( const sync_line_t& line ) const;
		void        guest_take_level( const sync_line_t& line );
		void        guest_fullgame_advance( );
		void        guest_apply_level( );
		void        fullgame_role_changed( );

		// shares this player's PB once per change; the host reads the guest's.
		void publish_pb( );
		bool set_setting( const char* name, const char* value );
		void set_late_settings( );
		void read_partner_pb( );
		void clear_partner_pb( );

		// a request's id, "<session>.<request>", into buffer.
		void format_id( std::uint32_t session, std::uint32_t request, char* buffer, std::size_t size ) const;

		link_sources_t m_sources{ };

		// the guest: a host's line runs now, and the settings made in one, for the next frame.
		bool                                                 m_in_line{ };
		std::vector< std::pair< const char*, std::string > > m_late_settings;

		// who is told what the other player asked for.
		reset_fn_t       m_reset_listener{ };
		void*            m_reset_context{ };
		WorkshopPartner* m_workshop{ };

		// the guest: its answer to the host's reset line, empty without one, and how long it has looked.
		char  m_reset_answer[ 32 ]{ };
		float m_reset_looked{ };

		swap_fn_t m_swap_listener{ };
		void*     m_swap_context{ };
		swap_fn_t m_spawn_listener{ };
		void*     m_spawn_context{ };
		mode_fn_t m_mode_listener{ };
		void*     m_mode_context{ };

		// the restart request: the host's restart, and the guest's taker of the answer.
		restart_fn_t        m_restart_listener{ };
		void*               m_restart_context{ };
		restart_answer_fn_t m_restart_answer_listener{ };
		void*               m_restart_answer_context{ };

		// the host: it has a guest, which a level change may hide for a moment.
		bool          m_guest_known{ };
		bool          m_between_levels{ };
		std::uint64_t m_guest_id{ };

		// the host: it set the setting itself for this guest, noted the value the guest
		// came with, the value last seen, and the frames to the next look.
		bool          m_restart_ready{ };
		bool          m_restart_known{ };
		char          m_restart_seen[ 32 ]{ };
		std::uint32_t m_restart_wait{ };

		// the guest: its request count, and the id it waits an answer for.
		std::uint32_t m_restart_request{ };
		char          m_restart_pending[ 32 ]{ };
		std::uint32_t m_restarts{ };

		// the bookmark: the host's move, and the guest's taker of the answer.
		teleport_fn_t        m_teleport_listener{ };
		void*                m_teleport_context{ };
		teleport_answer_fn_t m_teleport_answer_listener{ };
		void*                m_teleport_answer_context{ };

		// the savestate: what the host does, and who hears of it on the guest.
		savestate_fn_t        m_savestate_listener{ };
		void*                 m_savestate_context{ };
		savestate_answer_fn_t m_savestate_answer_listener{ };
		savestate_news_fn_t   m_savestate_news_listener{ };
		void*                 m_savestate_guest_context{ };

		// the guest: the seconds of the window that runs, and its requests in it.
		float         m_ask_window{ };
		std::uint32_t m_ask_window_count{ };

		// the connection's role; the guest's request count (never reset, so an id is never used twice), and
		// the ids it waits an answer for.
		coop_role_t   m_ask_role{ coop_role_t::none };
		std::uint32_t m_ask_request{ };
		char          m_teleport_pending[ 32 ]{ };
		char          m_savestate_pending[ 32 ]{ };
		std::uint32_t m_teleports{ };

		// the host's mode line: the role it belongs to, whether the guest has it, and the frames to the
		// next try after a failed send.
		coop_role_t   m_mode_role{ coop_role_t::none };
		bool          m_mode_sent{ };
		run_mode_t    m_sent_mode{ run_mode_t::run };
		std::uint32_t m_mode_wait{ };

		// the guest: the host leads, and a mode of it to take on the next frame.
		bool       m_host_mode{ };
		bool       m_mode_pending{ };
		run_mode_t m_pending_mode{ run_mode_t::run };

		// the session: the role, the lines counted, and the PB last shared.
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

		// a split of the host's as its line came.
		struct guest_split_t {
			bool         m_received;
			std::int32_t m_ticks;
			char         m_name[ max_store_split_name ];
		};

		// the guest's view of the host's attempt, applied to the timer in order.
		struct guest_attempt_t {
			bool          m_known;
			std::uint32_t m_session;
			std::uint32_t m_attempt;
			bool          m_closed;  // the level it ran in ended

			// its start, and whether the timer has it.
			bool         m_start;
			std::int32_t m_start_tick;
			bool         m_start_applied;

			// its splits: a split waits for the start.
			std::array< guest_split_t, max_store_splits > m_splits;
			std::size_t                                   m_applied;

			// its stop: it waits for every split before it.
			bool         m_stop;
			std::int32_t m_stop_ticks;
			bool         m_stop_finished;
			std::int32_t m_stop_splits;
			bool         m_stop_applied;
		};
		guest_attempt_t m_guest{ };
		bool            m_in_level{ };

		// the attempt as each savestate saw it; null before a slot's first. lines arrive in order, so when the
		// guest hears of a save it has just what the host had sent at it.
		struct kept_attempt_t {
			host_attempt_t                               m_host;
			guest_attempt_t                              m_guest;
			std::int32_t                                 m_partner_pb;
			std::array< std::int32_t, max_store_splits > m_partner_splits;
			std::size_t                                  m_partner_split_count;
		};
		std::array< std::unique_ptr< kept_attempt_t >, max_savestate_slot > m_kept_attempts;

		// the host's fullgame run as sent: a level or resume line waits until the splits before it went
		// out.
		struct host_level_t {
			bool         m_set;
			bool         m_sent;
			std::int32_t m_splits;
			std::int32_t m_ticks;
			std::int32_t m_tick;
			char         m_map[ max_store_map ];
		};

		// its end, until the guest has it.
		struct host_end_t {
			bool         m_set;
			std::int32_t m_ticks;
			bool         m_finished;
		};
		struct host_fullgame_t {
			std::uint32_t m_attempt;
			bool          m_running;
			std::int32_t  m_start_tick;
			run_id_t      m_id;  // which of the timer's runs it is
			bool          m_id_sent;
			bool          m_start_sent;
			bool          m_reconnected_sent;
			std::size_t   m_splits_sent;
			host_level_t  m_level;
			host_level_t  m_resume;
			host_end_t    m_end;

			bool m_guest_follows;  // the guest was sent the start, maybe in a level before this one
			bool m_waiting;        // something of it couldn't go out yet
		};

		void host_fullgame_level( std::int32_t tick, const char* map, host_level_t& level );
		bool host_fullgame_send( sync_kind_t kind, host_level_t& level );

		host_fullgame_t m_host_fullgame{ };
		run_id_t        m_sent_run{ };  // the last run a guest was sent

		// the guest's view of the host's fullgame run, applied in order.
		struct guest_fullgame_t {
			bool          m_known;
			std::uint32_t m_session;
			std::uint32_t m_attempt;

			// its start, and whether the timer has it.
			bool         m_start;
			run_id_t     m_id;  // zeros: its host sends none
			std::int32_t m_start_tick;
			char         m_category[ max_store_split_name ];
			bool         m_start_applied;
			bool         m_reconnected;

			// its splits: a split waits for the start.
			std::array< guest_split_t, max_store_splits > m_splits;
			std::size_t                                   m_applied;

			// the latest level line: it waits for the splits before it.
			bool         m_level;
			bool         m_level_resume;  // the latest is the host's resume line
			bool         m_level_applied;
			std::int32_t m_level_splits;
			std::int32_t m_level_ticks;
			std::int32_t m_level_tick;
			char         m_level_map[ max_store_map ];

			// its stop: it waits for every split.
			bool         m_stop;
			std::int32_t m_stop_ticks;
			bool         m_stop_finished;
			std::int32_t m_stop_splits;
			bool         m_stop_applied;
		};
		guest_fullgame_t m_guest_fullgame{ };

		// the partner's PB for the chamber, see partner_pb_ticks.
		std::int32_t                                 m_partner_pb{ no_time };
		std::array< std::int32_t, max_store_splits > m_partner_splits{ };
		std::size_t                                  m_partner_split_count{ };
	};
}
