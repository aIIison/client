#pragma once

#include "text.h"

#include <array>
#include <cstddef>
#include <cstdint>

// Steam profile pictures for the screens' lists: the coop lobby's invite
// list (#314) and the boards' rows (#1091). Steam is asked once per user
// when the list is built (a user who is not a friend is asked for first by
// the loader); a picture Steam is still fetching is asked for again a few
// times, never on every frame. A picture that arrives becomes a UI image
// (ui_images.h), and the row shows a neutral square until then. Every image
// is freed when the screen closes. Game thread.
namespace p2sr {

	// where a user's Steam picture is.
	enum class avatar_status_t : std::uint8_t {
		pending,  // Steam is still fetching it: ask again later
		ready,    // the pixels are in the avatar_t
		none,     // no picture, or no Steam to ask
	};

	// a small Steam avatar (32x32): straight-alpha RGBA, rows top first.
	struct avatar_t {
		static constexpr std::int32_t max_side{ 64 };

		std::int32_t m_width;
		std::int32_t m_height;
		std::uint8_t m_rgba[ max_side * max_side * 4 ];
	};

	class AvatarCache {
	public:
		static constexpr std::size_t capacity{ 64 };
		// a picture Steam is fetching is asked for again after retry_delay( tries
		// so far ) seconds: quickly at first, then every few seconds (a cold
		// fetch of many strangers' pictures takes Steam a while), and given up
		// on after max_tries asks, about two minutes.
		static constexpr float        first_retry_seconds{ 0.5f };
		static constexpr float        longest_retry_seconds{ 4.0f };
		static constexpr std::int32_t max_tries{ 32 };

		static constexpr float retry_delay( std::int32_t tries ) noexcept {
			float delay = first_retry_seconds;
			for( std::int32_t step = 1; step < tries && delay < longest_retry_seconds; ++step )
				delay *= 2.0f;
			return delay < longest_retry_seconds ? delay : longest_retry_seconds;
		}

		// a user's picture from Steam (MatchLobby::avatar).
		using load_fn_t = avatar_status_t ( * )( void* context, std::uint64_t id, avatar_t& out );

		// where pictures go: the UI's image store unless a test sets its own.
		struct images_t {
			bool ( *m_add )( void* context, const char* name, std::int32_t width, std::int32_t height, const std::uint8_t* rgba );
			void ( *m_remove )( void* context, const char* name );
			void* m_context;
		};

		static images_t ui_images( ) noexcept;

		AvatarCache( ) = default;
		~AvatarCache( );
		AvatarCache( const AvatarCache& )            = delete;
		AvatarCache& operator=( const AvatarCache& ) = delete;

		// null load: every picture stays the placeholder.
		void set_source( load_fn_t load, void* context ) noexcept {
			m_load         = load;
			m_load_context = context;
		}

		void set_images( const images_t& images ) noexcept {
			m_images = images;
		}

		// the users listed now (SteamID64s; 0 and repeats are skipped):
		// pictures of users still listed are kept, new users are asked for
		// theirs, the rest are freed. true when a picture became ready.
		bool request( const std::uint64_t* ids, std::size_t count );

		// seconds since the last call, while the list shows: asks again for
		// the pictures Steam is fetching, when each is due. true when a
		// picture became ready.
		bool tick( float seconds );

		// the source a row's img shows ("?p2sr/image/..."); empty while the
		// placeholder shows.
		const char* source( std::uint64_t id ) const noexcept;

		// frees every picture (the lobby closes). take the sources off the
		// rows first, so no document asks for a freed picture.
		void release( );

		// for the tests.
		std::size_t pending( ) const noexcept;
		std::size_t ready( ) const noexcept;

	private:
		struct entry_t {
			std::uint64_t   m_id;
			avatar_status_t m_status;
			std::int32_t    m_tries;
			float           m_due;  // seconds until it is asked for again
			char            m_name[ 32 ];
			char            m_source[ 48 ];
		};

		bool load( entry_t& entry );
		void drop( entry_t& entry );

		load_fn_t                       m_load{ };
		void*                           m_load_context{ };
		images_t                        m_images{ ui_images( ) };
		std::array< entry_t, capacity > m_entries{ };
		std::size_t                     m_count{ };
		inline static std::uint32_t     m_serial{ };   // image names are shared across screens on the game thread
		avatar_t                        m_scratch{ };  // what Steam copies a picture into
	};

	// board rows (anything with m_ids[ 2 ] and m_avatars[ 2 ][ ]): asks for
	// the pictures of the runners listed now, and of extra (0: none). true when a picture became ready.
	template < typename row_t >
	bool request_row_avatars( AvatarCache& cache, const row_t* rows, std::size_t count, std::uint64_t extra = 0 ) {
		std::array< std::uint64_t, AvatarCache::capacity > ids{ };
		std::size_t                                        listed = 0;
		for( std::size_t row = 0; row < count; ++row ) {
			for( std::size_t runner = 0; runner < 2 && listed < ids.size( ); ++runner )
				ids[ listed++ ] = rows[ row ].m_ids[ runner ];
		}

		if( listed < ids.size( ) )
			ids[ listed++ ] = extra;

		return cache.request( ids.data( ), listed );
	}

	// the sources the cache has, onto the rows (empty: the neutral square).
	template < typename row_t >
	void show_row_avatars( const AvatarCache& cache, row_t* rows, std::size_t count ) {
		for( std::size_t row = 0; row < count; ++row ) {
			for( std::size_t runner = 0; runner < 2; ++runner )
				copy_text( rows[ row ].m_avatars[ runner ], cache.source( rows[ row ].m_ids[ runner ] ) );
		}
	}

}
