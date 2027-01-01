#pragma once

#include "engine/net_channel.h"
#include "game_state.h"
#include "server/entity_list.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the engine bridge's coop decisions (docs/re/coop.md), kept apart
	// from the hooks so the tests can drive them without the game. nothing
	// here allocates.

	// the userinfo setting every P2SR client sets: a P2SR host reads it from its guest, a stock host
	// only stores it. its value is the coop protocol: 1 the first, 2 adds the host swap, 3 sets every
	// link setting at start, 4 adds the guest's requests, 5 savestates, 6 longer runs. from 1 up it is a P2SR client.
	inline constexpr const char*  coop_setting{ "p2sr_coop" };
	inline constexpr std::int32_t coop_protocol{ 6 };

	// the link's userinfo settings (features/coop names each). the engine prints "GetUserSetting: cvar '<name>'
	// unknown." whenever a host reads one its guest never sent (docs/re/coop.md), so from protocol 3 every client sets
	// each to "0", none, before it connects, and a host reads them only from a guest of that protocol or later.
	inline constexpr std::int32_t                 coop_settings_protocol{ 3 };
	inline constexpr const char*                  coop_setting_none{ "0" };
	inline constexpr const char*                  coop_pb_setting{ "p2sr_coop_pb" };
	inline constexpr const char*                  coop_reset_setting{ "p2sr_coop_reset" };
	inline constexpr const char*                  coop_spawn_setting{ "p2sr_coop_spawn" };
	inline constexpr const char*                  coop_restart_setting{ "p2sr_coop_restart" };
	inline constexpr const char*                  coop_swap_setting{ "p2sr_coop_swap" };
	inline constexpr std::array< const char*, 5 > coop_link_settings{
	    coop_pb_setting, coop_reset_setting, coop_spawn_setting, coop_restart_setting, coop_swap_setting };

	// a coop guest's bookmarks: only the host's server can move a player, so a guest
	// asks a host of protocol 4 or later to move its own, with a command the host's
	// server runs (coop_ask_name). the host's answer.
	inline constexpr std::int32_t coop_teleport_protocol{ 4 };
	enum class coop_teleport_answer_t : std::uint8_t {
		done,      // the guest's player is at the spot
		refused,   // the host's Guest bookmarks row is off
		run_mode,  // the host isn't in Practice mode
		off,       // the host's bookmarks are off or unavailable
		busy,      // the host is loading or between maps
		failed,    // the host's server has no player for the guest
	};

	// savestates with an online partner, from protocol 5 on both sides: the host's game saves and loads,
	// also for a guest that asks, and tells its guest, whose timer and splits then follow.
	inline constexpr std::int32_t coop_savestate_protocol{ 5 };

	// what became of a savestate of the host's.
	enum class coop_savestate_news_t : std::uint8_t {
		saved,
		loaded,
		failed,
	};

	// the host's answer to a guest that asked for one.
	enum class coop_savestate_answer_t : std::uint8_t {
		taken,     // it runs in a moment; the news of it follows
		refused,   // the host's Guest savestates row is off
		run_mode,  // the host isn't in Practice mode
		off,       // the host's savestates are switched off
		busy,      // the host is loading, or another savestate waits
		empty,     // nothing is saved there on this map
		failed,    // the host can't, for the reason that comes with it
	};

	// m_why: the reason, for failed; empty otherwise.
	struct coop_savestate_reply_t {
		coop_savestate_answer_t m_answer;
		const char*             m_why;
	};

	// a guest before protocol 6 keeps this many splits of a run. it refuses a line that names a later one or
	// counts more of them, so its host sends it the run without those.
	inline constexpr std::int32_t coop_splits_protocol{ 6 };
	inline constexpr std::int32_t coop_older_splits{ 64 };

	// the guest's commands a P2SR host sends, and only to a guest whose
	// setting it read: the hello once the host knows, then the sync lines.
	inline constexpr const char* coop_hello_name{ "p2sr_coop_hello" };
	inline constexpr const char* coop_sync_name{ "p2sr_coop_sync" };

	// the guest's requests to a P2SR host of protocol 4 or later: a command the guest sends with cmd, which
	// the host's server runs itself (FCVAR_GAMEDLL). a reliable string command, so there is no cap per
	// connection, only the server's limit of sv_quota_stringcmdspersecond (40) string commands a second.
	inline constexpr const char* coop_ask_name{ "p2sr_coop_ask" };

	// the challenge mode end node's model; the node networks as a plain
	// CBaseAnimating, so a guest finds it by this (server.dll's precache).
	inline constexpr const char* cm_end_node_model{ "models/props/stopwatch_finish_line.mdl" };

	// the online guest is the server's second client: edict 2.
	inline constexpr std::int32_t guest_client{ 2 };

	// who plays with us.
	enum class coop_partner_t : std::uint8_t {
		none,         // no coop
		unknown,      // coop, not known yet
		stock,        // the partner doesn't run P2SR (or hasn't said so)
		p2sr,         // the partner runs P2SR and both sides know it
		splitscreen,  // both players on this client
	};

	const char* coop_partner_name( coop_partner_t partner ) noexcept;

	// "host", "guest" or "none".
	const char* coop_role_name( coop_role_t role ) noexcept;

	// the connection to the coop partner as the engine's own net channel
	// measures it (docs/re/coop.md "Connection quality"). reading it
	// sends nothing.
	enum class coop_link_t : std::uint8_t {
		none,     // no coop
		local,    // split screen: both players on this machine
		waiting,  // coop, but no channel to the partner yet (a host before its guest connects)
		online,   // the numbers are the channel's
	};

	// "none", "local", "waiting" or "online".
	const char* coop_link_name( coop_link_t link ) noexcept;

	struct coop_connection_t {
		coop_link_t m_link;
		float       m_latency;  // seconds, the channel's average round trip (net_graph's ping)
		float       m_loss;     // the share of packets from the other side lost, 0 to 1
		float       m_choke;    // the share of the server's updates it held back, 0 to 1
	};

	// the connection from the channel that holds it: a host's to its guest on the
	// server, else the client's own to the server. the same flows as the game's
	// net_graph reads. a number that isn't finite reads 0; the shares stay in 0 to 1.
	coop_connection_t read_coop_connection( coop_role_t role, bool splitscreen,
	                                        sdk::INetChannelInfo* channel ) noexcept;

	// which teams touched the end flags, from the end node's skin: 3 none,
	// 2 the second team only, 1 the first only, 0 both. false for any
	// other skin (not the node, or not coop).
	struct cm_end_flags_t {
		bool m_first;   // coop_team_first touched
		bool m_second;  // coop_team_second touched
	};

	bool cm_end_flags_from_skin( std::int32_t skin, cm_end_flags_t& flags ) noexcept;

	// the same by player, in the server's order: its first player, then the guest.
	std::array< bool, 2 > flags_by_player( const cm_end_flags_t& flags, bool guest_in_first_team ) noexcept;

	// a coop protocol number: a whole number from 1 up, nothing else. false
	// for anything else, the empty value a stock guest has included.
	bool parse_coop_protocol( const char* text, std::int32_t& protocol ) noexcept;

	// a sync line the host may put on the guest's console: not empty, at
	// most max_coop_line characters, printable and without a quote or a
	// semicolon, so it stays one command.
	inline constexpr std::size_t max_coop_line{ 200 };
	bool                         coop_line_safe( const char* text ) noexcept;

	// an entity handle's entity index: its low 16 bits (docs/re/coop.md,
	// "Client entities").
	constexpr std::int32_t handle_index( std::uint32_t handle ) noexcept {
		return static_cast< std::int32_t >( handle & sdk::ENT_ENTRY_MASK );
	}

	// the commands and the variable that time a coop level
	// (docs/re/coop.md "Coop level timing"); all three are client.dll's.
	inline constexpr const char* coop_transition_video_command{ "playvideo_end_level_transition" };
	inline constexpr const char* coop_transition_fadeout_command{ "stop_transition_videos_fadeout" };
	inline constexpr const char* coop_primary_fullscreen_variable{ "ss_force_primary_fullscreen" };

	// the coop loading videos (docs/re/coop.md "The coop loading videos"): the movies the game
	// plays over a coop level change through playvideo_end_level_transition. the client's loading
	// screen covers the load instead, so these never start. any other video plays as before.
	inline constexpr const char* coop_loading_videos[]{ "coop_bots_load", "coop_bots_load_wave", "coop_bluebot_load",
	                                                    "coop_orangebot_load" };
	bool                         coop_loading_video( const char* name ) noexcept;

	// the AMC intro (docs/re/coop.md "The AMC intro"): mp_coop_start's logic_playmovie sends
	// every player "playvideo_exitcommand_nointerrupt coop_intro end_movie <entity>" once both
	// are in. the client runs stopvideos the moment it opens, as every runner does by hand.
	inline constexpr const char* coop_intro_video_command{ "playvideo_exitcommand_nointerrupt" };
	inline constexpr const char* coop_intro_video{ "coop_intro" };

	// the order of those within a level: it resumes when the variable is first set to 0 after
	// the fadeout, and its transition is the first transition video after that. timed: a coop
	// session out of challenge mode; otherwise nothing is reported.
	class CoopLevelTracker {
	public:
		// the level ended (map change, restart, disconnect): the next one
		// starts over.
		void level_end( ) noexcept;

		// stop_transition_videos_fadeout ran. the server respawns the player a few ticks after it, and a bad connection
		// can bring that respawn first: then the player is alive already. true: the level resumes now.
		bool fadeout( bool alive, bool timed ) noexcept;

		// ss_force_primary_fullscreen was set to value. true: the level
		// resumes now.
		bool fullscreen( std::int32_t value, bool timed ) noexcept;

		// playvideo_end_level_transition ran. true: the level's transition
		// starts now; never before the level resumed.
		bool transition( bool timed ) noexcept;

	private:
		bool resume( bool timed ) noexcept;

		bool m_faded{ };
		bool m_resumed{ };
		bool m_transitioned{ };
	};

	// knows whether the partner runs P2SR. the host reads its guest's setting and says
	// hello once it knows; the guest waits for the hello and takes the partner for
	// stock when none came in stock_after_seconds of play. a role change starts over.
	class CoopPartnerTracker {
	public:
		static constexpr float stock_after_seconds{ 10.0f };

		// the host reads a guest's setting until this many reads in a row
		// didn't say P2SR: each read of a setting a stock guest never sent
		// prints, so after that the guest stays stock until it comes back.
		static constexpr std::uint32_t host_setting_reads{ 30 };

		// once per frame. present: the host sees its guest's player, the
		// guest is in the game itself. now: seconds from any fixed start.
		void frame( coop_role_t role, bool splitscreen, bool present, float now ) noexcept;

		// the host read its guest's setting. true: send the hello now (once
		// per time the guest is there).
		bool host_setting( const char* value ) noexcept;

		// the guest got the host's hello. false when this isn't a guest.
		bool guest_hello( std::int32_t protocol ) noexcept;

		coop_partner_t partner( ) const noexcept {
			return m_partner;
		}

		// the partner's coop protocol; 0 unless the partner runs P2SR.
		std::int32_t protocol( ) const noexcept {
			return m_partner == coop_partner_t::p2sr ? m_protocol : 0;
		}

		// the host may read its guest's setting now.
		bool host_reads_setting( ) const noexcept {
			return m_partner == coop_partner_t::p2sr || m_setting_reads < host_setting_reads;
		}

		// a host may read its guest's link settings: the guest set them all
		// before it connected, so no read makes the engine print.
		bool host_reads_settings( ) const noexcept {
			return m_role == coop_role_t::host && protocol( ) >= coop_settings_protocol;
		}

	private:
		coop_role_t    m_role{ coop_role_t::none };
		bool           m_splitscreen{ };
		coop_partner_t m_partner{ coop_partner_t::none };
		std::int32_t   m_protocol{ };
		bool           m_present{ };
		float          m_present_since{ };
		bool           m_hello_sent{ };
		std::uint32_t  m_setting_reads{ };
	};

	// a coop guest's own buttons: its user commands are read by a server in another process, so the bridge
	// wraps the client's '+' and '-' commands and keeps their state here, per splitscreen slot. two keys
	// may hold a button; one typed at the console counts as a key, and its release lets go of all.
	inline constexpr std::size_t client_button_count{ 9 };
	inline constexpr std::size_t client_button_slots{ 2 };

	// a command's name without its '+' or '-', and its button_* bit.
	struct client_button_t {
		const char*   m_name;
		std::uint32_t m_bit;
	};

	inline constexpr client_button_t client_buttons[ client_button_count ]{
	    { "attack", sdk::IN_ATTACK },
	    { "jump", sdk::IN_JUMP },
	    { "duck", sdk::IN_DUCK },
	    { "forward", sdk::IN_FORWARD },
	    { "back", sdk::IN_BACK },
	    { "use", sdk::IN_USE },
	    { "moveleft", sdk::IN_MOVELEFT },
	    { "moveright", sdk::IN_MOVERIGHT },
	    { "attack2", sdk::IN_ATTACK2 },
	};

	// split screen: the slot whose view the engine draws now, from its active slot,
	// which it sets to each view's own while it draws it (docs/re/world_overlay.md); 0
	// outside split screen, or for a slot that isn't 1.
	std::uint8_t view_slot( bool splitscreen, std::int32_t active_slot ) noexcept;

	// the entity index of a split-screen slot's player: in split screen the
	// slot's own (1 for slot 0, 2 for slot 1); otherwise the local player,
	// whatever the slot.
	std::int32_t slot_player( bool splitscreen, std::int32_t slot, std::int32_t local_player ) noexcept;

	// "+jump" or "-jump": the button's index in client_buttons and whether
	// it goes down. false for any other name.
	bool parse_button_command( const char* name, std::size_t& index, bool& down ) noexcept;

	class ClientButtons {
	public:
		// one button command for a slot. key: the command's first argument,
		// the key code; null or empty when typed at the console.
		void command( std::size_t slot, std::size_t index, bool down, const char* key ) noexcept;

		// the button_* bits held now.
		std::uint32_t held( std::size_t slot ) const noexcept;

		// every bit pressed since the last call, the ones held now included,
		// so a press and release within one frame (a scroll-wheel jump) is
		// still seen; starts the record over.
		std::uint32_t take_seen( std::size_t slot ) noexcept;

	private:
		// a key code holding the button, or typed_key; 0 is free.
		static constexpr std::int32_t typed_key{ -1 };
		std::int32_t                  m_keys[ client_button_slots ][ client_button_count ][ 2 ]{ };
		std::uint32_t                 m_seen[ client_button_slots ]{ };
	};

	// analog movement from held buttons, -1, 0 or 1: what a keyboard sends.
	// a guest has no user command to read the real value from.
	float button_move( std::uint32_t buttons, std::uint32_t positive, std::uint32_t negative ) noexcept;

}
