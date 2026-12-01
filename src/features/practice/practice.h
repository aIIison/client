#pragma once

#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "hotkeys/hotkeys.h"
#include "practice_logic.h"

#include <cstddef>
#include <cstdint>

// the practice tools (task 3.6): bookmarks, savestates, noclip, timescale
// and segment loops, each behind its practice_only row (teleports,
// savestates, noclip, timescale, segment_loops). Every tool checks run mode
// first (run_mode::require_practice) and is unavailable on a coop guest,
// where the server isn't in this process; as host it moves the host's own
// player and changes the partner's game too, which practice mode allows.
// Savestates are the game's own save and load; the engine keeps their files
// in <user data>/savestates (#208). Noclip and timescale are the game's
// own commands and need sv_cheats, which the tools turn on only in practice
// mode; switching to run mode puts noclip, host_timescale and sv_cheats back
// as they were. Nothing runs per frame unless a segment loops. Everything on
// the game thread.
namespace p2sr::practice {
	inline constexpr const char* bookmark_save_key_setting{ "bookmark_save_key" };
	inline constexpr const char* bookmark_load_key_setting{ "bookmark_load_key" };
	inline constexpr const char* segment_key_setting{ "segment_key" };
	// #269: the rest of the tools without the console.
	inline constexpr const char* bookmark_slot_setting{ "bookmark_slot" };
	inline constexpr const char* noclip_key_setting{ "noclip_key" };
	inline constexpr const char* timescale_key_setting{ "timescale_key" };
	inline constexpr const char* timescale_setting{ "practice_timescale" };
	inline constexpr const char* loop_key_setting{ "segment_loop_key" };
	// #208: savestates, the game's own save and load kept in the user data.
	inline constexpr const char* savestate_save_key_setting{ "savestate_save_key" };
	inline constexpr const char* savestate_load_key_setting{ "savestate_load_key" };
	inline constexpr const char* savestate_slot_setting{ "savestate_slot" };
	// #309: a loop between two of the map's split zones, picked in Settings.
	inline constexpr const char* split_loop_key_setting{ "split_loop_key" };
	inline constexpr const char* split_loop_start_setting{ "split_loop_start" };
	inline constexpr const char* split_loop_end_setting{ "split_loop_end" };

	using print_fn_t = void ( * )( void* context, const char* line );

	struct practice_sources_t {
		Events*             m_events;
		Config*             m_config;
		hotkeys::Hotkeys*   m_hotkeys;  // null: no keys
		const game_state_t* m_state;
		const char*         m_user_data;   // where the split trigger sets are
		const char*         m_savestates;  // <user data>/savestates, where the engine keeps them (#208); null: none

		// the engine, through the client.
		bool ( *m_run )( void* context, const char* command );
		// moves the local player; null arguments keep that part. null: no teleports.
		bool ( *m_teleport )( void* context, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		// an engine console variable as a number; false when it isn't there.
		bool ( *m_cvar )( void* context, const char* name, float& value );
		void ( *m_toast )( void* context, const char* text );  // may be null
		run_mode_t ( *m_mode )( void* context );
		// the row is switched on and its feature available, whatever the mode.
		bool ( *m_row )( void* context, feature_t row );
		void* m_context;
	};

	class Practice {
	public:
		Practice( ) = default;
		~Practice( );
		Practice( const Practice& )            = delete;
		Practice& operator=( const Practice& ) = delete;

		// adds the key settings, binds them and listens to mode changes and
		// map loads. false when any of that failed.
		bool install( const practice_sources_t& sources );
		void remove( );

		// the console commands; arguments[ 0 ] is the command's name.
		// p2sr_bookmark save|load [1-9]
		void bookmark( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_savestate save|load [1-9]: the game's own save and load
		// under the slot's savestate name (savestate_name).
		void savestate( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_noclip [0|1]: toggles without an argument.
		void noclip( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_timescale <0.1 to 10>
		void timescale( int count, const char* const* arguments, print_fn_t print, void* context );
		// p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop
		// (a split name may be "first", or "next" for the end: see SplitZones)
		void segment( int count, const char* const* arguments, print_fn_t print, void* context );

		bool looping( ) const noexcept {
			return m_loop.running( );
		}

		// for tests: put back what the tools changed, as switching to run mode does.
		void restore( );

	private:
		static void on_mode( void* context, const mode_changed_event_t& event );
		static void on_map( void* context, const map_loaded_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_save_key( void* context );
		static void on_load_key( void* context );
		static void on_savestate_save_key( void* context );
		static void on_savestate_load_key( void* context );
		static void on_segment_key( void* context );
		static void on_noclip_key( void* context );
		static void on_timescale_key( void* context );
		static void on_loop_key( void* context );
		static void on_split_loop_key( void* context );
		// a key's message: the console, and a toast the player sees.
		static void key_say( void* context, const char* line );

		// whether the tool may act now; says why not through print.
		bool allowed( feature_t row, const char* tool, print_fn_t print, void* context ) const;
		// sv_cheats on, remembering what to put back; false when it couldn't.
		bool cheats_on( print_fn_t print, void* context );
		bool save_bookmark( std::size_t slot, print_fn_t print, void* context );
		bool load_bookmark( std::size_t slot, print_fn_t print, void* context );
		bool save_savestate( std::size_t slot, print_fn_t print, void* context );
		bool load_savestate( std::size_t slot, print_fn_t print, void* context );
		// stop_control names the key that ends the loop, for the player.
		bool start_segment( const segment_t& segment, const char* stop_control, print_fn_t print, void* context );
		// the loop between the zone rules named start and end (or the
		// SplitZones choices) of the map's split set.
		bool start_split_segment( const char* start, const char* end, print_fn_t print, void* context );
		// the map's split zones for the Loop start split and Loop end split
		// choices; read from disk, so only on a map load or a key press.
		void         refresh_zones( const char* map );
		bool         to_segment_start( );
		void         stop_segment( );
		setting_id_t key_setting( const char* name, const char* label, const char* description );
		setting_id_t find_or_add( const setting_info_t& info );
		// the bookmark the Save and Load keys use, 1 to 9.
		std::size_t bookmark_slot( ) const noexcept;
		// the savestate the Save and Load savestate keys use, 1 to 9.
		std::size_t savestate_slot( ) const noexcept;

		practice_sources_t m_sources{ };
		bool               m_installed{ };
		Bookmarks          m_bookmarks;
		SegmentLoop        m_loop;
		Restore            m_restore;
		bool               m_listening_frame{ };
		setting_id_t       m_slot_setting{ invalid_setting };
		setting_id_t       m_savestate_slot_setting{ invalid_setting };
		setting_id_t       m_timescale_setting{ invalid_setting };
		SplitZones         m_zones;
		setting_id_t       m_loop_start_setting{ invalid_setting };
		setting_id_t       m_loop_end_setting{ invalid_setting };
	};
}
