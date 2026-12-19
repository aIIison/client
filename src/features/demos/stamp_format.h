#pragma once

#include "blake3.h"
#include "demo_signature.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the layout of the verification data in a demo: the speedrun moderators'
// Plugin Demo Data format (#1018, docs/verification.md has the client's
// namespace in full), with the client as the one writer and signer the
// format gives SourceAutoRecord. SAR is a reference only; this is written
// from the format, not from its code.
//
// every message is custom data on callback 0 (the only callback the stock
// game has, the coop radial menu's): the last real cursor (8 bytes), then
// PLUGIN_DATA (0x15), the plugin's name (a length byte, 1 to 16 printable
// ASCII bytes), its format version byte and its data. The client writes
// under its own name, client_name, with each message's type byte first;
// native mods write under the names the moderators assign them, through the
// client (sdk/p2sr_mod.h). The client's loaded-plugin record lists every
// library that can run code in the game: server plugins, the client's own
// libraries and native mods, and the game's own binaries, each with its
// BLAKE3. After the demo's stop comes exactly one PLUGIN_SIGNATURE (0x16):
// every library seen while the file recorded, the client's binaries'
// CRC-32 and an Ed25519 signature over every byte of the file before it.
// SAR's legacy message ids (0x01-0x14, 0xFE, 0xFF) are never written.
// Everything that builds or reads the bytes is here.
namespace p2sr::demos::stamp {
	// the moderators' message ids, the first byte after the cursor.
	inline constexpr std::uint8_t plugin_data_id{ 0x15 };
	inline constexpr std::uint8_t plugin_signature_id{ 0x16 };

	// the format's version the signature block says it follows.
	inline constexpr std::uint8_t spec_version{ 1 };

	// the client's name, proposed to the moderators (they assign names; SAR
	// is reserved), and the version of the layout of its messages below.
	inline constexpr char         client_name[]{ "P2SR" };
	inline constexpr std::uint8_t format_version{ 1 };

	// names are 1 to 16 bytes; these are never another plugin's.
	inline constexpr std::size_t max_name{ 16 };

	// the client's messages: their type byte, first in its data.
	enum message_t : std::uint8_t {
		message_record        = 0x00,  // u8 count, then entries: the loaded-plugin record from here on
		message_record_more   = 0x01,  // u8 count, then entries: more of the record just before
		message_variable      = 0x02,  // name, value: a console variable at the start, then each change (SAR's 0x02)
		message_pause         = 0x08,  // u32 ticks paused, u8 timed (SAR's 0x08), u32 ticks the timer counted (#1341)
		message_speedrun      = 0x0a,  // a finished run's splits (SAR's 0x0a)
		message_timestamp     = 0x0b,  // u16 year, u8 month (0-11), day, hour, minute, second; UTC (SAR's 0x0b)
		message_file          = 0x0c,  // u32 CRC-32, path: a game file runs depend on (SAR's 0x0c)
		message_reset         = 0x12,  // a run that didn't finish, as 0x0a (SAR's 0x12)
		message_client        = 0x20,  // u32 the binaries' CRC-32, build ("release" or "development"), version
		message_mode          = 0x21,  // "run" or "practice"
		message_run_status    = 0x22,  // run_status_name( )
		message_feature       = 0x23,  // row name, "<value> <active|off|unavailable> <run status>"
		message_timer         = 0x24,  // "<event> <UTC time> <fields>", see timer_text
		message_badge         = 0x25,  // the run badge's level class, its reasons ("; " between them, or "none")
		message_test_mode     = 0x26,  // "on" or "off": the session is a game test run (-p2sr_test)
		message_setting       = 0x27,  // name, value: a client setting outside the console, every one at the start, then each change
		message_picture       = 0x28,  // setting name, file (in its folder, '/'), BLAKE3 (32 bytes, zeros: unreadable): a file a setting draws
		message_modpacks      = 0x29,  // u8 count, then modpacks (name, its manifest's BLAKE3 hash): every one mounted from here on, first wins
		message_modpacks_more = 0x2a,  // u8 count, then modpacks: more of the list just before
		message_hash_missing  = 0x2b,  // file (as its record entry names it), reason: a listed library whose hash couldn't be read
		message_run_save      = 0x2c,  // start, u32 ticks, file, BLAKE3 (32 bytes, zeros: unreadable): the save a fullgame run started from
		message_dropped       = 0x2d,  // u32 count, from map, to map: messages the wait across a level change had no room for
		message_input         = 0x30,  // "press <key>" or "release <key>", its Action commands ("; " between them): a key's press or release that ran one (#1342)
		message_place         = 0x31,  // setting, value, place (empty: the row's own value is back), trigger: a value by place holding at the start, or set or taken back by the client (#1339)
	};

	// what a loaded-plugin entry is.
	enum kind_t : std::uint8_t {
		kind_server_plugin = 0,  // plugin_load or an addons/*.vdf: the client blocks these
		kind_registered    = 1,  // the client's own libraries and native mods, under their names
		kind_first_party   = 2,  // a module loaded from the game's own folders: its path in there
	};

	// one loaded library: kind, name (empty for none), file name (a path
	// relative to the game folder, with '/', for a first-party one) and the
	// BLAKE3 of the file, all zeros when it couldn't be read (#1340). on
	// disk: u8 kind, u8 length and the name, u8 length and the file name, 32
	// hash bytes.
	struct plugin_entry_t {
		kind_t          m_kind{ };
		std::string     m_name;
		std::string     m_file;
		blake3_digest_t m_hash{ };

		bool operator==( const plugin_entry_t& other ) const noexcept {
			return m_kind == other.m_kind && m_name == other.m_name && m_file == other.m_file && m_hash == other.m_hash;
		}
	};

	// false for an entry whose file couldn't be hashed: its hash is zeros.
	bool hash_available( const plugin_entry_t& entry ) noexcept;

	// the cursor bytes every message leads with.
	inline constexpr std::size_t cursor_bytes{ 8 };

	// the most bytes one message takes after the cursor (the recorder's
	// write limit): a longer record is split into more messages.
	inline constexpr std::size_t max_message{ 2048 };

	// the most entries a signature block can list (its count is a byte).
	inline constexpr std::size_t max_summary{ 255 };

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

	// PLUGIN_DATA's head: the id, the name and the format version. the data
	// goes after it.
	MessageWriter plugin_data( const char* name, std::uint8_t version ) noexcept;

	// a message of the client's: its head and its type.
	MessageWriter message( message_t type ) noexcept;

	// the client's messages.
	MessageWriter text_message( message_t type, const char* value ) noexcept;
	MessageWriter pair_message( message_t type, const char* first, const char* second ) noexcept;
	MessageWriter variable( const char* name, const char* value ) noexcept;
	MessageWriter setting( const char* name, const char* value ) noexcept;
	MessageWriter picture( const char* setting, const char* file, const blake3_digest_t& digest ) noexcept;
	MessageWriter client( std::uint32_t binaries_crc, const char* build, const char* version ) noexcept;
	MessageWriter timestamp( std::int64_t unix_time ) noexcept;
	MessageWriter file_checksum( std::uint32_t crc, const char* path ) noexcept;
	// a pause: how long it lasted, and the ticks the fullgame timer added for
	// it by its own count (#1341); timed when it added any.
	MessageWriter pause( std::uint32_t ticks, std::uint32_t counted ) noexcept;
	// a key's press or release in Run mode (#1342): its engine name ("SPACE")
	// and the Action commands its bind ran, "; " between them.
	MessageWriter input( bool pressed, const char* key, const char* actions ) noexcept;
	MessageWriter hash_missing( const char* file, const char* reason ) noexcept;
	// how many of the client's messages were dropped while a level change
	// held them (#1345), and between which maps (empty: not known).
	MessageWriter dropped( std::uint32_t count, const char* from, const char* to ) noexcept;
	// a fullgame run's save start (#1344): the start's id ("vault",
	// "container_ride"), the time it gives the run in ticks, the save's file
	// name and its BLAKE3 (zeros when it couldn't be read).
	MessageWriter run_save( const char* start, std::int32_t ticks, const char* file, const blake3_digest_t& digest ) noexcept;

	// a Settings row's value by place (#1339): at a file's start each one
	// holding, and as the client changes the row by itself, each start and
	// end of one with what made it (the map that loaded, the level ending).
	// m_place is its place as the settings file writes it ("cm",
	// "@sp_a1_intro3"); empty when the row's own value comes back.
	struct place_t {
		std::string m_setting;
		std::string m_value;
		std::string m_place;
		std::string m_trigger;
	};
	MessageWriter place( const place_t& place ) noexcept;

	// a mounted modpack (#1013): its name and the BLAKE3 hash of its manifest
	// (modpacks/modpack_approval.h, manifest_hash), the value the approved
	// list is checked by. on disk: the name with its terminator, 32 bytes.
	struct modpack_t {
		std::string     m_name;
		blake3_digest_t m_manifest{ };

		bool operator==( const modpack_t& other ) const noexcept {
			return m_name == other.m_name && m_manifest == other.m_manifest;
		}
	};

	// the mounted modpacks as messages: message_modpacks (a count of 0 for
	// none), then as many message_modpacks_more as they need.
	std::vector< MessageWriter > modpacks( const std::vector< modpack_t >& packs );

	// a run's result: each segment a split of its own with one segment, as
	// SAR writes a run without subsplits, and no category rules.
	struct segment_t {
		const char*  m_name;
		std::int32_t m_ticks;
	};
	MessageWriter speedrun( bool finished, const segment_t* segments, std::size_t count ) noexcept;

	// the loaded-plugin record as messages: message_record, then as many
	// message_record_more as its entries need.
	std::vector< MessageWriter > record( const std::vector< plugin_entry_t >& entries );

	// a timer entry's value: "<event> <yyyy-mm-dd hh:mm:ss.mmm UTC>" and the
	// fields after it, space separated.
	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds, const char* fields ) noexcept;

	// the PLUGIN_SIGNATURE frame that goes after a finished demo's bytes:
	// the summary (at most max_summary entries), the client's binaries'
	// CRC-32 and the signature, with key, over the demo and the block up to
	// the signature.
	std::vector< std::uint8_t > seal( const std::uint8_t* bytes, std::size_t size, const std::vector< plugin_entry_t >& summary, const signature::signing_key_t& key,
	                                  std::uint32_t client_crc );

	// appends that to a demo file the engine closed, signed with this
	// build's key; not on the game thread (it reads the whole file). false
	// when it can't be read or written, doesn't end with the stop, or is
	// sealed already.
	bool seal_file( const std::string& path, const std::vector< plugin_entry_t >& summary, std::uint32_t client_crc );

	// ---- reading: the verifier's steps (docs/verification.md) ----------------------

	enum class signed_t {
		missing,      // no signature block: not recorded by a client that follows the format
		development,  // signed with the development key: never counts as signed
		release,      // signed with the release key
		invalid,      // the demo changed after it was sealed, or its block is malformed
	};

	// one of the client's messages as the reader shows it: a variable's name
	// and value, a file's path and CRC, and so on, at the demo's tick.
	struct entry_t {
		std::int32_t m_tick;
		message_t    m_type;
		std::string  m_name;
		std::string  m_value;
		bool         m_change;  // after the file's first message: a change, not the snapshot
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

	struct report_t {
		bool                            m_demo{ };  // a Portal 2 demo whose frames read to their end
		signed_t                        m_signed{ signed_t::missing };
		std::uint32_t                   m_client_crc{ };  // the signature block's checksum
		std::vector< plugin_entry_t >   m_summary;        // the signature block's
		std::vector< record_t >         m_records;
		std::vector< entry_t >          m_entries;
		std::vector< plugin_message_t > m_plugin_data;
		std::vector< std::string >      m_problems;   // every way the demo breaks the format; empty for a valid one
		std::size_t                     m_legacy{ };  // SAR's legacy messages (0x01-0x14, 0xFE, 0xFF)
	};

	// a demo with a signature that holds and no problem.
	bool valid( const report_t& report ) noexcept;

	// every message in a demo's bytes and whether it follows the format,
	// with the signature checked against keys (the build's trusted keys
	// without them).
	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report, const signature::trusted_keys_t& keys );
	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report );
	bool read_file( const std::string& path, report_t& report );

	// each segment's ticks, in order, of the last finished run a demo
	// carries: the speedrun timer's count as it stopped, SAR's legacy 0x0a
	// (its timer writes it into a run's last demo) or the client's
	// message_speedrun. The timer splits at every demo of a fullgame run, so
	// that is each demo's time under the rules: a save start's time and the
	// fixed cutscenes included, coop's paused ticks left out (#1478). false
	// when the demo has none.
	bool run_segments( const std::uint8_t* bytes, std::size_t size, std::vector< std::int32_t >& ticks );

	// the last of the client's messages of a type (and name, for variables
	// and features), or null.
	const entry_t* find( const report_t& report, message_t type, const char* name = nullptr ) noexcept;

	// a library the signature's summary lists without its hash (#1340), and
	// why, from the client's message about it ("no reason recorded" without one).
	struct missing_hash_t {
		plugin_entry_t m_entry;
		std::string    m_reason;
	};

	// every one of them, in the summary's order: none means every library
	// the demo saw was verified by its hash.
	std::vector< missing_hash_t > missing_hashes( const report_t& report );

	// the presses and releases that ran more than one Action command, which
	// the scripting rules don't allow (#1342): one line each, "tick <n>:
	// press SPACE ran 2 Action commands: +jump; +use".
	std::vector< std::string > input_flags( const report_t& report );

	// "server plugin", "registered" or "first-party".
	const char* kind_name( kind_t kind ) noexcept;
}
