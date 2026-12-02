#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the layout of the verification data in a demo (#583): SourceAutoRecord's,
// byte for byte where verifier tools read it (mdp), so they read the
// client's demos as they read SAR's (decisions log, 2026-12-02). SAR is a
// reference only; this is written from the layout, not from its code.
//
// every message is custom data with callback 0 (the only callback the stock
// game has, the coop radial menu's): 8 cursor bytes, then a type byte and
// the message. what the client knows and SAR has no type for (the client,
// its mode and run status, feature rows, timer events) goes in SAR's
// variable message (0x02) under names starting with "p2sr_", which tools
// list like any other variable. the demo checksum is SAR's first one
// (0xFF), the last 31 bytes of the file, after the stop: a CRC-32 of the
// file before it and the CRC-32 of the client's binaries where SAR puts
// its own. Everything that builds or reads the bytes is here, so another
// layout would be this file only.
namespace p2sr::demos::stamp {
	// SAR's message types (the first byte after the cursor).
	enum message_t : std::uint8_t {
		message_timescale         = 0x01,
		message_variable          = 0x02,  // name, value: the start's snapshot and the client's p2sr_ entries
		message_entity_input      = 0x03,
		message_entity_input_slot = 0x04,
		message_portal_placement  = 0x05,
		message_cm_flags          = 0x06,
		message_crouch_fly        = 0x07,
		message_pause             = 0x08,  // u32 ticks paused, u8 timed
		message_wait_run          = 0x09,
		message_speedrun_time     = 0x0a,  // a finished run's splits
		message_timestamp         = 0x0b,  // u16 year, u8 month (0-11), day, hour, minute, second; UTC
		message_file_checksum     = 0x0c,  // u32 CRC-32, path
		message_hwait_run         = 0x0d,
		message_entity_serial     = 0x0e,
		message_frametime         = 0x0f,
		message_queued_command    = 0x10,
		message_vpk_checksum      = 0x11,
		message_speedrun_reset    = 0x12,  // a run that didn't finish, as 0x0a
		message_speedrun_id       = 0x13,
		message_vscript_checksum  = 0x14,
		message_signed_checksum   = 0xfe,  // SAR's signed checksum; the client can't make one
		message_checksum          = 0xff,  // u32 demo CRC-32, u32 client binaries' CRC-32
	};

	// the cursor bytes every message leads with.
	inline constexpr std::size_t cursor_bytes{ 8 };

	// the checksum frame: command, tick, slot, callback, size, cursor, then
	// the 9-byte message. it is the file's last 31 bytes.
	inline constexpr std::size_t checksum_frame_size{ 1 + 4 + 1 + 4 + 4 + cursor_bytes + 9 };

	// the most bytes one message takes (the recorder's write limit).
	inline constexpr std::size_t max_message{ 2048 };

	// names of the client's own entries in variable messages.
	inline constexpr const char* client_entry{ "p2sr_client" };             // "P2SR Client <version>"
	inline constexpr const char* binaries_entry{ "p2sr_client_checksum" };  // the binaries' CRC-32, 8 hex digits
	inline constexpr const char* mode_entry{ "p2sr_mode" };                 // "run" or "practice"
	inline constexpr const char* run_status_entry{ "p2sr_run_status" };     // run_status_name( )
	inline constexpr const char* feature_prefix{ "p2sr_feature_" };         // + row name: "<value> <active|off|unavailable> <run status>"
	inline constexpr const char* timer_entry{ "p2sr_timer" };               // "<event> <UTC time> <fields>", see timer_text

	// one message being built, in a fixed buffer: nothing allocates.
	class MessageWriter {
	public:
		explicit MessageWriter( message_t type ) noexcept;

		void byte( std::uint8_t value ) noexcept;
		void u16( std::uint16_t value ) noexcept;
		void u32( std::uint32_t value ) noexcept;
		// with its terminator.
		void text( const char* value ) noexcept;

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

	// the messages the client writes.
	MessageWriter variable( const char* name, const char* value ) noexcept;
	MessageWriter timestamp( std::int64_t unix_time ) noexcept;
	MessageWriter file_checksum( std::uint32_t crc, const char* path ) noexcept;
	MessageWriter pause( std::uint32_t ticks, bool timed ) noexcept;

	// a run's result: each segment a split of its own with one segment, as
	// SAR writes a run without subsplits, and no category rules.
	struct segment_t {
		const char*  m_name;
		std::int32_t m_ticks;
	};
	MessageWriter speedrun( bool finished, const segment_t* segments, std::size_t count ) noexcept;

	// a timer entry's value: "<event> <yyyy-mm-dd hh:mm:ss.mmm UTC>" and the
	// fields after it, space separated.
	void timer_text( char* out, std::size_t size, const char* event, std::int64_t unix_milliseconds, const char* fields ) noexcept;

	// the checksum frame for a file whose bytes so far have demo_crc.
	std::array< std::uint8_t, checksum_frame_size > checksum_frame( std::uint32_t demo_crc, std::uint32_t client_crc ) noexcept;

	// appends the checksum frame to a finished demo; not on the game
	// thread (it reads the whole file). false when it can't be read or
	// written.
	bool seal_file( const std::string& path, std::uint32_t client_crc );

	// ---- reading -----------------------------------------------------------------

	enum class checksum_t {
		missing,  // no checksum at the end
		valid,    // it matches the file before it
		invalid,  // the file was changed after it was written
	};

	// one message as the reader shows it: a variable's name and value, a
	// file's path and CRC, and so on, at the demo's tick.
	struct entry_t {
		std::int32_t m_tick;
		message_t    m_type;
		std::string  m_name;
		std::string  m_value;
		bool         m_change;  // after the recording's start: a change, not the snapshot
	};

	struct report_t {
		bool                   m_demo{ };  // a Portal 2 demo that could be read to its end
		checksum_t             m_checksum{ checksum_t::missing };
		std::uint32_t          m_stored_crc{ };     // the checksum's demo CRC
		std::uint32_t          m_computed_crc{ };   // the file's before it
		std::uint32_t          m_client_crc{ };     // the checksum's second value
		bool                   m_sar_signature{ };  // SAR's signed checksum is there (not checked here)
		std::vector< entry_t > m_entries;
		std::size_t            m_unknown{ };  // custom data that isn't any message above
	};

	// every message in a demo's bytes and whether its checksum holds.
	bool read( const std::uint8_t* bytes, std::size_t size, report_t& report );
	bool read_file( const std::string& path, report_t& report );

	// the last value of a variable entry, or null.
	const entry_t* find( const report_t& report, const char* name ) noexcept;
}
