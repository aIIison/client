#include "tests.h"
#include "bridge/coop_guest.h"
#include "bridge/player_fade.h"
#include "client/alpha_property.h"
#include "client/entities.h"
#include "client/recv_tables.h"
#include "fake_image.h"
#include "linux_build.h"
#include "model_backdrop.h"
#include "module.h"
#include "test_support.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string_view>
#include <thread>
#include <vector>

// the fade of a player's model and gun, on made-up client entities.
namespace p2sr::tests {

	// the game's classes as far as the fade calls them, each method in the slot the client has it in. not in the
	// unnamed namespace: there the compiler knows that nothing derives from them, and calls without the table.
	class game_alpha_property_t {
	public:
		virtual void slot_0( ) {
		}

		virtual void set_alpha( std::uint8_t alpha ) {
			m_alpha = alpha;
		}

		virtual void set_render_fx( int effect, int render_mode, float, float ) {
			m_fx   = effect;
			m_mode = render_mode;
		}

		int m_alpha{ 255 };
		int m_mode{ };
		int m_fx{ };
	};

	class game_networkable_t {
	public:
		virtual void slot_0( ) {
		}

		virtual void slot_1( ) {
		}

		virtual const sdk::ClientClass* client_class( ) {
			return m_class;
		}

		const sdk::ClientClass* m_class{ };
	};

	class game_render_view_t {
	public:
		virtual void slot_0( ) {
		}

		virtual void slot_1( ) {
		}

		virtual void slot_2( ) {
		}

		virtual void slot_3( ) {
		}

		virtual void set_blend( float blend ) {
			m_blend = blend;
		}

		virtual float get_blend( ) {
			return m_blend;
		}

		float m_blend{ 1.0f };
	};

	// the method table of what the client draws an entity through, with room for the type data in front.
	class game_renderable_methods_t {
	public:
		game_renderable_methods_t( ) : game_renderable_methods_t( reinterpret_cast< void* >( &draw ) ) {
		}

		explicit game_renderable_methods_t( void* draw_model ) {
			table( )[ 9 ]  = draw_model;
			table( )[ 44 ] = reinterpret_cast< void* >( &batched_as );
		}

		void** table( ) {
			return m_words.data( ) + sdk::IClientRenderable::words_before_table( );
		}

		// how solid the models were drawn, and how often.
		static inline float m_drawn_blend{ };
		static inline int   m_draws{ };

		static inline game_render_view_t m_view;

	private:
		static int __fastcall draw( sdk::IClientRenderable*, __edx, int, const void* ) {
			m_drawn_blend = m_view.m_blend;
			return ++m_draws;
		}

		static void* __fastcall batched_as( sdk::IClientRenderable* renderable, __edx ) {
			return renderable;
		}

		std::array< void*, 48 > m_words{ };
	};

	class game_entity_t {
	public:
		virtual void slot_0( ) {
		}

		virtual void slot_1( ) {
		}

		virtual void slot_2( ) {
		}

		virtual void slot_3( ) {
		}

		virtual void slot_4( ) {
		}

		virtual void slot_5( ) {
		}

		virtual void slot_6( ) {
		}

		virtual void slot_7( ) {
		}

		virtual void slot_8( ) {
		}

		virtual game_alpha_property_t* property_on_windows( ) {
			return m_property;
		}

		virtual game_alpha_property_t* property_on_linux( ) {
			return m_property;
		}

		// the part it is drawn through, right after the table: another table.
		static inline game_renderable_methods_t m_methods;
		void**                                  m_renderable{ m_methods.table( ) };

		// the networked fields, the gun's clone and what a player wears.
		std::array< std::uint8_t, 4 >    m_colour{ 255, 255, 255, 200 };
		std::uint32_t                    m_weapon{ 0xffffffff };
		game_entity_t*                   m_clone{ };
		std::uint8_t                     m_mode{ };
		std::uint8_t                     m_effect{ 5 };
		sdk::CUtlVector< std::uint32_t > m_worn{ };

		game_alpha_property_t* m_property{ };

		// the game's own methods draw it.
		bool own_methods( ) const {
			return m_renderable == m_methods.table( );
		}

		sdk::IClientRenderable& renderable( ) {
			return reinterpret_cast< sdk::C_BaseEntity* >( this )->renderable( );
		}
	};

	class game_entity_list_t {
	public:
		virtual game_networkable_t* networkable( int index ) {
			return m_entities[ index ] ? &m_networkables[ index ] : nullptr;
		}

		virtual void slot_1( ) {
		}

		virtual void slot_2( ) {
		}

		virtual game_entity_t* entity( int index ) {
			return m_entities[ index ];
		}

		// GCC passes a pointer to the handle.
		virtual game_entity_t* from_handle( std::uintptr_t handle ) {
			const std::uint32_t value = os::linux_build ? *reinterpret_cast< const std::uint32_t* >( handle )
			                                            : static_cast< std::uint32_t >( handle );
			return value == hat_handle ? m_hat : nullptr;
		}

		virtual void slot_5( ) {
		}

		virtual int highest( ) {
			return static_cast< int >( m_entities.size( ) ) - 1;
		}

		static constexpr std::uint32_t hat_handle{ 0x50900 };

		game_entity_t*                      m_hat{ };
		std::array< game_entity_t*, 5 >     m_entities{ };
		std::array< game_networkable_t, 5 > m_networkables{ };
	};

	namespace {
		// where the fields above are: after the pointers of the two tables.
		constexpr std::int32_t colour_at{ 8 };
		constexpr std::int32_t weapon_at{ 12 };
		constexpr std::int32_t clone_at{ 16 };
		constexpr std::int32_t mode_at{ 20 };
		constexpr std::int32_t effect_at{ 21 };
		constexpr std::int32_t worn_at{ 24 };

		// a fade is over by then.
		constexpr std::chrono::milliseconds whole_fade{ 350 };

		sdk::RecvProp networked_int( const char* name, std::int32_t offset ) {
			sdk::RecvProp prop{ };
			prop.m_pVarName = name;
			prop.m_RecvType = sdk::DPT_Int;
			prop.m_Offset   = offset;

			return prop;
		}

		// what of the game is there.
		struct client_parts_t {
			bool m_list{ true };
			bool m_player_class{ true };
			bool m_gun_class{ true };
			bool m_clone{ true };
			bool m_wearables{ true };
		};

		// the renderer: what the render thread would do.
		class FakeBackdrop final : public ModelBackdrop {
		public:
			bool ready( ) const noexcept override {
				return m_ready;
			}

			void keep( ) noexcept override {
				++m_kept;
			}

			void cover( float amount ) noexcept override {
				m_covered = amount;
			}

			void release( ) noexcept override {
			}

			bool  m_ready{ true };
			int   m_kept{ };
			float m_covered{ -1.0f };
		};

		// an object of the game whose every method does nothing and returns null. a method's own arguments, which it
		// would have to take off the stack, are never passed to it here.
		class game_object_t {
		public:
			game_object_t( ) {
				m_methods.fill( reinterpret_cast< void* >( &nothing ) );
			}

			template < typename interface_t >
			interface_t* as( ) {
				return reinterpret_cast< interface_t* >( &m_table );
			}

		private:
			static void* nothing( ) {
				return nullptr;
			}

			std::array< void*, 160 > m_methods{ };
			void**                   m_table{ m_methods.data( ) };
		};

		// without a render context what is queued runs at once.
		game_object_t materials;
		FakeBackdrop  backdrop;

		// a client in a coop level: blue is entity 1, orange 2 with the portal gun 3, which its clone draws, and a hat.
		// entity 4 is of another class.
		class FakeClient {
		public:
			explicit FakeClient( const client_parts_t& parts = { } ) {
				// the classes and their fields.
				m_other.m_pNetworkName  = "CBaseEntity";
				m_other.m_pRecvTable    = &m_entity_table;
				m_player.m_pNetworkName = parts.m_player_class ? "CPortal_Player" : "CRenamed_Player";
				m_player.m_pRecvTable   = &m_player_table;
				m_player.m_pNext        = &m_other;
				m_gun.m_pNetworkName    = parts.m_gun_class ? "CWeaponPortalgun" : "CRenamedGun";
				m_gun.m_pRecvTable      = &m_entity_table;
				m_gun.m_pNext           = &m_player;
				sdk::find_client_fields( &m_gun );
				find_clone( parts.m_clone );
				find_wearables( parts.m_wearables );

				// the entities.
				const sdk::ClientClass* const classes[]{ nullptr, &m_player, &m_player, &m_gun, &m_other };
				for( std::size_t index = 1; index < std::size( classes ); ++index ) {
					m_entities[ index ].m_property         = &m_properties[ index ];
					m_list.m_entities[ index ]             = &m_entities[ index ];
					m_list.m_networkables[ index ].m_class = classes[ index ];
				}

				m_drawn_gun.m_property   = &m_drawn_gun_property;
				m_entities[ 3 ].m_clone  = &m_drawn_gun;
				m_entities[ 2 ].m_weapon = 3;

				m_hat.m_property       = &m_hat_property;
				m_list.m_hat           = &m_hat;
				m_entities[ 2 ].m_worn = { m_worn.data( ), 2, 0, 2, m_worn.data( ) };

				CoopGuest::sources_t sources{ };
				sources.m_entities = parts.m_list ? reinterpret_cast< sdk::IClientEntityList* >( &m_list ) : nullptr;
				m_guest.connect( sources, []( void*, const char* ) {}, nullptr );
			}

			~FakeClient( ) {
				sdk::find_client_fields( nullptr );
				find_clone( false );
				find_wearables( false );
			}

			FakeClient( const FakeClient& )            = delete;
			FakeClient& operator=( const FakeClient& ) = delete;

			// another entity of another class has the number now, as in a single-player map.
			void replace_orange( ) {
				m_list.m_entities[ 2 ]             = &m_entities[ 4 ];
				m_list.m_networkables[ 2 ].m_class = &m_other;
				m_entities[ 4 ].m_weapon           = 3;
			}

			// the client draws the entity as the server says: with its own alpha, mode and effect.
			static bool whole( const game_alpha_property_t& property ) {
				return property.m_alpha == 200 && property.m_mode == sdk::kRenderNormal && property.m_fx == 5;
			}

			// nothing was ever set on it.
			static bool untouched( const game_alpha_property_t& property ) {
				return property.m_alpha == 255 && property.m_mode == 0 && property.m_fx == 0;
			}

			static bool unseen( const game_alpha_property_t& property ) {
				return property.m_alpha == 0 && property.m_mode == sdk::kRenderTransTexture && property.m_fx == 5;
			}

			// the model, the gun and what draws it.
			bool orange_whole( ) const {
				return whole( m_properties[ 2 ] ) && whole( m_properties[ 3 ] ) && whole( m_drawn_gun_property ) &&
				       whole( m_hat_property ) && own_methods( );
			}

			// each of the four has the game's own method table.
			bool own_methods( ) const {
				return m_entities[ 2 ].own_methods( ) && m_entities[ 3 ].own_methods( ) && m_drawn_gun.own_methods( ) &&
				       m_hat.own_methods( );
			}

			// none of them has it.
			bool our_methods( ) const {
				return !m_entities[ 2 ].own_methods( ) && !m_entities[ 3 ].own_methods( ) &&
				       !m_drawn_gun.own_methods( ) && !m_hat.own_methods( );
			}

			bool orange_unseen( ) const {
				return unseen( m_properties[ 2 ] ) && unseen( m_properties[ 3 ] ) && unseen( m_drawn_gun_property ) &&
				       unseen( m_hat_property ) && our_methods( );
			}

			CoopGuest                              m_guest;
			game_entity_list_t                     m_list;
			std::array< game_entity_t, 5 >         m_entities{ };
			std::array< game_alpha_property_t, 5 > m_properties{ };
			game_entity_t                          m_drawn_gun;
			game_alpha_property_t                  m_drawn_gun_property;
			game_entity_t                          m_hat;
			game_alpha_property_t                  m_hat_property;
			std::array< std::uint32_t, 2 >         m_worn{ 0xffffffff, game_entity_list_t::hat_handle };

		private:
			// from the instruction that reads it, in a made-up module.
			static void find_clone( bool there ) {
				constexpr std::uint8_t on_windows[]{ 0x8b, 0x86, clone_at, 0, 0, 0, 0x85, 0xc0, 0x74, 0x0a, 0x8d };
				constexpr std::uint8_t on_linux[]{ 0x83, clone_at, 0, 0, 0, 0x85, 0xc0, 0x74, 0x0c,
				                                   0x8b, 0x10, 0x83, 0xec, 0x0c, 0x50, 0xff, 0x52, 0x2c };

				const std::vector< std::uint8_t > image = image_with( there, on_windows, on_linux );
				sdk::C_BaseCombatWeapon::find_clone( Module{ Address{ image.data( ) } } );
			}

			static void find_wearables( bool there ) {
				constexpr std::uint8_t on_windows[]{ 0x48, 0x89, 0x7d, 0xf4, 0x89, 0x45, 0xec, 0x0f, 0x88, 0, 0, 0,
				                                     0, 0x8b, 0x8b, worn_at, 0, 0, 0, 0x8d, 0x04, 0x81 };
				constexpr std::uint8_t on_linux[]{ 0x8b, 0x83, worn_at, 0, 0, 0, 0x8b, 0x0d, 0, 0, 0, 0, 0x8b, 0x04, 0xb0,
				                                   0x83, 0xf8, 0xff, 0x74, 0xe7 };

				const std::vector< std::uint8_t > image = image_with( there, on_windows, on_linux );
				sdk::C_BasePlayer::find_wearables( Module{ Address{ image.data( ) } } );
			}

			// a module with that code in it, or without.
			template < std::size_t windows_size, std::size_t linux_size >
			static std::vector< std::uint8_t > image_with( bool there, const std::uint8_t ( &on_windows )[ windows_size ],
			                                               const std::uint8_t ( &on_linux )[ linux_size ] ) {
				std::vector< std::uint8_t > image = make_pe_image( 512 );
				if( there && os::linux_build )
					std::memcpy( image.data( ) + 0x110, on_linux, linux_size );
				else if( there )
					std::memcpy( image.data( ) + 0x110, on_windows, windows_size );

				return image;
			}

			std::array< sdk::RecvProp, 4 > m_props{ networked_int( "m_clrRender", colour_at ),
			                                        networked_int( "m_nRenderMode", mode_at ),
			                                        networked_int( "m_nRenderFX", effect_at ),
			                                        networked_int( "m_hActiveWeapon", weapon_at ) };

			sdk::RecvTable m_entity_table{ m_props.data( ), 3, nullptr, "DT_BaseEntity", false, false };
			sdk::RecvTable m_player_table{ m_props.data( ), 4, nullptr, "DT_Portal_Player", false, false };

			sdk::ClientClass m_other{ };
			sdk::ClientClass m_player{ };
			sdk::ClientClass m_gun{ };
		};

		bool install( PlayerFade& fade, const FakeClient& client, const char*& problem ) {
			FadedModels::sources_t drawing{ };
			drawing.m_client      = Module::containing( reinterpret_cast< const void* >( &near_to ) );
			drawing.m_render_view = reinterpret_cast< sdk::IVRenderView* >( &game_renderable_methods_t::m_view );
			drawing.m_materials   = materials.as< sdk::IMaterialSystem >( );

			backdrop = { };
			fade.set_backdrop( &backdrop );
			return fade.install( client.m_guest, drawing, problem );
		}

		// orange has faded out all the way.
		bool fade_out_orange( PlayerFade& fade, const FakeClient& client ) {
			const char* problem{ };
			if( !install( fade, client, problem ) || !fade.set( 1, false ) )
				return false;

			std::this_thread::sleep_for( whole_fade );
			fade.frame( );

			return client.orange_unseen( ) && fade.alpha( 1 ) == 0 && fade.gun( 1 ) == 3 && fade.worn( 1 ) == 1;
		}

		// a player's model fades out and back in over player_fade_seconds, eased, and one that turns halfway goes back
		// from where it is at the same speed.
		bool test_fade_timing( ) {
			// whole until it is told otherwise.
			FadeTiming fade;
			const bool whole = near_to( fade.value( 0.0 ), 1.0f ) && near_to( fade.target( ), 1.0f );

			// out from 10 s: whole at its start, three quarters gone after half the time, then unseen.
			constexpr double all{ player_fade_seconds };
			fade.start( 0.0f, 10.0 );
			const bool out = near_to( fade.value( 10.0 ), 1.0f ) && near_to( fade.value( 10.0 + all * 0.5 ), 0.25f ) &&
			                 near_to( fade.value( 10.0 + all ), 0.0f ) && near_to( fade.value( 20.0 ), 0.0f );

			// it only falls.
			bool  falls = true;
			float last  = 1.0f;
			for( int step = 1; step <= 30; ++step ) {
				const float value = fade.value( 10.0 + all * step / 30.0 );
				falls             = falls && value <= last;
				last              = value;
			}

			// turned halfway, at a quarter: the rest of the way back takes three quarters of the time. a computer that
			// has been on for weeks changes nothing.
			constexpr double start{ 5000000.0 };
			constexpr double turned{ start + all * 0.5 };
			FadeTiming       back;
			back.start( 0.0f, start );
			back.start( 1.0f, turned );
			const float midway = back.value( turned + all * 0.375 );
			const bool  turns  = near_to( back.value( turned ), 0.25f ) && midway > 0.25f && midway < 1.0f &&
			                   near_to( back.value( turned + all * 0.75 ), 1.0f );

			// a target it is at takes no time, and one past the end is the end.
			FadeTiming still;
			still.start( 3.0f, 6.0 );
			const bool stays = near_to( still.value( 6.0 ), 1.0f );
			still.start( -1.0f, 7.0 );
			const bool ends = near_to( still.target( ), 0.0f ) && near_to( still.value( 7.0 + all ), 0.0f );

			return whole && out && falls && turns && stays && ends;
		}

		// what a faded model is drawn with: its own alpha scaled, in a render mode that alpha counts in.
		bool test_faded_render( ) {
			const bool scaled = faded_alpha( 255, 1.0f ) == 255 && faded_alpha( 255, 0.0f ) == 0 &&
			                    faded_alpha( 255, 0.5f ) == 128 && faded_alpha( 100, 0.5f ) == 50;
			const bool kept  = faded_alpha( 255, 2.0f ) == 255 && faded_alpha( 255, -1.0f ) == 0;
			const bool modes = faded_render_mode( 0 ) == 2 && faded_render_mode( 1 ) == 1 &&
			                   faded_render_mode( 4 ) == 4 && faded_render_mode( 10 ) == 10;

			return scaled && kept && modes;
		}

		// without the game's fields no player fades, and all of them read as whole.
		bool test_fade_not_installed( ) {
			PlayerFade fade;
			const bool refused = !fade.set( 0, false ) && !fade.set( 2, false ) && !fade.installed( );
			const bool whole   = near_to( fade.shown( 0 ), 1.0f ) && near_to( fade.shown( -1 ), 1.0f );
			const bool idle    = !fade.busy( ) && fade.alpha( 0 ) == -1 && fade.gun( 1 ) == -1;

			fade.frame( );
			fade.remove( );

			return refused && whole && idle && !fade.busy( );
		}

		// a player is an entity of the player's class alone, and an index that no entity has is none.
		bool test_player_class( ) {
			FakeClient       client;
			const CoopGuest& guest = client.m_guest;
			const bool       found = guest.player_entity( 1 ) && guest.player_entity( 2 ) && guest.held_weapon( 2 ) == 3 &&
			                   guest.portal_gun_at( 3 );
			const bool refused = !guest.player_entity( 3 ) && !guest.player_entity( 4 ) && !guest.player_entity( 0 ) &&
			                     !guest.player_entity( 5 ) && !guest.portal_gun_at( 2 ) && !guest.portal_gun_at( 0xfff );

			// no field of another entity is read as a player's.
			client.replace_orange( );

			return found && refused && !guest.player_entity( 2 ) && guest.held_weapon( 2 ) == -1;
		}

		// the player, its gun and the gun's clone fade out and come back as the game's own. nobody else is touched.
		bool test_fade_entities( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			const bool alone = FakeClient::untouched( client.m_properties[ 1 ] ) && fade.alpha( 0 ) == -1 &&
			                   client.m_entities[ 1 ].own_methods( );

			fade.set( 1, true );
			std::this_thread::sleep_for( whole_fade );
			fade.frame( );

			return alone && client.orange_whole( ) && !fade.busy( ) && fade.alpha( 1 ) == -1 && fade.gun( 1 ) == -1;
		}

		// what a savestate holds of how the client draws orange, and its load.
		struct drawn_t {
			explicit drawn_t( const FakeClient& client )
			    : m_properties{ client.m_properties }, m_drawn_gun{ client.m_drawn_gun_property },
			      m_hat{ client.m_hat_property }, m_methods{ client.m_entities[ 2 ].m_renderable } {
			}

			void load( FakeClient& client ) const {
				client.m_properties         = m_properties;
				client.m_drawn_gun_property = m_drawn_gun;
				client.m_hat_property       = m_hat;

				// one class draws all four here.
				client.m_entities[ 2 ].m_renderable = m_methods;
				client.m_entities[ 3 ].m_renderable = m_methods;
				client.m_drawn_gun.m_renderable     = m_methods;
				client.m_hat.m_renderable           = m_methods;
			}

			std::array< game_alpha_property_t, 5 > m_properties;
			game_alpha_property_t                  m_drawn_gun;
			game_alpha_property_t                  m_hat;
			void**                                 m_methods;
		};

		// the hooks' removal gives everything back too.
		bool test_fade_removed( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			fade.remove( );
			return client.orange_whole( ) && !fade.installed( );
		}

		// a faded model is drawn solid with the picture behind laid over it, by itself, and has no shadow while less
		// than half of it is shown. one that isn't is drawn by the game's methods.
		bool test_fade_drawing( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			game_render_view_t&     view   = game_renderable_methods_t::m_view;
			int&                    draws  = game_renderable_methods_t::m_draws;
			sdk::IClientRenderable& orange = client.m_entities[ 2 ].renderable( );
			sdk::IClientRenderable& blue   = client.m_entities[ 1 ].renderable( );
			const bool              alone  = !orange.GetClientModelRenderable( ) && blue.GetClientModelRenderable( ) == &blue;

			// a quarter shown.
			draws                = 0;
			view.m_blend         = 0.25f;
			const int  drawn     = orange.DrawModel( sdk::STUDIO_RENDER, nullptr );
			const bool laid_over = drawn == 1 && backdrop.m_kept == 1 && near_to( backdrop.m_covered, 0.75f ) &&
			                       near_to( game_renderable_methods_t::m_drawn_blend, 1.0f ) && near_to( view.m_blend, 0.25f );

			// unseen: neither the model nor its shadow.
			view.m_blend   = 0.0f;
			const int gone = orange.DrawModel( sdk::STUDIO_RENDER, nullptr ) +
			                 orange.DrawModel( sdk::STUDIO_SHADOWDEPTHTEXTURE, nullptr );
			const bool none = gone == 0 && draws == 1;

			// just turned back, it is still less than half there; whole again it has its shadow.
			fade.set( 1, true );
			fade.frame( );
			const bool early = orange.DrawModel( sdk::STUDIO_SHADOWDEPTHTEXTURE, nullptr ) == 0;

			std::this_thread::sleep_for( whole_fade );
			fade.frame( );
			view.m_blend      = 1.0f;
			const bool shadow = orange.DrawModel( sdk::STUDIO_SHADOWDEPTHTEXTURE, nullptr ) == 2;

			return alone && laid_over && none && early && shadow && orange.GetClientModelRenderable( ) == &orange &&
			       backdrop.m_kept == 1;
		}

		// the fade has gone off: said once, with orange as the game draws it, and none starts any more.
		bool off_for_good( PlayerFade& fade, const FakeClient& client, std::string_view reason ) {
			const char* const problem = fade.frame( );
			if( !problem || std::string_view{ problem }.find( reason ) == std::string_view::npos )
				return false;

			return client.orange_whole( ) && !fade.busy( ) && near_to( fade.shown( 1 ), 1.0f ) && !fade.frame( ) &&
			       !fade.set( 1, false ) && !fade.set( 0, false );
		}

		// orange has just begun to fade out. a frame on the clock's same tick would still find it whole.
		bool begin_fade_out( PlayerFade& fade ) {
			if( !fade.set( 1, false ) )
				return false;

			std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
			return true;
		}

		// another tool's method in a model's table, or a game whose table is another: known only once a player fades.
		bool test_fade_unknown_drawing( ) {
			// of the player itself.
			std::array< std::uint8_t, 4 > elsewhere{ };
			game_renderable_methods_t     foreign{ elsewhere.data( ) };
			FakeClient                    client;
			PlayerFade                    fade;
			const char*                   problem{ };
			client.m_entities[ 2 ].m_renderable = foreign.table( );
			if( !install( fade, client, problem ) || !begin_fade_out( fade ) )
				return false;

			const char* const said  = fade.frame( );
			const bool        solid = said && FakeClient::whole( client.m_properties[ 2 ] ) &&
			                   client.m_entities[ 2 ].m_renderable == foreign.table( ) && !fade.busy( ) && !fade.set( 1, false );
			fade.remove( );

			// of its hat alone, with the player's model faded already. the hat's own table stays.
			FakeClient hatted;
			PlayerFade other;
			hatted.m_hat.m_renderable = foreign.table( );
			if( !install( other, hatted, problem ) || !begin_fade_out( other ) )
				return false;

			const bool told = other.frame( ) && hatted.m_hat.m_renderable == foreign.table( );

			hatted.m_hat.m_renderable = game_entity_t::m_methods.table( );
			return solid && told && hatted.orange_whole( ) && !other.busy( ) && !other.set( 1, false );
		}

		// the picture behind a player can't be copied. a savestate from the fade still comes back whole.
		bool test_fade_without_picture( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			const drawn_t faded{ client };
			backdrop.m_ready = false;
			const bool off   = off_for_good( fade, client, "can't be copied" );

			faded.load( client );
			fade.savestate_loaded( );

			return off && client.orange_whole( );
		}

		// the level's end gives everything back, and the next level starts with both players whole.
		bool test_fade_level_end( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			fade.level_end( );
			const bool back = client.orange_whole( ) && !fade.busy( ) && near_to( fade.shown( 1 ), 1.0f );

			fade.frame( );
			return back && client.orange_whole( ) && fade.installed( ) && fade.set( 1, false );
		}

		// a savestate made while orange was gone doesn't bring that back, neither once it faded in nor in the next
		// attempt after an instant restart.
		bool test_fade_savestate_faded( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			const drawn_t faded{ client };
			fade.set( 1, true );
			std::this_thread::sleep_for( whole_fade );
			fade.frame( );
			const bool back_in = client.orange_whole( ) && !fade.busy( );

			// loaded after the fade in.
			faded.load( client );
			fade.savestate_loaded( );
			const bool loaded = client.orange_whole( ) && !fade.busy( );

			// loaded by a restart, which ends the level first.
			fade.set( 1, false );
			std::this_thread::sleep_for( whole_fade );
			fade.frame( );
			fade.level_end( );
			faded.load( client );
			fade.savestate_loaded( );
			fade.frame( );

			return back_in && loaded && client.orange_whole( ) && !fade.busy( );
		}

		// a fade that is on goes on after the load of a savestate made before it.
		bool test_fade_savestate_whole( ) {
			FakeClient    client;
			const drawn_t whole{ client };
			PlayerFade    fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			whole.load( client );
			fade.savestate_loaded( );
			fade.frame( );

			return client.orange_unseen( ) && fade.alpha( 1 ) == 0 && fade.gun( 1 ) == 3;
		}

		// without a fade so far a load leaves the players as the game draws them.
		bool test_fade_savestate_unused( ) {
			FakeClient  client;
			PlayerFade  fade;
			const char* problem{ };
			if( !install( fade, client, problem ) )
				return false;

			fade.savestate_loaded( );
			return FakeClient::untouched( client.m_properties[ 1 ] ) && FakeClient::untouched( client.m_properties[ 2 ] ) &&
			       FakeClient::untouched( client.m_properties[ 3 ] );
		}

		// an entity of another class with a faded player's number is neither faded nor given back.
		bool test_fade_other_class( ) {
			FakeClient client;
			PlayerFade fade;
			if( !fade_out_orange( fade, client ) )
				return false;

			client.replace_orange( );
			fade.frame( );
			const bool none = fade.alpha( 1 ) == -1 && fade.gun( 1 ) == -1;
			fade.remove( );

			return none && FakeClient::untouched( client.m_properties[ 4 ] );
		}

		// an alpha that couldn't be set isn't told as set.
		bool test_fade_without_property( ) {
			FakeClient client;
			client.m_entities[ 2 ].m_property = nullptr;
			client.m_entities[ 3 ].m_property = nullptr;

			PlayerFade  fade;
			const char* problem{ };
			if( !install( fade, client, problem ) || !fade.set( 1, false ) )
				return false;

			std::this_thread::sleep_for( whole_fade );
			fade.frame( );

			return near_to( fade.shown( 1 ), 0.0f ) && fade.alpha( 1 ) == -1 && fade.gun( 1 ) == -1;
		}

		// whether the fade is refused, with the reason, when the client is like that.
		bool refused_with( const client_parts_t& parts, std::string_view reason ) {
			const FakeClient client{ parts };
			PlayerFade       fade;
			const char*      problem{ };
			const bool       installed = install( fade, client, problem );

			return !installed && problem && std::string_view{ problem }.find( reason ) != std::string_view::npos &&
			       !fade.installed( ) && !fade.set( 1, false );
		}

		// nor without what it draws through.
		bool refused_without_drawing( ) {
			const FakeClient client;
			PlayerFade       fade;
			const char*      problem{ };
			const bool       installed = fade.install( client.m_guest, { }, problem );

			return !installed && problem && std::string_view{ problem }.find( "model drawing" ) != std::string_view::npos &&
			       !fade.installed( );
		}

		// without one of the things it needs there is no fade at all.
		bool test_fade_fails_closed( ) {
			client_parts_t no_list;
			no_list.m_list = false;
			client_parts_t no_player;
			no_player.m_player_class = false;
			client_parts_t no_gun;
			no_gun.m_gun_class = false;
			client_parts_t no_clone;
			no_clone.m_clone = false;
			client_parts_t no_wearables;
			no_wearables.m_wearables = false;

			return refused_with( no_list, "told apart" ) && refused_with( no_player, "render fields" ) &&
			       refused_with( no_gun, "told apart" ) && refused_with( no_clone, "what draws a player's gun" ) &&
			       refused_with( no_wearables, "what a player wears" ) && refused_without_drawing( );
		}

		constexpr test_t tests[]{
		    { "fade_timing", test_fade_timing },
		    { "faded_render", test_faded_render },
		    { "fade_not_installed", test_fade_not_installed },
		    { "player_class", test_player_class },
		    { "fade_entities", test_fade_entities },
		    { "fade_removed", test_fade_removed },
		    { "fade_drawing", test_fade_drawing },
		    { "fade_unknown_drawing", test_fade_unknown_drawing },
		    { "fade_without_picture", test_fade_without_picture },
		    { "fade_level_end", test_fade_level_end },
		    { "fade_savestate_faded", test_fade_savestate_faded },
		    { "fade_savestate_whole", test_fade_savestate_whole },
		    { "fade_savestate_unused", test_fade_savestate_unused },
		    { "fade_other_class", test_fade_other_class },
		    { "fade_without_property", test_fade_without_property },
		    { "fade_fails_closed", test_fade_fails_closed },
		};
	}

	test_table_t player_fade_tests( ) noexcept {
		return make_table( tests );
	}
}
