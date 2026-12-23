#include "engine_bridge.h"

#include "console.h"
#include "engine_signatures.h"
#include "game_profile.h"

#include <cmath>
#include <cstring>

// each player's view: angles, eye, crosshair and the world overlay's projection.

namespace p2sr {
	namespace {
		// for act_for: context is the angles.
		bool set_angles( sdk::IVEngineClient& engine, void* context ) {
			engine.SetViewAngles( &static_cast< const vector_t* >( context )->m_x );
			return true;
		}

		bool get_angles( sdk::IVEngineClient& engine, void* context ) {
			engine.GetViewAngles( &static_cast< vector_t* >( context )->m_x );
			return true;
		}
	}

	screen_frame_t* EngineBridge::SceneFrame( void* context, const screen_view_t& area ) {
		// one projection a frame, for its first 3D view; in split screen one
		// per player's view, each into its own part of the screen.
		auto*      bridge       = static_cast< EngineBridge* >( context );
		const bool split_screen = bridge->m_game_state->m_splitscreen;

		// in split screen each slot's view centre, for what is drawn per
		// view outside the overlay (the crosshair's pictures).
		if( split_screen && bridge->m_engine_client && !bridge->m_hooks_removed ) {
			int screen_width = 0, screen_height = 0;
			bridge->m_engine_client->GetScreenSize( screen_width, screen_height );
			view_centre_t& centre =
			    bridge->m_view_centres[ view_slot( true, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) ) ];

			if( view_centre( area, static_cast< float >( screen_width ), static_cast< float >( screen_height ),
			                 centre.m_x, centre.m_y ) )
				centre.m_frame = bridge->m_frame;
		}

		if( !bridge->m_world_draw.busy( ) || !bridge->m_screen_lines )
			return nullptr;

		if( bridge->m_scene_frame != bridge->m_frame ) {
			bridge->m_scene_frame = bridge->m_frame;
			bridge->m_scene_view  = 0;
		}
		else if( !split_screen || bridge->m_scene_view >= 2 ) {
			return nullptr;
		}

		view_matrix_t matrix{ };
		float         width = 0, height = 0;
		if( !bridge->view( matrix, width, height ) )
			return nullptr;

		// in split screen a view not on the screen (the other robot's while
		// one is held full screen, docs/re/splitscreen.md) draws nothing; one
		// covering it is drawn as the only view.
		std::int32_t centre_x{ }, centre_y{ };
		if( split_screen && !view_centre( area, width, height, centre_x, centre_y ) )
			return nullptr;

		const bool      split = split_screen && ( area.m_width < width || area.m_height < height );
		screen_frame_t* frame = bridge->m_screen_lines->begin( );
		if( !frame )
			return nullptr;

		// the slot whose view this is, so the screen rects kept to a slot
		// (each robot's portal indicator) show in their own view.
		const std::uint8_t slot = view_slot( split_screen, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) );
		bridge->m_world_draw.set_slot( slot );

		if( split_screen && bridge->m_scene_view < 2 && bridge->m_logged_slots[ bridge->m_scene_view ] != slot ) {
			// one line when a view's slot changes; the game tests read it.
			bridge->m_logged_slots[ bridge->m_scene_view ] = slot;
			console_detail( "[p2sr] world overlay: view %d draws split-screen slot %d at %.0f,%.0f %.0fx%.0f\n",
			                static_cast< int >( bridge->m_scene_view ), static_cast< int >( slot ),
			                static_cast< double >( area.m_x ), static_cast< double >( area.m_y ),
			                static_cast< double >( area.m_width ), static_cast< double >( area.m_height ) );
		}

		if( split )
			bridge->m_world_draw.frame_view( *frame, matrix, area, bridge->m_scene_view, width, height );
		else
			bridge->m_world_draw.frame( *frame, matrix, width, height );

		++bridge->m_scene_view;
		return frame;
	}

	bool EngineBridge::view( view_matrix_t& matrix, float& width, float& height ) const noexcept {
		if( !m_engine_client || m_hooks_removed )
			return false;

		const float* rows = m_engine_client->WorldToScreenMatrix( );
		if( !rows )
			return false;

		std::memcpy( matrix.m, rows, sizeof( matrix.m ) );
		int screen_width = 0, screen_height = 0;
		m_engine_client->GetScreenSize( screen_width, screen_height );
		width  = static_cast< float >( screen_width );
		height = static_cast< float >( screen_height );

		return width > 0.0f && height > 0.0f;
	}

	// the engine's view calls act for the active split-screen player: for
	// another, it acts for that one and then for the one before again. the
	// slot is clamped to the players there are, so outside split screen
	// only player 0 is acted for.
	bool EngineBridge::act_for( std::int32_t player, bool ( *act )( sdk::IVEngineClient& engine, void* context ),
	                            void*        context ) noexcept {
		const bool in_game = !m_hooks_removed && m_engine_client && m_engine_client->IsInGame( );
		if( !in_game || player < 0 || player > 1 )
			return false;

		sdk::IVEngineClient& engine = *m_engine_client;
		const int            active = engine.GetActiveSplitScreenPlayerSlot( );
		if( active == player )
			return act( engine, context );

		engine.SetActiveSplitScreenPlayerSlot( player );
		const bool acted = engine.GetActiveSplitScreenPlayerSlot( ) == player && act( engine, context );
		engine.SetActiveSplitScreenPlayerSlot( active );

		return acted;
	}

	bool EngineBridge::set_view_angles( std::int32_t player, const vector_t& angles ) noexcept {
		return act_for( player, &set_angles, const_cast< vector_t* >( &angles ) );
	}

	bool EngineBridge::client_view( std::int32_t player, vector_t& angles ) noexcept {
		return act_for( player, &get_angles, &angles );
	}

	bool EngineBridge::ReadSentAngles( sdk::IVEngineClient& engine, void* context ) {
		const auto& own    = *static_cast< sent_angles_t* >( context );
		const void* entity = own.m_bridge->client_entity( engine.GetLocalPlayer( ) );
		if( !entity )
			return false;

		// sent as 0 to 360; a view's pitch is -90 to 90.
		const client_fields_t& fields = own.m_bridge->m_client_fields;
		*own.m_angles                 = { std::remainder( fields.m_eye_pitch.of( entity ), 360.0f ),
		                                  std::remainder( fields.m_eye_yaw.of( entity ), 360.0f ), 0.0f };

		return true;
	}

	bool EngineBridge::sent_eye_angles( std::int32_t player, vector_t& angles ) noexcept {
		if( !m_client_fields.m_eye_pitch.known( ) || !m_client_fields.m_eye_yaw.known( ) )
			return false;

		sent_angles_t ask{ this, &angles };
		return act_for( player, &ReadSentAngles, &ask );
	}

	bool EngineBridge::drawn_view( std::int32_t player, vector_t& eye, vector_t& angles ) const noexcept {
		const bool in_game = !m_hooks_removed && m_engine_client && m_engine_client->IsInGame( );
		if( !in_game || m_engine_client->GetActiveSplitScreenPlayerSlot( ) != player )
			return false;

		view_matrix_t matrix{ };
		float         width{ }, height{ };
		if( !view( matrix, width, height ) )
			return false;

		return view_from_matrix( matrix, eye, angles );
	}

	bool EngineBridge::player_view_offset( vector_t& offset ) noexcept {
		if( m_hooks_removed || !m_game_state || !m_engine_client )
			return false;

		// the same player as the game state's: the client's entity where the
		// server's isn't read, and while a demo plays.
		const game_state_t& state     = *m_game_state;
		const bool          no_server = state.m_coop_role == coop_role_t::guest && !m_server_active;
		if( state.m_demo_playback || m_client_view_slot >= 0 || no_server )
			return client_view_offset( offset );

		const std::int32_t slot   = state.m_splitscreen ? controlled_slot( ) : 0;
		sdk::CBasePlayer*  entity = m_server_active ? player_entity( slot ) : nullptr;
		if( !entity )
			return false;

		// every player is the same class: its data description names the field.
		if( !m_view_offset_looked )
			find_view_offset( *entity );

		if( !m_view_offset.known( ) )
			return false;

		offset = m_view_offset.of( entity );
		return true;
	}

	bool EngineBridge::client_view_offset( vector_t& offset ) const noexcept {
		const bool         slot_read = m_client_view_slot >= 0;
		const std::int32_t local     = slot_read ? m_client_view_slot + 1 : m_engine_client->GetLocalPlayer( );
		const void*        entity    = m_client_fields.m_view_offset.known( ) ? client_entity( local ) : nullptr;
		if( !entity )
			return false;

		offset = m_client_fields.m_view_offset.of( entity );
		return true;
	}

	void EngineBridge::find_view_offset( sdk::CBasePlayer& player ) noexcept {
		m_view_offset_looked = true;

		if( game::portal2_engine_signatures( ).base_entity_get_data_desc_map_slot )
			m_view_offset = field_offset( player.GetDataDescMap( ), "m_vecViewOffset", sdk::field_type_t::vector_type );

		if( !m_view_offset.known( ) )
			add_problem(
			    "engine bridge: the player's view offset field wasn't found; the HUD's position shows no eye" );
	}

	bool EngineBridge::crosshair_drawn( std::int32_t slot, bool& shown ) const noexcept {
		const bool        split = m_game_state && m_game_state->m_splitscreen;
		const std::int8_t drawn = m_crosshair_drawn[ view_slot( split, slot ) ].load( std::memory_order_relaxed );
		if( drawn < 0 || !m_crosshair_should_draw.installed( ) )
			return false;

		shown = drawn != 0;
		return true;
	}

	bool EngineBridge::split_view_centre( std::int32_t slot, std::int32_t& x, std::int32_t& y ) const noexcept {
		const bool split = m_game_state && m_game_state->m_splitscreen;
		if( !split || slot < 0 || slot > 1 )
			return false;

		// seen in this frame or the one before: the views are drawn after
		// the frame event, so a view gone from the screen drops a frame late.
		const view_centre_t& centre = m_view_centres[ slot ];
		const bool           seen   = centre.m_frame != ~std::uint64_t{ } && centre.m_frame <= m_frame;
		if( !seen || m_frame - centre.m_frame > 1 )
			return false;

		x = centre.m_x;
		y = centre.m_y;

		return true;
	}

	// the HUD asks each element every frame whether to draw it; the stock
	// crosshair's answer is kept as it is. In split screen each slot's HUD
	// asks its own panel with that slot active.
	bool P2SR_THISCALL_HOOK EngineBridge::CrosshairShouldDraw( void* self P2SR_EDX ) {
		const bool    shown  = m_original_crosshair_should_draw.load( std::memory_order_acquire )( self );
		EngineBridge* bridge = active( );
		if( !bridge )
			return shown;

		std::uint8_t slot{ };
		if( bridge->m_game_state->m_splitscreen && bridge->m_engine_client )
			slot = view_slot( true, bridge->m_engine_client->GetActiveSplitScreenPlayerSlot( ) );

		bridge->m_crosshair_drawn[ slot ].store( shown ? 1 : 0, std::memory_order_relaxed );
		return shown;
	}
}
