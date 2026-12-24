#pragma once

#include "config.h"
#include "config_file.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// what stands behind Config (config.h): the settings and their values (config.cpp), and the files they are kept in
// (config_storage.cpp). everything but the file writes runs on the game thread, so reads are an index into m_entries
// and never allocate or lock.

namespace p2sr {
	struct Config::impl_t {
		// a value the setting takes in one place.
		struct variant_t {
			std::string m_place;
			double      m_value;
			std::string m_text;
		};

		// a setting and what it is set to.
		struct entry_t {
			setting_info_t           m_info;
			double                   m_value;
			std::string              m_text;
			std::vector< variant_t > m_variants;

			// its lines whose value doesn't fit it, such as a newer client's. they are written back until the
			// setting, or the list of its values by place, is changed.
			std::vector< ini_line_t > m_unfit;

			// the stand-in for the saved value (set_override).
			double m_override;
			bool   m_overridden;

			// what the getters return: the stand-in while there is one.
			double read( ) const noexcept {
				return m_overridden ? m_override : m_value;
			}
		};

		struct listener_t {
			listener_fn_t m_function;
			void*         m_context;
		};

		// the file a line was read from.
		enum class origin_t : std::uint8_t {
			settings,
			state,
			legacy,  // config.ini, before the move
		};

		// a file line kept for a setting that isn't added (yet).
		struct kept_line_t {
			ini_line_t m_line;
			origin_t   m_origin;
		};

		// one save for the worker: both files' text, formatted by save( )'s caller, and whether the old file moves into
		// backups/ once both are written. each file is replaced through a temporary flushed to disk and a rename, so a
		// crash or a power cut mid-write leaves the old one whole.
		struct job_t {
			std::filesystem::path m_folder;
			std::string           m_settings;
			std::string           m_state;
			bool                  m_migrate;
			std::uint32_t         m_legacy_version;
		};

		// one setting settings.ini lists, and where.
		struct item_t {
			std::string    m_page;
			const char*    m_section;
			std::uint64_t  m_rank;
			const entry_t* m_entry;
		};

		// where state.ini writes a name: [cm] board_tab for cm.board_tab.
		struct state_key_t {
			std::string m_section;
			std::string m_name;
		};

		~impl_t( );

		// -- the settings: config.cpp --

		entry_t*       find( setting_id_t setting ) noexcept;
		const entry_t* find( setting_id_t setting ) const noexcept;

		double number( setting_id_t setting, setting_type_t type ) const noexcept;
		bool   set_number( setting_id_t setting, setting_type_t type, double value );
		void   notify( setting_id_t setting );

		static bool        stores_text( const setting_info_t& info ) noexcept;
		static bool        bounded( const setting_info_t& info ) noexcept;
		static bool        in_range( const setting_info_t& info, double value ) noexcept;
		static bool        offered( const setting_info_t& info, const char* id ) noexcept;
		static bool        can_override( const setting_info_t& info, double value ) noexcept;
		static bool        can_take( const setting_info_t& info, const setting_variant_t& variant ) noexcept;
		static bool        same_variant( const variant_t& left, const variant_t& right );
		static double      default_number( const setting_info_t& info ) noexcept;
		static const char* default_text( const setting_info_t& info ) noexcept;
		static void        reset_entry( entry_t& entry );
		static void        drop_unfit( entry_t& entry, bool placed );

		// -- the files: config_storage.cpp --

		// reading.
		bool               read_ini( const char* name, std::uint32_t newest, origin_t origin, std::vector< kept_line_t >& lines );
		bool               read_legacy( std::vector< kept_line_t >& lines );
		void               apply_document( std::vector< kept_line_t > lines );
		static bool        read_value( const setting_info_t& info, const ini_line_t& line, double& value, std::string& text );
		static void        apply_lines( entry_t& entry, const std::vector< kept_line_t >& lines );
		static bool        misplaced( const entry_t& entry, const std::vector< kept_line_t >& lines );
		static std::string active( const entry_t& entry );

		// the files' text.
		std::string                format_settings( ) const;
		std::string                format_state( ) const;
		std::vector< item_t >      settings_items( ) const;
		std::vector< std::string > settings_pages( const std::vector< item_t >& items ) const;
		std::vector< std::string > state_sections( ) const;
		static std::string         kept_section( const kept_line_t& kept );
		static state_key_t         state_key( const std::string& name );
		static bool                at_default( const entry_t& entry );
		static bool                written( const entry_t& entry );

		static void append_value( std::string& out, const setting_info_t& info, double value, const std::string& text );
		static void append_lines( std::string& out, const entry_t& entry, const char* key );
		static void append_kept( std::string& out, const ini_line_t& line, const std::string& key );

		// writing, on the worker.
		void        run( );
		void        wait_idle( );
		static bool write( const job_t& job );

		std::vector< entry_t >                  m_entries;
		std::array< listener_t, max_listeners > m_listeners{ };

		// how settings.ini is ordered (set_file_order).
		file_order_fn_t m_order{ };
		void*           m_order_context{ };

		// the files, and the lines whose setting isn't added. those are written back, so a mod that isn't
		// loaded keeps its settings.
		std::filesystem::path      m_folder;
		std::vector< kept_line_t > m_unknown;
		std::vector< std::string > m_skipped;       // what the last load couldn't read
		bool                       m_read_only{ };  // a file we must not write over
		bool                       m_dirty{ };      // something changed since the last save
		bool                       m_migrate{ };    // config.ini is still to be moved
		std::uint32_t              m_legacy_version{ };

		// the writer, guarded by m_mutex.
		std::thread             m_worker;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		std::condition_variable m_idle;
		job_t                   m_pending;
		bool                    m_has_pending{ };
		bool                    m_writing{ };
		bool                    m_stop{ };
		std::atomic< bool >     m_failed{ };  // the last write didn't work: the next save( ) tries again
	};
}
