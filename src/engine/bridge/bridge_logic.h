#pragma once

#include "engine/trace.h"
#include "game_state.h"
#include "materialsystem/material_system.h"
#include "server/datamap.h"
#include "server/user_command.h"
#include "server/variant.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace p2sr {

	// the engine bridge's decisions, kept apart from the hooks so the tests
	// can drive them without the game. nothing here allocates.

	// the whole ticks a timer value counts, rounded to the nearest tick: the
	// game adds one interval per tick, so float error never reaches half a tick.
	std::int32_t ticks_from_seconds( float seconds, float interval ) noexcept;

	// copy a map name the way game_state_t keeps it: without a leading
	// "maps/" and a trailing ".bsp", with '/' separators, cut to fit.
	void copy_map_name( const char* name, char* out, std::size_t size ) noexcept;

	// an input's parameter as text: strings as they are, numbers in the
	// shortest form, vectors and colours as space-separated parts, and
	// empty for no value or one that has no text form.
	void format_variant( const sdk::variant_t& value, char* out, std::size_t size ) noexcept;

	// whether this input is the one the level's exit gives the game's statistics: the game
	// writes the challenge mode time with it, also in the chambers without end flags.
	bool ends_level( const char* class_name, const char* input ) noexcept;

	// what one call to CmTimerTracker changed; a stop and then a start can
	// both happen in one call. a start without a stop while it runs is the
	// same attempt counted again from zero.
	struct cm_timer_change_t {
		bool         m_stopped;
		std::int32_t m_stop_tick;
		std::int32_t m_ticks;  // the time the game's timer counted, in ticks
		bool         m_finished;
		bool         m_started;
		std::int32_t m_start_tick;
	};

	// follows the game's challenge mode timer: the player's seconds-taken statistic, which
	// the server adds to every tick and submits when the chamber is done. sampled once per
	// server tick, it says where the timer started and stopped (docs/re/engine_events.md).
	class CmTimerTracker {
	public:
		// one server tick. the timer starts once the value counts in a
		// challenge mode map. a value that drops while it runs counts the
		// same attempt again from zero: a start without a stop.
		cm_timer_change_t sample( bool challenge_mode, float seconds, std::int32_t tick, float interval ) noexcept;

		// the player reached the end flags with this value: the chamber is done.
		cm_timer_change_t finish( float seconds, std::int32_t tick, float interval ) noexcept;

		// the player reached the level's exit with this value: an attempt that still runs is done there,
		// and nothing starts until the next level, as the value can drop a little on the way out.
		cm_timer_change_t exit( float seconds, std::int32_t tick, float interval ) noexcept;

		// the chamber is done and the game counted this many ticks: a coop
		// guest learns them from ScoreboardTempUpdate (coop_logic.h).
		cm_timer_change_t finish_ticks( std::int32_t ticks, std::int32_t tick ) noexcept;

		// the level ends; a running attempt stops unfinished.
		cm_timer_change_t level_end( std::int32_t tick ) noexcept;

		// a coop guest's host loaded a savestate: if the value jumps within the next
		// seconds, up or down, that one's time came back and no attempt starts or ends.
		void expect_load( ) noexcept {
			m_load_wait = load_seconds;
		}

		// real time between two samples, which come at any frame rate.
		void time_passed( float seconds ) noexcept {
			m_load_wait = ( std::max )( m_load_wait - seconds, 0.0f );
		}

		bool running( ) const noexcept {
			return m_running;
		}

		// the ticks the running timer has counted; -1 when it isn't running.
		std::int32_t ticks( ) const noexcept {
			return m_running ? m_ticks : -1;
		}

	private:
		// the guest's game follows a load in about half a second.
		static constexpr float load_seconds{ 5.0f };

		cm_timer_change_t stop( std::int32_t tick, bool finished ) noexcept;

		// this sample is the time a host's load brought back.
		bool loaded( float seconds ) noexcept;

		bool         m_running{ };
		bool         m_finished{ };   // the chamber is done; waits for a reset or a new level
		bool         m_leaving{ };    // past the level's exit; waits for a new level
		float        m_load_wait{ };  // for how many more seconds a jump may be a load's
		float        m_seconds{ };    // the last value seen
		std::int32_t m_ticks{ };      // the last value seen, in ticks
	};

	// the game's own start of a coop run (docs/re/coop.md "The run's start"),
	// kept until the server tick a recorded partner's run started at: a map's
	// timers and moving things run from its load, so they are as far as in the run.
	class RunStartHold {
	public:
		// the tick to keep it until: later than any for until it is known, -1 for none.
		void want( std::int32_t tick ) noexcept {
			m_wanted = tick;
		}

		std::int32_t wanted( ) const noexcept {
			return m_wanted;
		}

		// the game starts the run: true to keep it for later.
		bool keep( void* rules, std::int32_t tick ) noexcept {
			m_started = m_wanted <= tick;
			m_rules   = m_started ? nullptr : rules;

			return !m_started;
		}

		// the kept start that is due, once; null for none.
		void* due( std::int32_t tick ) noexcept {
			if( !m_rules || m_wanted > tick )
				return nullptr;

			m_started = true;
			return std::exchange( m_rules, nullptr );
		}

		// kept for a while yet: the game may run faster until shortly before, and while a frame of that many ticks
		// can't run past it.
		bool hurries( std::int32_t tick, std::int32_t frame_ticks ) const noexcept {
			return m_rules && !m_plays && m_wanted != ( std::numeric_limits< std::int32_t >::max )( ) &&
			       m_wanted - tick > ( std::max )( unhurried_ticks, frame_ticks );
		}

		// what is left of the wait is the player's, at normal speed: an instant restart lands them in it.
		void play_rest( ) noexcept {
			m_plays = true;
		}

		// the run is to start later: the timer counts since the first player
		// was in, and the start sets it to zero.
		bool waits( ) const noexcept {
			return m_wanted >= 0 && !m_started;
		}

		void level_end( ) noexcept {
			m_rules   = nullptr;
			m_started = false;
			m_plays   = false;
		}

		// back in a savestate: what the level had, with the tick wanted now.
		void restore( const RunStartHold& saved ) noexcept {
			m_rules   = saved.m_rules;
			m_started = saved.m_started;
			m_plays   = saved.m_plays;
		}

	private:
		static constexpr std::int32_t unhurried_ticks{ 30 };

		std::int32_t m_wanted{ -1 };
		void*        m_rules{ };
		bool         m_started{ };
		bool         m_plays{ };
	};

	// tells when a player starts to crouch fly: the game counts them as in a
	// funnel's beam, but they hold no beam (docs/re/map_triggers.md). the
	// bridge samples it once per server tick and player.
	class CrouchFlyTracker {
	public:
		// true on the tick the fly starts.
		bool sample( std::int32_t beam_count, std::uint32_t beam_handle ) noexcept {
			const bool flying  = beam_count > 0 && beam_handle == invalid_handle;
			const bool started = flying && !m_flying;
			m_flying           = flying;

			return started;
		}

	private:
		static constexpr std::uint32_t invalid_handle{ 0xffffffff };

		bool m_flying{ };
	};

	// the level lifecycle from the client's level hooks and a look at the engine every frame:
	// map_loaded once a map's entities are in, level_start once the game runs it, level_end
	// when it shuts down, and restart when the same map comes back without a trip to the menu.
	class LevelTracker {
	public:
		// the client loaded the map's entities. true: fire map_loaded.
		bool map_loaded( const char* map ) noexcept;

		// once per frame. true: fire level_start, with restart first when set.
		bool frame( bool connected, bool in_game, bool loading, bool& restart ) noexcept;

		// the client shuts the level down. true: fire level_end.
		bool level_shutdown( ) noexcept;

		// the current map; empty in the menu.
		const char* map( ) const noexcept {
			return m_map;
		}

		// the map of the level that last shut down.
		const char* previous_map( ) const noexcept {
			return m_previous;
		}

		// between map_loaded and level_shutdown.
		bool loaded( ) const noexcept {
			return m_loaded;
		}

		// between level_start and level_shutdown.
		bool running( ) const noexcept {
			return m_running;
		}

	private:
		char m_map[ max_map_name ]{ };
		char m_previous[ max_map_name ]{ };  // the map that last shut down
		bool m_loaded{ };
		bool m_running{ };
		bool m_menu{ true };  // the client was disconnected since the last level
	};

	// ---- challenge mode starts -------------------------------------------

	// what a frame does with a challenge mode start that waits for the menu.
	enum class challenge_step_t {
		wait,     // nothing to do yet, or nothing waits
		start,    // start the chamber now
		expired,  // the menu never came: the start is dropped
	};

	// a challenge mode chamber asked for while a map runs. leaving a map ends every
	// match session, so the bridge leaves it first and this says when the menu is
	// there (docs/re/frontend.md): on the second frame in a row at the menu.
	class ChallengeStart {
	public:
		// frames a start waits for the menu before it is dropped.
		static constexpr std::uint32_t max_wait_frames{ 600 };

		// waits for the menu to start map; a newer start replaces it. false
		// when the name is empty or doesn't fit.
		bool queue( const char* map ) noexcept;

		// one frame; at_menu: no map is connected or loading. after start or
		// expired nothing waits, but map( ) keeps the name until the next queue.
		challenge_step_t frame( bool at_menu ) noexcept;

		void clear( ) noexcept;

		bool pending( ) const noexcept {
			return m_pending;
		}

		const char* map( ) const noexcept {
			return m_map;
		}

	private:
		char          m_map[ max_map_name ]{ };
		bool          m_pending{ };
		std::uint32_t m_frames{ };       // frames since it was queued
		std::uint32_t m_menu_frames{ };  // frames in a row at the menu
	};

	// ---- player info and demos --------------------------------------------

	// Portal 2's player_info_t: 0x90 bytes; the 64-bit xuid first, the Steam
	// account id (friendsID) at 80 (docs/re/engine_events.md).
	inline constexpr std::size_t player_info_size{ 0x90 };
	inline constexpr std::size_t player_info_friends_id{ 80 };

	// the 64-bit Steam ID of an individual account in the public universe.
	inline constexpr std::uint64_t steam_id_base{ 76561197960265728ull };

	// the Steam ID from a filled player_info_t; 0 when it has no account id.
	std::uint64_t steam_id_from_player_info( const std::uint8_t* info ) noexcept;

	// the player's name in player_info_t: 32 bytes from 8, ending in a zero
	// (docs/re/engine_events.md).
	inline constexpr std::size_t player_info_name{ 8 };
	inline constexpr std::size_t player_info_name_size{ 32 };

	// the console line that names Solo Co-op's second splitscreen player (docs/re/coop.md): name2 "<name>". the
	// name keeps at most 31 bytes, never half a UTF-8 character, and loses the quotes, semicolons and control
	// characters that would end or split the line. false when nothing is left of it or out is too small.
	bool second_player_name_command( const char* name, char* out, std::size_t size ) noexcept;

	// the playdemo line for a demo at path; false when path doesn't end in .dem (any
	// case) or has a character that would break the console line. the command keeps
	// the .dem: playdemo adds it only to a name without a dot.
	bool play_demo_command( const char* path, char* out, std::size_t size ) noexcept;

	// ---- user commands ---------------------------------------------------

	// the buttons of the commands the server runs from one batch of a player's ProcessUsercmds,
	// OR'd together (docs/re/input_hud.md): the batch has the count newest first, then backups,
	// of which as many run as packets were dropped. none while paused: the server clears them.
	std::uint32_t batch_buttons( const sdk::CUserCmd* commands, std::int32_t count, std::int32_t total,
	                             std::int32_t dropped, bool paused ) noexcept;

	// ---- a player's commands from a feature ------------------------------

	// the inputs of one command a feature gives a player in place of its
	// own: where it looks, how it moves and what it presses. the weapon
	// isn't among them: it names an entity of the game that recorded it.
	struct player_command_t {
		vector_t      m_angles;  // pitch, yaw, roll
		float         m_forward;
		float         m_side;
		float         m_up;
		std::uint32_t m_buttons;  // button_* bits
		std::uint8_t  m_impulse;
		std::int16_t  m_mouse_x;
		std::int16_t  m_mouse_y;
		std::int16_t  m_used;          // the entity it uses, 0 for none: the server uses what the client found
		std::int16_t  m_used_through;  // the prop_portal it is used through, 0 for none
	};

	// fills the command for the tick a player's client made it on; false
	// keeps the player's own. called on the game thread, inside the
	// server's ProcessUsercmds: it must not allocate or block.
	using command_source_fn_t = bool ( * )( void* context, std::int32_t tick, player_command_t& command );

	// puts the source's inputs into every command of a batch, the backups included:
	// their numbers, ticks and random seeds stay, so the server still orders and drops
	// them as before. the commands the source refuses are left alone.
	void replace_commands( sdk::CUserCmd* commands, std::int32_t total, command_source_fn_t source,
	                       void* context ) noexcept;

	// ---- a server entity for a feature -----------------------------------

	// one of the server's entities as a feature sees it. m_class lives as long as the
	// entity; what an entity doesn't have is -1 (docs/re/portal_placement.md).
	struct server_entity_t {
		const char*  m_class;
		vector_t     m_position;
		vector_t     m_angles;
		vector_t     m_velocity;
		std::int32_t m_linkage{ -1 };  // prop_portal m_iLinkageGroupID, weapon_portalgun m_iPortalLinkageGroupID
		bool         m_second{ };      // prop_portal m_bIsPortal2
		bool         m_placed{ };      // prop_portal m_bActivated
		std::int32_t m_weapon{ -1 };   // a player's m_hActiveWeapon, as an entity index
		const char*  m_name{ };        // m_iName; null or empty when it has none
	};

	// ---- game options ----------------------------------------------------

	// the video mode a material system config holds: its size, whether the
	// game runs windowed, and whether that window has no border (only ever
	// true while windowed). false while the size isn't set.
	bool video_mode_from_config( const sdk::MaterialSystem_Config_t& config, std::int32_t& width, std::int32_t& height,
	                             bool& windowed, bool& borderless ) noexcept;

	// ---- a server entity's data map field by name -----------------------

	// where a named field of one class's data map sits and what type it is, looked up once and
	// kept, so the recorded partner can read a gate's own state (docs/re/entity_fields.md). a
	// field the map doesn't have is kept too, so it isn't looked for again. game thread only.
	class entity_field_cache_t {
	public:
		// the field called name (dotted through embedded structures, as field_offset) in map or its base maps, when
		// it has a type entity_field_value reads: from the cache, or looked up and kept. false for none. never
		// allocates; once the cache is full, or for a name too long to keep, it looks the field up every time.
		bool find( const sdk::datamap_t* map, const char* name, sdk::fieldtype_t& type,
		           std::ptrdiff_t& offset ) noexcept;

	private:
		struct slot_t {
			const sdk::datamap_t* m_map;
			char                  m_name[ 64 ];
			sdk::fieldtype_t      m_type;  // void_type when map has no such field
			std::ptrdiff_t        m_offset;
		};

		static constexpr std::size_t capacity{ 64 };
		slot_t                       m_slots[ capacity ]{ };
		std::size_t                  m_used{ };
	};

	// the field of type at offset in entity as a whole number: an integer, boolean, short
	// or character widened, a float rounded (as a demo gate's value), an entity handle as
	// its entity's index (-1 for none). false for a null entity or any other type.
	bool entity_field_value( const void* entity, sdk::fieldtype_t type, std::ptrdiff_t offset,
	                         std::int64_t& value ) noexcept;

	// ---- a box moved through the world (docs/re/traces.md) ---------------

	// what a sweep met first: how far along it (0 to 1), whether it began
	// inside something, and the entity's index (0 the world and its static
	// props, -1 none).
	struct sweep_t {
		bool         m_hit;
		bool         m_start_solid;
		float        m_fraction;
		std::int32_t m_entity;
	};

	// the engine's ray for the box mins to maxs moved between two places.
	sdk::Ray_t sweep_ray( const vector_t& from, const vector_t& to, const vector_t& mins,
	                      const vector_t& maxs ) noexcept;

	// which entities a sweep meets: with only, the count listed ones and
	// nothing else; without, everything but skip, or with a count only the
	// entities but skip.
	class SweepFilter final : public sdk::ITraceFilter {
	public:
		SweepFilter( const std::int32_t* only, std::size_t count, std::int32_t skip ) noexcept
		    : m_only{ only }, m_count{ count }, m_skip{ skip } {
		}

		bool             hits( std::int32_t entity ) const noexcept;
		bool             ShouldHitEntity( sdk::IHandleEntity* entity, int contents_mask ) override;
		sdk::TraceType_t GetTraceType( ) const override;

	private:
		const std::int32_t* m_only;
		std::size_t         m_count;
		std::int32_t        m_skip;
	};
}
