#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "player_cvar.h"

#include <cstdint>
#include <string>
#include <vector>

// the values that an armed snap or a custom action sets only for a while, and the player's own to put back.
namespace p2sr::settings {
	// what a held value belongs to.
	enum class held_kind_t : std::uint8_t {
		option,  // a game option, by its variable
		row,     // a Settings row, by its setting's name
	};

	// how a value is read and set: as the game or the setting has it, not as its row shows it.
	struct held_sources_t {
		void* m_context{ };
		bool ( *m_read )( void* context, held_kind_t kind, const char* name, std::string& text ){ };

		// locks: a row that is locked now refuses. a game option's command may run a little later.
		bool ( *m_send )( void* context, held_kind_t kind, const char* name, const char* text, bool locks ){ };
	};

	// the one place that knows the player's own value of what an armed snap or a custom action sets only for a
	// while, whoever came first and whoever lets go first. a value nobody here set is the player's: it stays, and
	// nothing goes back. game thread only.
	class HeldValues : public SelfAdding< HeldValues, Component > {
	public:
		// who holds a value: a custom action by its id, which starts at 1, or the armed snap.
		using holder_t = std::uint32_t;
		static constexpr holder_t viewsnap{ 0 };

		// what is held as the game ends, for the next start: a crash, or a quit whose commands never run.
		static constexpr const char* record_setting{ "held_values" };

		HeldValues( );

		void install( ) override;

		// false when the config refused the record's setting.
		bool install( Config& config, const held_sources_t& sources );
		void remove( ) override;
		void first_frame( ) override;

		// who sets what, and its value before.
		struct change_t {
			holder_t    m_holder;
			held_kind_t m_kind;
			std::string m_name;
			std::string m_before;
		};

		// a holder sets a value between these two. sent: the text it set; empty when it couldn't.
		change_t begin( holder_t holder, held_kind_t kind, const char* name );
		void     end( const change_t& change, const std::string& sent );

		// a value is being set or put back right now: not the player's change.
		bool setting( ) const noexcept {
			return m_setting > 0;
		}

		// the holder's values go back to the next holder's, or the player's own.
		void release( holder_t holder );

		// a value as it would be without this holder.
		std::string without( holder_t holder, held_kind_t kind, const char* name );

		bool holds( held_kind_t kind, const char* name ) const noexcept;

		// adds the player's own values of the held options.
		void add_held( player_cvars_t& held );

		// every frame: follows the values for a moment after one was set or a load ended.
		void frame( bool loading );

		// lets go of every value the player changed since it was set.
		void look( );

		// the first frame: what the last game left in place of the player's values goes back, now and when the
		// game's second run of its config brings it again.
		void put_back_record( );

		// a level starts: the config has run for good.
		void end_record( );

		// the game quits: the rows go back at once. an option's command wouldn't run any more, so the record
		// keeps it.
		void end_rows( );

	private:
		void on_frame( const frame_event_t& event );
		void on_level_start( const level_start_event_t& );

		// how the client reads and sets one (held_values_client.cpp).
		bool read_held( held_kind_t kind, const char* name, std::string& text );
		bool send_held( held_kind_t kind, const char* name, const char* text, bool locks );

		struct layer_t {
			holder_t    m_holder;
			std::string m_text;
		};

		struct held_t {
			held_kind_t            m_kind{ };
			std::string            m_name;
			std::string            m_own;         // the player's
			std::vector< layer_t > m_layers;      // the newest last; none while the own value is on its way back
			std::string            m_sent;        // set last
			bool                   m_seen{ };     // and read back since, so another value is the player's change
			bool                   m_refused{ };  // its row didn't take the own value back
		};

		// one the last game left.
		struct left_t {
			held_kind_t m_kind{ };
			std::string m_name;
			std::string m_sent;  // what it left
			std::string m_own;
			bool        m_going{ };  // the own value is on its way
		};

		static bool read_left( std::string text, left_t& left );
		void        put_back_left( );

		std::string read( held_kind_t kind, const std::string& name ) const;
		held_t*     find( held_kind_t kind, const std::string& name ) noexcept;
		bool        still_held( held_t& held ) const;
		bool        write( held_kind_t kind, const std::string& name, const std::string& text, bool locks );
		void        put_back( held_kind_t kind, const std::string& name, const std::string& text, bool locks );
		void        settle( );
		void        keep_record( );

		held_sources_t        m_sources{ };
		Config*               m_config{ };
		setting_id_t          m_record{ invalid_setting };
		std::vector< held_t > m_held;
		std::vector< left_t > m_left;

		int m_setting{ };  // how many values are being set: a row's change may set another
		int m_looks{ };    // the frames still followed
	};
}
