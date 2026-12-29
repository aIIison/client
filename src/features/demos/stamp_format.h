#pragma once

#include "blake3.h"
#include "demo_signature.h"
#include "run_id.h"
#include "told_runs.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the layout of the verification data in a demo: the speedrun moderators' Plugin Demo Data format, written from the
// format in docs/verification.md. everything that builds or reads the bytes is here: message( ) builds one, seal_file(
// ) ends a demo, read_file( ) reads one back.
namespace p2sr::demos::stamp {
	// -- what every message starts with --

	// a message is custom data on callback 0, the coop radial menu's: the only callback the stock game has.
	// it leads with the last real cursor.
	inline constexpr std::size_t cursor_bytes{ 8 };

	// then comes the moderators' message id. SourceAutoRecord's legacy ones (0x01-0x14, 0xFE, 0xFF) are never
	// written.
	inline constexpr std::uint8_t plugin_data_id{ 0x15 };

	// exactly one of these comes after the demo's stop: every library seen while the file recorded, the client's
	// binaries' CRC-32 and an Ed25519 signature over every byte of the file before it.
	inline constexpr std::uint8_t plugin_signature_id{ 0x16 };

	// the format's version the signature block says it follows.
	inline constexpr std::uint8_t spec_version{ 1 };

	// PLUGIN_DATA goes on with the plugin's name (a length byte, 1 to 16 printable ASCII bytes), its format
	// version byte and its data. the client writes under its own name; native mods write under the names the
	// moderators assign them, through the client (sdk/p2sr_mod.h).
	inline constexpr std::size_t max_name{ 16 };

	// the client's name, proposed to the moderators (they assign names; SAR is reserved), and the version of
	// the layout of its messages below.
	inline constexpr char         client_name[]{ "P2SR" };
	inline constexpr std::uint8_t format_version{ 1 };

	// the client's messages: their type byte, first in its data. a plain enum, as its values are the file's bytes.
	enum message_t : std::uint8_t {
		// u8 count, then entries: the loaded-plugin record from here on.
		message_record = 0x00,
		// u8 count, then entries: more of the record just before.
		message_record_more = 0x01,
		// name, value: a console variable at the start, then each change (SAR's 0x02).
		message_variable = 0x02,
		// u32 ticks paused, u8 timed (SAR's 0x08), u32 ticks the timer counted.
		message_pause = 0x08,
		// a finished run's splits (SAR's 0x0a).
		message_speedrun = 0x0a,
		// u16 year, u8 month (0-11), day, hour, minute, second; UTC (SAR's 0x0b).
		message_timestamp = 0x0b,
		// u32 CRC-32, path: a game file runs depend on (SAR's 0x0c).
		message_file = 0x0c,
		// a fullgame run's splits so far, as 0x0a (SAR's 0x12).
		message_splits = 0x12,
		// the fullgame run's id (16 bytes, SAR's 0x13), its store category.
		message_run_id = 0x13,

		// u32 the binaries' CRC-32, build ("release" or "development"), version.
		message_client = 0x20,
		// "run" or "practice".
		message_mode = 0x21,
		// run_status_name( ).
		message_run_status = 0x22,
		// row name, "<value> <active|off|unavailable> <run status>".
		message_feature = 0x23,
		// "<event> <UTC time> <fields>", see timer_text.
		message_timer = 0x24,
		// the run badge's level class, its reasons ("; " between them, or "none").
		message_badge = 0x25,
		// "on" or "off": the session is a game test run (-p2sr_test).
		message_test_mode = 0x26,

		// name, value: a client setting outside the console, every one at the start, then each change.
		message_setting = 0x27,
		// setting name, file (in its folder, '/'), BLAKE3 (32 bytes, zeros: unreadable): a file a setting draws.
		message_picture = 0x28,
		// u8 count, then modpacks (name, its manifest's BLAKE3 hash): every one mounted from here on, first wins.
		message_modpacks = 0x29,
		// u8 count, then modpacks: more of the list just before.
		message_modpacks_more = 0x2a,

		// file (as its record entry names it), reason: a listed library whose hash couldn't be read.
		message_hash_missing = 0x2b,
		// start, u32 ticks, file, BLAKE3 (32 bytes, zeros: unreadable): the save a fullgame run started from.
		message_run_save = 0x2c,
		// u32 count (0: not known), the maps of the first and the last, stream, reason, the first's and the last's moment:
		// messages this demo should have and doesn't. an older client's ends after the maps.
		message_dropped = 0x2d,
		// u8 count, then content mods (id, u8 approved, BLAKE3 of its files, zeros: unreadable): every one loaded.
		message_content_mods = 0x2e,
		// u8 count, then content mods: more of the list just before.
		message_content_mods_more = 0x2f,

		// "press <key>" or "release <key>", its Action commands ("; " between them): a key's press or release
		// that ran one.
		message_input = 0x30,
		// setting, value, place (empty: the row's own value is back), trigger: a value by place holding at the
		// start, or set or taken back by the client.
		message_place = 0x31,
		// u8 count, then the content mods' HUD elements showing from here on (id, "<anchor> at <x> <y>").
		message_content_hud = 0x32,
		// u8 count, then elements: more of the list just before.
		message_content_hud_more = 0x33,

		// moment_text( ), u8 file_part_t: the next message is of that moment, from before the demo could take it.
		message_held = 0x34,
		// "level over" or "stopped": the demo has every message up to here but the dropped ones, and none comes after.
		message_end = 0x35,
		// more splits of the 0x0a or 0x12 just before, laid out the same.
		message_splits_more = 0x36,
		// name, "<word> <value>=<...>": what a piece of the client is really doing (report.h), all at the start, then each
		// change.
		message_state = 0x37,

		// 0x40 to 0x4f: the timing (timing_messages.h).
		// u8 paused, u8 count, then frames (u32 tick, f32 seconds it took, f32 seconds it counted as) the engine clamped.
		message_clamped_frames = 0x40,
		// what a frame is counted under, from the next one on: at the start, then each change.
		message_frame_setup = 0x41,
		// a level's first frame that is played: its length, and what it was counted under.
		message_first_frame = 0x42,
		// a stretch of play that was slower or faster than it should be.
		message_speed = 0x43,
		// how fast the file's play was in all, or that nothing was measured.
		message_measured_speed = 0x44,
		// a pause, or the part of it in this file, and what each clock made of it.
		message_pause_part = 0x45,

		// 0x50 to 0x5f: the game's files, VPKs and scripts (game_stamps.h).

		// u8 count, then what the game looks in for its files from here on (u8 kind, name), first wins.
		message_mounts = 0x50,
		// u8 count, then mounts: more of the list just before.
		message_mounts_more = 0x51,
		// u8 kind, name, reason: a file without a checksum, or a folder whose files the client doesn't know.
		message_unread = 0x52,
		// name, u32 entries, BLAKE3 of its directory file (zeros: unreadable), result: a VPK.
		message_archive = 0x53,
		// u8 count, then entries of the VPK just before (path, u32 CRC-32), as its directory has them.
		message_archive_files = 0x54,
		// result, u32 files with a checksum, u32 without, u32 folders not listed, u32 VPKs with a whole list, u32 without:
		// what the messages above add up to, after the last of them.
		message_files_result = 0x55,
		// machine, u32 number, phase, name, u32 bytes, BLAKE3 (zeros without one), problem: a text the game gave a script
		// machine to compile, under the moment (0x34) it did.
		message_script = 0x56,
		// "observed" or "not observed", reason: whether the client hears of such texts.
		message_script_watch = 0x57,

		// 0x60 to 0x6f: what happens in the level (gameplay_messages.h).

		// what the client sees of it, and why it doesn't see the rest: at the start, then each change.
		message_gameplay_sight = 0x60,
		// map, u32 tick, u8 count, then texts (u8 length, bytes), u8 count, then inputs (u16 ticks after that tick, u8 each
		// for the target's, class', input's and parameter's text, u8 the parameter's kind and, times 16, who set it off).
		message_entity_inputs = 0x61,
		// a portal that is there, was placed, opened or moved, or is gone.
		message_portal = 0x62,
		// a player's crouch fly: how it is at the start, then each beginning and end.
		message_crouch_fly = 0x63,
		// who finished a challenge mode run, and how the client knows; before the timer's finish.
		message_challenge_finish = 0x64,
		// an entity slot got the serial the player asked for.
		message_entity_serial = 0x65,

		// 0x70 to 0x7f: the fullgame run (run_messages.h). each starts with the run's id (16 bytes).
		// the category and the rules it is timed by: in each of its files, and when they change.
		message_run_rules = 0x70,
		// u32 the start's ticks, u32 all visits so far, u32 the first's number, u8 count, then visits (map, u8 end, u32 time
		// here, u32 split, u32 ticks, paused, adjusted and total): each as it ends, and all of them in each further file.
		message_run_visits = 0x71,
		// u8 state, u32 visits, u32 ticks, map, what ended it: at a level's start, a file's end and the run's.
		message_run_state = 0x72,
		// u8 coop role, u8 pairing, the id before the host's came (16 bytes, zeros: none): in each file, and on a change.
		message_run_side = 0x73,

		// 0x80 to 0x8f: what the player and the client did (input_messages.h).
		// why it begins there, the buttons held then, what there was no room for: before all that a demo has from before
		// its recording.
		message_history_start = 0x80,
		// the command, where it came from, what became of it.
		message_command = 0x81,
		// which of the console's commands the client hears of: at the start.
		message_command_sight = 0x82,
		// its number, what it is and did: a custom action ran or ended.
		message_custom_action = 0x83,
		// the buttons that are down: at the start and at the end.
		message_buttons_held = 0x84,
	};

	// -- the loaded-plugin record --

	// the record lists every library that can run code in the game. what an entry of it is, a
	// plain enum as its values are the file's bytes:
	enum kind_t : std::uint8_t {
		kind_server_plugin = 0,  // plugin_load or an addons/*.vdf: the client blocks these
		kind_registered    = 1,  // the client's own libraries and native mods, under their names
		kind_first_party   = 2,  // a module loaded from the game's own folders: its path in there
	};

	// one loaded library. on disk: u8 kind, u8 length and the name, u8 length and the file name, 32 hash bytes.
	struct plugin_entry_t {
		kind_t          m_kind{ };
		std::string     m_name;     // empty for none
		std::string     m_file;     // for a first-party one, a path relative to the game folder, with '/'
		blake3_digest_t m_hash{ };  // the file's BLAKE3, all zeros when it couldn't be read

		bool operator==( const plugin_entry_t& other ) const noexcept {
			return m_kind == other.m_kind && m_name == other.m_name && m_file == other.m_file && m_hash == other.m_hash;
		}
	};

	// false for an entry whose file couldn't be hashed: its hash is zeros.
	bool hash_available( const plugin_entry_t& entry ) noexcept;

	// "server plugin", "registered" or "first-party".
	const char* kind_name( kind_t kind ) noexcept;

	// -- building a message --

	// the most bytes one message takes after the cursor (the recorder's write limit): a longer record is split
	// into more messages.
	inline constexpr std::size_t max_message{ 2048 };

	// a plugin name the format allows: 1 to 16 printable ASCII bytes.
	bool valid_name( const char* name ) noexcept;

	// one message being built, in a fixed buffer: nothing allocates.
	class MessageWriter {
	public:
		MessageWriter( ) = default;

		void byte( std::uint8_t value ) noexcept;
		void u16( std::uint16_t value ) noexcept;
		void u32( std::uint32_t value ) noexcept;
		void bytes( const void* data, std::size_t size ) noexcept;

		// with its terminator.
		void text( const char* value ) noexcept;

		// a length byte, then the text (cut at 255 bytes).
		void short_text( const std::string& value ) noexcept;

		const std::uint8_t* data( ) const noexcept {
			return m_bytes.data( );
		}

		std::size_t size( ) const noexcept {
			return m_size;
		}

		// false once something didn't fit; the message is then not written.
		bool ok( ) const noexcept {
			return !m_full;
		}

	private:
		std::array< std::uint8_t, max_message > m_bytes{ };
		std::size_t                             m_size{ };
		bool                                    m_full{ };
	};

	// PLUGIN_DATA's head: the id, the name and the format version. the data goes after it.
	MessageWriter plugin_data( const char* name, std::uint8_t version ) noexcept;

	// a message of the client's: its head and its type.
	MessageWriter message( message_t type ) noexcept;

	// -- the client's messages --

	// one or two texts after the type.
	MessageWriter text_message( message_t type, const char* value ) noexcept;
	MessageWriter pair_message( message_t type, const char* first, const char* second ) noexcept;

	MessageWriter variable( const char* name, const char* value ) noexcept;
	MessageWriter setting( const char* name, const char* value ) noexcept;
	MessageWriter picture( const char* setting, const char* file, const blake3_digest_t& digest ) noexcept;
	MessageWriter client( std::uint32_t binaries_crc, const char* build, const char* version ) noexcept;
	MessageWriter timestamp( std::int64_t unix_time ) noexcept;
	MessageWriter file_checksum( std::uint32_t crc, const char* path ) noexcept;
	MessageWriter hash_missing( const char* file, const char* reason ) noexcept;

	// a pause: how long it lasted, and the ticks the fullgame timer added for it by its own count; timed when
	// it added any.
	MessageWriter pause( std::uint32_t ticks, std::uint32_t counted ) noexcept;

	// a key's press or release in Run mode: its engine name ("SPACE") and the Action commands its bind ran,
	// "; " between them.
	MessageWriter input( bool pressed, const char* key, const char* actions ) noexcept;

	// when something happened: the wall clock, and the game's last tick on the map loaded then.
	struct moment_t {
		std::int64_t m_unix_milliseconds;
		std::int32_t m_tick;
		char         m_map[ 64 ];
	};

	// "2027-01-05 18:20:01.250 UTC, tick 640 of sp_a1_intro3"; without a map the time alone.
	std::string moment_text( const moment_t& moment );

	// where a message that waited belongs: before the demo's file, to what is so as the file starts, or later in it.
	enum class file_part_t : std::uint8_t {
		before,
		start,
		later,
		count
	};

	// the next message is of this moment, not of the demo's tick.
	MessageWriter held( const moment_t& moment, file_part_t part ) noexcept;

	// messages the demo should have and doesn't: how many (0: not known), of which stream ("timer"), why ("no room"), and
	// the moments of the first and the last.
	MessageWriter dropped( std::uint32_t count, const char* stream, const char* reason, const moment_t& first,
	                       const moment_t& last ) noexcept;

	// the file's last message: its level is over (the recording may have a further file), or the recording stops in it.
	MessageWriter file_end( bool level_over ) noexcept;

	// a fullgame run's save start: the start's id ("vault", "container_ride"), the time it gives the run in
	// ticks, the save's file name and its BLAKE3 (zeros when it couldn't be read).
	MessageWriter run_save( const char* start, std::int32_t ticks, const char* file,
	                        const blake3_digest_t& digest ) noexcept;

	// which fullgame run the demo is of, and its category ("fullgame:sp").
	MessageWriter run_id( const run_id_t& id, const char* category ) noexcept;

	// a Settings row's value by place: each one holding at a file's start, and each start and end of one as
	// the client changes the row by itself.
	struct place_t {
		std::string m_setting;
		std::string m_value;
		std::string m_place;    // as the settings file writes it ("cm", "@sp_a1_intro3"); empty: the row's own value
		std::string m_trigger;  // what made it: the map that loaded, the level ending
	};

	MessageWriter place( const place_t& place ) noexcept;

	// a mounted modpack. on disk: the name with its terminator, 32 bytes.
	struct modpack_t {
		std::string m_name;

		// the BLAKE3 hash of its manifest (modpacks/modpack_approval.h, manifest_hash), the value the approved
		// list is checked by.
		blake3_digest_t m_manifest{ };

		bool operator==( const modpack_t& other ) const noexcept {
			return m_name == other.m_name && m_manifest == other.m_manifest;
		}
	};

	// the mounted modpacks as messages: message_modpacks (a count of 0 for none), then as many
	// message_modpacks_more as they need.
	std::vector< MessageWriter > modpacks( const std::vector< modpack_t >& packs );

	// a loaded content mod. on disk: the id with its terminator, u8 approved, 32 bytes.
	struct content_mod_t {
		std::string     m_id;
		bool            m_approved{ };
		blake3_digest_t m_hash{ };  // of all its files (mods/content_files.h); zeros when they couldn't be read

		bool operator==( const content_mod_t& other ) const noexcept {
			return m_id == other.m_id && m_approved == other.m_approved && m_hash == other.m_hash;
		}
	};

	// a content mod's HUD element on the screen: its id, and where its anchor point is, as fractions of the screen
	// ("top_left at 0.4200 0.0300").
	struct content_element_t {
		std::string m_id;
		std::string m_place;

		bool operator==( const content_element_t& other ) const noexcept {
			return m_id == other.m_id && m_place == other.m_place;
		}
	};

	// each list as messages, as the modpacks'.
	std::vector< MessageWriter > content_mods( const std::vector< content_mod_t >& mods );
	std::vector< MessageWriter > content_hud( const std::vector< content_element_t >& elements );

	// a run's result: each segment a split of its own with one segment, as SAR writes a run without subsplits,
	// and no category rules.
	struct segment_t {
		const char*  m_name;
		std::int32_t m_ticks;
	};

	// message_speedrun or message_splits, then as many message_splits_more as the segments need.
	std::vector< MessageWriter > speedrun( bool finished, const segment_t* segments, std::size_t count );

	// the loaded-plugin record as messages: message_record, then as many message_record_more as its entries need.
	std::vector< MessageWriter > record( const std::vector< plugin_entry_t >& entries );

	// a timer entry's value: "<event> <yyyy-mm-dd hh:mm:ss.mmm UTC>" and the fields after it, space separated.
	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds,
	                 const char* fields ) noexcept;

	// -- the signature --

	// the most entries a signature block can list (its count is a byte).
	inline constexpr std::size_t max_summary{ 255 };

	// the PLUGIN_SIGNATURE frame that goes after a finished demo's bytes: the summary (at most max_summary
	// entries), the client's binaries' CRC-32 and the signature, with key, over the demo and the block up to
	// the signature.
	std::vector< std::uint8_t > seal( const std::uint8_t* bytes, std::size_t size,
	                                  const std::vector< plugin_entry_t >& summary, const signature::signing_key_t& key,
	                                  std::uint32_t client_crc );

	// appends that to a demo file the engine closed, signed with this build's key; not on the game thread (it
	// reads the whole file). false when it can't be read or written, doesn't end with the stop, or is sealed
	// already.
	bool seal_file( const std::string& path, const std::vector< plugin_entry_t >& summary, std::uint32_t client_crc );

	// -- reading: the verifier's steps (docs/verification.md) --

	enum class signed_t {
		missing,      // no signature block: not recorded by a client that follows the format
		development,  // signed with the development key: never counts as signed
		release,      // signed with the release key
		invalid,      // the demo changed after it was sealed, or its block is malformed
	};

	// one of the client's messages as the reader shows it: a variable's name and value, a file's path and CRC,
	// and so on, at the demo's tick.
	struct entry_t {
		std::int32_t m_tick;
		message_t    m_type;
		std::string  m_name;
		std::string  m_value;
		bool         m_change;     // after the file's first message: a change, not the snapshot
		std::string  m_held{ };    // the moment a message that waited is of; empty for one of the demo's tick
		bool         m_before{ };  // it is of before the file: what the file starts with is newer
		bool         m_lacks{ };   // it names messages of before the file that there was no room for
	};

	// a loaded-plugin record, from the tick it was written.
	struct record_t {
		std::int32_t                  m_tick;
		std::vector< plugin_entry_t > m_entries;
	};

	// another plugin's PLUGIN_DATA, its bytes after the head.
	struct plugin_message_t {
		std::int32_t                m_tick;
		std::string                 m_name;
		std::uint8_t                m_version;
		std::vector< std::uint8_t > m_data;
	};

	// all a demo says, and how it says it.
	struct report_t {
		bool m_demo{ };  // a Portal 2 demo whose frames read to their end

		// the signature block's.
		signed_t                      m_signed{ signed_t::missing };
		std::uint32_t                 m_client_crc{ };
		std::vector< plugin_entry_t > m_summary;

		// the messages before the stop.
		std::vector< record_t >         m_records;
		std::vector< entry_t >          m_entries;
		std::vector< plugin_message_t > m_plugin_data;
		std::vector< told_run_t >       m_runs;  // the fullgame runs they tell of

		// what's wrong.
		std::vector< std::string > m_problems;   // every way the demo breaks the format; empty for a valid one
		std::size_t                m_legacy{ };  // SAR's legacy messages (0x01-0x14, 0xFE, 0xFF)
	};

	// every message in a demo's bytes and whether it follows the format, with the signature checked against
	// keys (the build's trusted keys without them).
	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys );
	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report );
	bool read_file( const std::string& path, report_t& report );

	// a demo with a signature that holds and no problem.
	bool valid( const report_t& report ) noexcept;

	// -- what a report says --

	// the last of the client's messages of a type (and name, for variables and features) from the file's start on, or
	// null.
	const entry_t* find( const report_t& report, message_t type, const char* name = nullptr ) noexcept;

	// a library the signature's summary lists without its hash, and why, from the client's message about it
	// ("no reason recorded" without one).
	struct missing_hash_t {
		plugin_entry_t m_entry;
		std::string    m_reason;
	};

	// every one of them, in the summary's order: none means every library the demo saw was verified by its hash.
	std::vector< missing_hash_t > missing_hashes( const report_t& report );

	// whether the demo has every message the client had for it, apart from whether its signature holds.
	enum class history_t {
		complete,
		incomplete,  // it says what is missing (message_dropped, message_history_start)
		unknown,     // no message_end closes it: an older client's, or its last messages are missing
	};

	history_t history( const report_t& report ) noexcept;

	// the presses and releases that ran more than one Action command, which the scripting rules don't allow:
	// one line each, "tick <n>: press SPACE ran 2 Action commands: +jump; +use".
	std::vector< std::string > input_flags( const report_t& report );

	// -- a run's demo times --

	// the timer splits at every demo of a fullgame run, so a segment is that demo's time under the rules: a save
	// start's time and the fixed cutscenes included, coop's paused ticks left out.

	// each segment's ticks, in order, of the last finished run a demo carries: SAR's legacy 0x0a (its timer
	// writes it into a run's last demo) or the client's message_speedrun. false when the demo has none.
	bool run_segments( const std::uint8_t* bytes, std::size_t size, std::vector< std::int32_t >& ticks );
}
