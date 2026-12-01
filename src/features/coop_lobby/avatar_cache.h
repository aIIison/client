#pragma once

#include "match_lobby_state.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the friends' Steam pictures in the coop lobby's invite list (#314). Steam
// is asked once per friend when the list is built; a picture Steam is still
// fetching is asked for again a few times, never on every frame. A picture
// that arrives becomes a UI image (ui/ui_images.h), and the row shows a
// neutral square until then. Every image is freed when the lobby closes.
// Game thread.
namespace p2sr::coop_lobby {

	class AvatarCache {
	public:
		static constexpr std::size_t capacity{ 32 };
		// how often, and how many times, a picture Steam is fetching is asked for.
		static constexpr float        retry_seconds{ 0.5f };
		static constexpr std::int32_t max_tries{ 10 };

		// a friend's picture from Steam (MatchLobby::avatar).
		using load_fn_t = avatar_status_t ( * )( void* context, std::uint64_t friend_id, lobby_avatar_t& out );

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

		// the friends listed now: pictures of friends still listed are kept,
		// new friends are asked for theirs, the rest are freed. true when a
		// picture became ready.
		bool request( const lobby_friend_t* friends, std::size_t count );

		// seconds since the last call, while the list shows: asks again for
		// the pictures Steam is fetching, every retry_seconds. true when a
		// picture became ready.
		bool tick( float seconds );

		// the source a row's img shows ("?p2sr/image/..."); empty while the
		// placeholder shows.
		const char* source( std::uint64_t friend_id ) const noexcept;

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
		std::uint32_t                   m_serial{ };  // a new image name per picture, so a freed name is never shown again
		float                           m_wait{ };
		lobby_avatar_t                  m_scratch{ };  // what Steam copies a picture into
	};

}
