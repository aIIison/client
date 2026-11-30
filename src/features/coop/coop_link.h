#pragma once

#include "coop_logic.h"
#include "events.h"
#include "game_state.h"
#include "store.h"
#include "timer/timer.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the coop link (#104, docs/re/coop.md "Timer and split sync"): when both
// coop players run the client, the host's challenge mode timer is the one
// both show. the host sends its start, splits and stop as sync lines over the
// channel #103 opened (EngineBridge::send_coop_sync, only to a guest that
// said hello); the guest's timer follows them (Timer::follow_*). each player
// also shares its PB for the chamber, the host in its lines and the guest in
// a userinfo setting the host reads, so each side can compare the shared run
// with the partner's PB. a handful of lines per attempt, nothing per frame,
// and nothing ever goes to a stock partner. the protocol is the free
// functions below plus Link's state, so the tests run it over a fake channel.
namespace p2sr::coop {
	// the userinfo setting each P2SR player keeps its PB for the chamber in,
	// once both know each other: "<map>,<pb>,<split 0>,<split 1>,...", ticks,
	// -1 for none, the map escaped like a token. set once per change of map
	// or PB (docs/re/coop.md: a connection takes at most 1000 settings).
	inline constexpr const char* pb_setting{ "p2sr_coop_pb" };
	inline constexpr std::size_t max_pb_setting{ 200 };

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
	enum class sync_kind_t : std::uint8_t {
		start,
		split,
		stop,
	};

	struct sync_line_t {
		sync_kind_t   m_kind;
		std::uint32_t m_session;
		std::uint32_t m_attempt;
		std::int32_t  m_tick;                          // start: the server tick the attempt started on
		std::int32_t  m_index;                         // split: 0 for the attempt's first
		std::int32_t  m_ticks;                         // split: the run's time at it; stop: the final time
		std::int32_t  m_pb_ticks;                      // start: the host's PB; split: the host's PB time at this split; no_time without
		std::int32_t  m_splits;                        // stop: how many splits the attempt had
		bool          m_finished;                      // stop: reached the end
		char          m_name[ max_store_split_name ];  // split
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
	std::size_t format_pb_setting( const char* map, std::int32_t pb_ticks, const split_t* splits, std::size_t count, char* buffer, std::size_t size ) noexcept;

	// the partner's PB from its setting, only when it is for this map.
	// split times beyond capacity are dropped.
	bool parse_pb_setting( const char* value, const char* map, std::int32_t& pb_ticks, std::int32_t* splits, std::size_t capacity, std::size_t& count ) noexcept;

	// ---- the link ----------------------------------------------------------------

	// what the link uses; Link::install takes it. the functions are the
	// engine bridge's coop channel (#103) in the client, fakes in the tests.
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
		using print_fn_t = void ( * )( void* context, const char* line );
		void print_status( print_fn_t print, void* context ) const;

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_timer_start( void* context, const timer_start_event_t& event );
		static void on_timer_split( void* context, const timer_split_event_t& event );
		static void on_timer_finish( void* context, const timer_finish_event_t& event );
		static void on_timer_reset( void* context, const timer_reset_event_t& event );

		// the partner runs the client and the link is on, as role.
		bool linked( coop_role_t role ) const;

		// a role change starts over.
		void follow_role( );

		// the host: sends what the guest hasn't had of the running attempt.
		void host_flush( );
		bool host_send( const sync_line_t& line );
		void host_stop( std::int32_t ticks, bool finished );

		// the guest: applies what it has of the host's attempt, in order.
		void guest_advance( );

		// shares this player's PB once per change; the host reads the guest's.
		void publish_pb( );
		void read_partner_pb( );
		void clear_partner_pb( );

		std::atomic_bool m_enabled{ true };
		link_sources_t   m_sources{ };
		coop_role_t      m_role{ coop_role_t::none };
		std::uint32_t    m_lines{ };
		std::uint32_t    m_dropped{ };
		char             m_published[ max_pb_setting + 1 ]{ };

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

		// the partner's PB for the chamber, see partner_pb_ticks.
		std::int32_t                                 m_partner_pb{ no_time };
		std::array< std::int32_t, max_store_splits > m_partner_splits{ };
		std::size_t                                  m_partner_split_count{ };
	};
}
