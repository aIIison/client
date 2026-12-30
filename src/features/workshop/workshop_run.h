#pragma once

#include "component.h"
#include "coop/workshop_partner.h"
#include "events.h"
#include "game_state.h"
#include "store.h"
#include "workshop_end.h"

#include <cstdint>

// an attempt at a workshop map: its time from the level's start to the map's end, in game ticks, and the PB. alone, a
// death loads the map's last save and the attempt goes on, so every try adds to its time. with a partner, time begins
// once both are there. game thread only; in any other map nothing listens to the entities or the frames.
namespace p2sr::workshop {
	// the store's category for them. the map's name there is its whole path in lower case, so each version of a map has
	// a PB of its own.
	inline constexpr const char* category{ "workshop" };

	// and for the maps for two.
	inline constexpr const char* coop_category{ "workshop_coop" };

	bool workshop_category( const char* category ) noexcept;

	// what the store has of a map, in any case: a map is for one player or for two, so it is in one category at most.
	bool read_stats( const Store& store, const char* map, chamber_stats_t& stats );

	// an end this near to where the level began doesn't count: some maps have a button for the rating beside the start.
	inline constexpr float start_reach{ 256.0f };

	// a fade in the minute before the end may still cover the picture.
	inline constexpr std::int32_t fade_ticks{ 60 * 60 };

	// a change of level that didn't come within a second never comes: its map isn't there.
	inline constexpr std::int32_t change_ticks{ 60 };

	// a finished attempt.
	struct result_t {
		char          m_map[ max_map_name ];  // as the game has it
		std::int32_t  m_ticks;
		std::int32_t  m_previous_pb;  // no_time without one
		std::uint32_t m_not_legal;    // what kept it from counting, as run mode's reason bits
		bool          m_from_save;    // it began from a save, so what came before isn't in its time
		bool          m_last_part;    // it went on from a save, as after a death: the level that ended is only its last part
		bool          m_saved;
		bool          m_shown;      // the panel opens; not when another level loads at once
		bool          m_can_go_on;  // there is still a picture to go on with
		bool          m_coop;
	};

	struct sources_t {
		Events*             m_events{ };
		Store*              m_store{ };
		const game_state_t* m_state{ };

		// whether the level that starts goes on from a save, and whether it has an entity of this class.
		bool ( *m_from_save )( void* context ){ };
		bool ( *m_has_entity )( void* context, const char* class_name ){ };

		// what keeps an attempt from counting right now, as run mode's reason bits.
		std::uint32_t ( *m_not_legal )( void* context ){ };

		// once for each finished attempt, before m_show. may be null.
		void ( *m_finished )( void* context, const result_t& result ){ };

		// the map is done; and again when its way out left a black picture, or the level after it didn't load.
		void ( *m_show )( void* context, const result_t& result ){ };
		void* m_context{ };
	};

	// it has no row: switched off, a workshop map would end on a black picture again.
	class WorkshopRun : public SelfAdding< WorkshopRun, Component > {
	public:
		WorkshopRun( );
		~WorkshopRun( ) override;

		void install( ) override;

		// false when a source is missing, or without room for its listeners.
		bool install( const sources_t& sources );
		void remove( ) override;

		// a coop guest, whose game doesn't see the map's end: the host's client tells it. false without an attempt here.
		bool host_finished( const coop::workshop_end_t& end );

	private:
		void tell_finished( const result_t& result );  // workshop_run_client.cpp

		enum class state_t : std::uint8_t {
			idle,
			running,
			finished,     // its end was taken; until the level ends, only the way out matters
			interrupted,  // the level ended first: a save goes on with it
		};

		// levels.
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_coop_resume( const coop_level_resume_event_t& event );
		bool timed( const char* map ) const;
		void begin( const level_start_event_t& event, bool from_save );
		bool listen_to_level( );
		void stop_listening( );

		// while the map is played.
		void on_frame( const frame_event_t& event );
		void check_legal( );
		void follow_player( const player_state_t& player ) noexcept;
		void on_input( const entity_input_event_t& event );

		// its end.
		void finish( sign_t sign, std::int32_t tick );
		void complete( std::int32_t ticks );
		void show_again( );
		bool store_result( const char* map ) const;

		sources_t m_sources{ };
		state_t   m_state{ state_t::idle };

		// the attempt: the tick it began at, and what was played before the level that runs.
		std::int32_t m_first_tick{ };
		std::int32_t m_before{ };
		std::int64_t m_started_at{ };
		result_t     m_result{ };

		// the level that runs: the ticks of its start, its last fade, the map's end and a change to another level.
		std::int32_t m_level_tick{ };
		std::int32_t m_fade_tick{ };
		std::int32_t m_end_tick{ };
		std::int32_t m_change_tick{ no_time };

		// where the attempt began, and whether the player has been far enough from there for an end to count.
		vector_t m_start{ };
		bool     m_start_known{ };
		bool     m_away{ };
	};
}
