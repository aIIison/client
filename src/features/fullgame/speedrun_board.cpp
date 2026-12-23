#include "speedrun_board.h"

#include "json.h"
#include "text.h"

#include <cmath>
#include <cstring>
#include <utility>

namespace p2sr::speedrun {
	namespace {
		// the client's fullgame categories on speedrun.com. Solo Co-op is a miscellaneous category with no
		// subcategory; its Dual Control filter is left off, so every run shows.
		// clang-format off
		constexpr board_key_t board_keys[]{
		    { "sp",       "jzd33ndn", "9l7x7xzn", "z196dyy1" },
		    { "sp_sla",   "jzd33ndn", "9l7x7xzn", "p12r4mdl" },
		    { "coop_amc", "l9kv40kg", "38dj54e8", "mln3x8nq" },
		    { "coop_any", "l9kv40kg", "38dj54e8", "81074vpl" },
		    { "coop_all", "l9kv40kg", "38dj54e8", "4lxwjer1" },
		    { "solo",     "prkl4wdn", nullptr,    nullptr },
		};
		// clang-format on

		// how long an id is at most.
		constexpr std::size_t max_id{ 16 };

		// a guest is known by name, a user by id.
		bool guest( const json::value_t& player ) {
			return json::text( player, "rel" ) == "guest";
		}

		std::string player_key( const json::value_t& player ) {
			return json::text( player, guest( player ) ? "name" : "id" );
		}

		// an embedded player as a runner.
		runner_t runner_from( const json::value_t& player ) {
			runner_t runner;
			runner.m_guest = guest( player );

			// a guest only has a name.
			if( runner.m_guest ) {
				runner.m_name = json::text( player, "name" );
				return runner;
			}

			// a user has a page too.
			runner.m_user_id = json::text( player, "id" );
			runner.m_weblink = json::text( player, "weblink" );

			if( const json::value_t* names = json::member( player, "names" ) )
				runner.m_name = json::text( *names, "international" );

			return runner;
		}

		// the player a run refers to, out of the board's embedded players. one that isn't among them still
		// shows: a guest by name, a user by id.
		runner_t referred_runner( const json::value_t& reference, const json::value_t* embedded ) {
			const std::string key = player_key( reference );

			// look it up.
			if( embedded ) {
				for( const json::value_t& player : embedded->m_items ) {
					if( guest( player ) == guest( reference ) && player_key( player ) == key )
						return runner_from( player );
				}
			}

			// not listed: what the reference itself says.
			runner_t runner;
			runner.m_guest = guest( reference );
			runner.m_name  = key;

			if( !runner.m_guest )
				runner.m_user_id = key;

			return runner;
		}

		// a run's players: either its own embedded objects ({ "data": [...] }, a run read on its own) or
		// references into the board's embedded players, which list a player once for every run of theirs.
		bool read_runners( const json::value_t& players, const json::value_t* embedded,
		                   std::vector< runner_t >& runners ) {
			if( players.m_type == json::type_t::object ) {
				// the players themselves.
				const json::value_t* data = json::member( players, "data" );
				if( !data || data->m_type != json::type_t::array )
					return false;

				for( const json::value_t& player : data->m_items )
					runners.push_back( runner_from( player ) );

				return true;
			}

			if( players.m_type != json::type_t::array )
				return false;

			// references to them.
			for( const json::value_t& reference : players.m_items )
				runners.push_back( referred_runner( reference, embedded ) );

			return true;
		}

		// the video links that aren't empty.
		void read_videos( const json::value_t& value, std::vector< std::string >& uris ) {
			const json::value_t* videos = json::member( value, "videos" );
			const json::value_t* links  = videos ? json::member( *videos, "links" ) : nullptr;
			if( !links )
				return;

			for( const json::value_t& link : links->m_items ) {
				std::string uri = json::text( link, "uri" );
				if( !uri.empty( ) )
					uris.push_back( std::move( uri ) );
			}
		}

		bool read_run( const json::value_t& value, const json::value_t* embedded, run_t& run ) {
			if( value.m_type != json::type_t::object )
				return false;

			run.m_id = json::text( value, "id" );
			if( !valid_id( run.m_id.c_str( ) ) )
				return false;

			// what the board shows of it.
			run.m_weblink = json::text( value, "weblink" );
			run.m_date    = json::text( value, "date" );
			run.m_comment = json::text( value, "comment" );

			// a run without a time isn't one.
			const json::value_t* times = json::member( value, "times" );
			if( !times )
				return false;

			const double seconds = json::number( *times, "primary_t", -1.0 );
			if( !( seconds >= 0.0 ) )
				return false;

			run.m_time_ms = static_cast< std::int64_t >( std::llround( seconds * 1000.0 ) );

			read_videos( value, run.m_videos );

			// and it has at least one runner.
			const json::value_t* players = json::member( value, "players" );

			return players && read_runners( *players, embedded, run.m_runners ) && !run.m_runners.empty( );
		}
	}

	const board_key_t* board_key( const char* client_category ) noexcept {
		if( !client_category )
			return nullptr;

		for( const board_key_t& key : board_keys ) {
			if( std::strcmp( key.m_client, client_category ) == 0 )
				return &key;
		}

		return nullptr;
	}

	bool valid_id( const char* text ) noexcept {
		if( !text )
			return false;

		std::size_t size = 0;

		for( ; text[ size ]; ++size ) {
			if( size >= max_id || !letter_or_digit( text[ size ] ) )
				return false;
		}

		return size > 0;
	}

	std::string board_url( const char* client_category, std::int32_t top ) {
		const board_key_t* key = board_key( client_category );
		if( !key || top <= 0 )
			return { };

		std::string url = std::string{ api_base } + "/leaderboards/" + game_id + "/category/" + key->m_category +
		                  "?top=" + std::to_string( top ) + "&embed=players";

		// the subcategory.
		if( key->m_variable )
			url += std::string{ "&var-" } + key->m_variable + "=" + key->m_value;

		return url;
	}

	std::string run_url( const char* run_id ) {
		if( !valid_id( run_id ) )
			return { };

		return std::string{ api_base } + "/runs/" + run_id + "?embed=players";
	}

	bool parse_board( const char* text, std::size_t size, std::vector< run_t >& runs ) {
		runs.clear( );
		json::value_t document;

		if( !json::parse( text, size, document ) )
			return false;

		// the runs, in the board's order.
		const json::value_t* data  = json::member( document, "data" );
		const json::value_t* items = data ? json::member( *data, "runs" ) : nullptr;
		if( !items || items->m_type != json::type_t::array )
			return false;

		// the players, which the runs refer to.
		const json::value_t* players  = json::member( *data, "players" );
		const json::value_t* embedded = players ? json::member( *players, "data" ) : nullptr;

		for( const json::value_t& item : items->m_items ) {
			const json::value_t* value = json::member( item, "run" );
			run_t                run;

			// one run that can't be read and the body isn't a board.
			if( !value || !read_run( *value, embedded, run ) ) {
				runs.clear( );
				return false;
			}

			run.m_place = static_cast< std::int32_t >( json::integer( item, "place" ) );
			runs.push_back( std::move( run ) );
		}

		return true;
	}

	bool parse_run( const char* text, std::size_t size, run_t& run ) {
		run = { };
		json::value_t document;

		if( !json::parse( text, size, document ) )
			return false;

		const json::value_t* data = json::member( document, "data" );

		return data && read_run( *data, nullptr, run );
	}
}
