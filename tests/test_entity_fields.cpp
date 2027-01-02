#include "bridge/bridge_logic.h"
#include "bridge/unhurt_robots.h"
#include "client/entities.h"
#include "client/recv_tables.h"
#include "engine/trace.h"
#include "fake_object.h"
#include "linux_build.h"
#include "savestates/arena.h"
#include "server/datamap.h"
#include "server/edict.h"
#include "server/entities.h"
#include "server/portal_player.h"
#include "server/variant.h"
#include "tests.h"
#include "world/map_entities.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace p2sr::tests {
	namespace {
		sdk::RecvProp networked( const char* name, sdk::SendPropType type, std::int32_t offset,
		                         sdk::RecvTable* embedded = nullptr ) {
			sdk::RecvProp prop{ };
			prop.m_pVarName   = name;
			prop.m_RecvType   = type;
			prop.m_Offset     = offset;
			prop.m_pDataTable = embedded;

			return prop;
		}

		// a networked field found by name in a class's table or its base's, only with the type asked for: own fields
		// first, nested offsets add up, a path walks into an embedded table.
		bool test_recv_prop_offset( ) {
			using sdk::recv_prop_offset;

			// three tables: statistics and a base, both reached from the player's.
			sdk::RecvProp  stats_props[]{ networked( "iNumPortalsPlaced", sdk::DPT_Int, 4 ),
			                              networked( "fNumSecondsTaken", sdk::DPT_Float, 0xc ) };
			sdk::RecvTable stats{ stats_props, 2, nullptr, "DT_PortalPlayerStatistics", false, false };

			sdk::RecvProp  base_props[]{ networked( "m_iTeamNum", sdk::DPT_Int, 0xf0 ),
			                             networked( "m_nSkin", sdk::DPT_Int, 0x200 ) };
			sdk::RecvTable base{ base_props, 2, nullptr, "DT_BaseEntity", false, false };

			sdk::RecvProp  player_props[]{ networked( "baseclass", sdk::DPT_DataTable, 0, &base ),
			                               networked( "m_StatsThisLevel", sdk::DPT_DataTable, 0x23c8, &stats ),
			                               networked( "m_nSkin", sdk::DPT_Int, 0x300 ) };
			sdk::RecvTable player{ player_props, 3, nullptr, "DT_Portal_Player", false, false };

			// each path gives its summed offset.
			const bool found =
			    recv_prop_offset( &player, "m_StatsThisLevel.fNumSecondsTaken", sdk::DPT_Float ) == 0x23c8 + 0xc &&
			    recv_prop_offset( &player, "m_StatsThisLevel.iNumPortalsPlaced", sdk::DPT_Int ) == 0x23c8 + 4 &&
			    recv_prop_offset( &player, "m_iTeamNum", sdk::DPT_Int ) == 0xf0 &&
			    recv_prop_offset( &player, "m_nSkin", sdk::DPT_Int ) == 0x300 &&
			    recv_prop_offset( &player, "m_StatsThisLevel", sdk::DPT_DataTable ) == 0x23c8;

			// another type, a name that isn't there, half a path or no table gives -1.
			const bool typed = recv_prop_offset( &player, "m_nSkin", sdk::DPT_Float ) == -1 &&
			                   recv_prop_offset( &player, "m_StatsThisLevel.fNumSecondsTaken", sdk::DPT_Int ) == -1;
			const bool missing = recv_prop_offset( &player, "m_StatsThisLevel.m_iTeamNum", sdk::DPT_Int ) == -1 &&
			                     recv_prop_offset( &player, "m_nSkin.x", sdk::DPT_Int ) == -1 &&
			                     recv_prop_offset( &player, "m_iTeam", sdk::DPT_Int ) == -1 &&
			                     recv_prop_offset( &player, ".m_nSkin", sdk::DPT_Int ) == -1 &&
			                     recv_prop_offset( &player, "", sdk::DPT_Int ) == -1 &&
			                     recv_prop_offset( nullptr, "m_nSkin", sdk::DPT_Int ) == -1;

			return found && typed && missing;
		}

		bool test_find_client_class( ) {
			using sdk::find_client_class;

			// three classes in a list.
			sdk::ClientClass portal{ nullptr, nullptr, "CProp_Portal", nullptr, nullptr, 2 };
			sdk::ClientClass animating{ nullptr, nullptr, "CBaseAnimating", nullptr, &portal, 1 };
			sdk::ClientClass player{ nullptr, nullptr, "CPortal_Player", nullptr, &animating, 0 };

			// found by exact name only.
			return find_client_class( &player, "CProp_Portal" ) == &portal &&
			       find_client_class( &player, "CPortal_Player" ) == &player &&
			       !find_client_class( &player, "CProp_Portal2" ) && !find_client_class( nullptr, "CProp_Portal" ) &&
			       !find_client_class( &player, nullptr );
		}

		// a field found by name in a data map or its base maps, only with the type asked for.
		bool test_field_offset( ) {
			// a class with one field and two more in its base.
			const sdk::typedescription_t root_fields[]{ data_field( "m_takedamage", sdk::FIELD_CHARACTER, 0x23e ),
			                                            data_field( "m_flGravity", sdk::FIELD_FLOAT, 0x318 ) };
			const sdk::datamap_t         root{ root_fields, 2, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_iHealth", sdk::FIELD_INTEGER, 0 ) };
			const sdk::datamap_t         own{ own_fields, 1, "CPortal_Player", &root };

			// both base fields are found; another type, name or no map gives -1.
			const bool found = field_offset( &own, "m_takedamage", sdk::FIELD_CHARACTER ) == 0x23e &&
			                   field_offset( &own, "m_flGravity", sdk::FIELD_FLOAT ) == 0x318;
			const bool typed   = field_offset( &own, "m_flGravity", sdk::FIELD_CHARACTER ) == -1;
			const bool missing = field_offset( &own, "m_nope", sdk::FIELD_FLOAT ) == -1 &&
			                     field_offset( nullptr, "m_flGravity", sdk::FIELD_FLOAT ) == -1;

			return found && typed && missing;
		}

		// CBaseEntity's fields are its own map's, whatever a class made from it calls its fields; one that is missing
		// or of another type stays unknown.
		bool test_server_entity_fields( ) {
			// the base has its flags, its box in an embedded structure and a name of the wrong type; the class on top
			// has flags of its own.
			const sdk::typedescription_t box_fields[]{ data_field( "m_vecMins", sdk::FIELD_VECTOR, 0x8 ),
			                                           data_field( "m_vecMaxs", sdk::FIELD_VECTOR, 0x14 ) };
			const sdk::datamap_t         box{ box_fields, 2, "CCollisionProperty", nullptr };
			const sdk::typedescription_t root_fields[]{ data_field( "m_iClassname", sdk::FIELD_STRING, 0x60 ),
			                                            data_field( "m_iName", sdk::FIELD_INTEGER, 0xd0 ),
			                                            data_field( "m_fFlags", sdk::FIELD_INTEGER, 0xcc ),
			                                            data_field( "m_Collision", sdk::FIELD_EMBEDDED, 0xe8, &box ) };
			const sdk::datamap_t         root{ root_fields, 4, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_fFlags", sdk::FIELD_INTEGER, 0x400 ) };
			const sdk::datamap_t         own{ own_fields, 1, "CTriggerOnce", &root };

			sdk::CBaseEntity::find_fields( &own );
			const auto& fields = sdk::CBaseEntity::fields( );

			// the embedded box adds up.
			const bool found = fields.m_iClassname.offset( ) == 0x60 && fields.m_fFlags.offset( ) == 0xcc &&
			                   fields.m_vecMins.offset( ) == 0xf0 && fields.m_vecMaxs.offset( ) == 0xfc &&
			                   fields.box_known( );
			const bool refused = !fields.m_iName.known( ) && !fields.names_known( ) && !fields.m_flGravity.known( ) &&
			                     !fields.place_known( ) && !fields.movement_known( );

			// without a map nothing is known.
			sdk::CBaseEntity::find_fields( nullptr );
			return found && refused && !fields.m_iClassname.known( ) && !fields.box_known( );
		}

		// the player's, a portal's and a portal gun's own fields, read from an entity laid out to match.
		bool test_server_class_fields( ) {
			// the player's statistics and funnel are in embedded structures.
			const sdk::typedescription_t stats_fields[]{ data_field( "iNumPortalsPlaced", sdk::FIELD_INTEGER, 0x4 ) };
			const sdk::datamap_t         stats{ stats_fields, 1, "PortalPlayerStatistics_t", nullptr };
			const sdk::typedescription_t local_fields[]{ data_field( "m_hTractorBeam", sdk::FIELD_EHANDLE, 0x8 ),
			                                             data_field( "m_InAirState", sdk::FIELD_INTEGER, 0x4 ) };
			const sdk::datamap_t         local{ local_fields, 2, "CPortalPlayerLocalData", nullptr };
			const sdk::typedescription_t crouch_fields[]{ data_field( "m_bDucked", sdk::FIELD_BOOLEAN, 0x0 ),
			                                              data_field( "m_bDucking", sdk::FIELD_BOOLEAN, 0x1 ),
			                                              data_field( "m_nDuckTimeMsecs", sdk::FIELD_INTEGER, 0x4 ) };
			const sdk::datamap_t         crouch{ crouch_fields, 3, "CPlayerLocalData", nullptr };
			const sdk::typedescription_t player_fields[]{
			    data_field( "m_hActiveWeapon", sdk::FIELD_EHANDLE, 0x10 ),
			    data_field( "m_StatsThisLevel", sdk::FIELD_EMBEDDED, 0x20, &stats ),
			    data_field( "m_PortalLocal", sdk::FIELD_EMBEDDED, 0x30, &local ),
			    data_field( "m_Local", sdk::FIELD_EMBEDDED, 0x28, &crouch ) };
			const sdk::datamap_t player_map{ player_fields, 4, "CPortal_Player", nullptr };

			// a portal without its placed position, as an update might leave it.
			const sdk::typedescription_t portal_fields[]{ data_field( "m_iLinkageGroupID", sdk::FIELD_CHARACTER, 0x4 ),
			                                              data_field( "m_bIsPortal2", sdk::FIELD_BOOLEAN, 0x5 ),
			                                              data_field( "m_bActivated", sdk::FIELD_BOOLEAN, 0x6 ) };
			const sdk::datamap_t         portal_map{ portal_fields, 3, "CProp_Portal", nullptr };

			alignas( 4 ) std::uint8_t bytes[ 0x40 ]{ };
			put( bytes, 0x4, std::uint8_t{ 3 } );
			put( bytes, 0x5, std::uint8_t{ 1 } );
			put( bytes, 0x10, std::uint32_t{ 0x0003012a } );
			put( bytes, 0x24, std::int32_t{ 12 } );
			put( bytes, 0x29, std::uint8_t{ 1 } );
			put( bytes, 0x2c, std::int32_t{ 984 } );
			put( bytes, 0x34, std::int32_t{ 3 } );
			put( bytes, 0x38, std::uint32_t{ 77 } );
			put( bytes, 0x3c, std::int32_t{ 2 } );

			// each class reads its own fields through its accessors.
			sdk::CBasePlayer::find_fields( &player_map );
			auto*      player = reinterpret_cast< sdk::CBasePlayer* >( bytes );
			const bool read   = player->m_hActiveWeapon( ) == 0x0003012a && player->iNumPortalsPlaced( ) == 12 &&
			                  player->m_hTractorBeam( ).m_handle == 77 && player->m_hTractorBeam( ).m_count == 2 &&
			                  player->m_InAirState( ) == 3 && !sdk::CBasePlayer::fields( ).m_hViewModel.known( ) &&
			                  sdk::CBasePlayer::fields( ).crouch_known( ) && player->m_bDucking( ) &&
			                  !player->m_bDucked( ) && player->m_nDuckTimeMsecs( ) == 984;

			sdk::CProp_Portal::find_fields( &portal_map );
			const auto* portal = reinterpret_cast< const sdk::CProp_Portal* >( bytes );
			const bool  pair   = sdk::CProp_Portal::fields( ).pair_known( ) && portal->m_iLinkageGroupID( ) == 3 &&
			                  portal->m_bIsPortal2( ) && !portal->m_bActivated( ) &&
			                  !sdk::CProp_Portal::fields( ).placement_known( );

			// a portal's map has no portal gun's field.
			sdk::CWeaponPortalgun::find_fields( &portal_map );
			const bool refused = !sdk::CWeaponPortalgun::fields( ).m_iPortalLinkageGroupID.known( );

			sdk::CBasePlayer::find_fields( nullptr );
			sdk::CProp_Portal::find_fields( nullptr );
			return read && pair && refused;
		}

		// the client's classes find their fields in their networked variables and read them through their accessors.
		bool test_client_class_fields( ) {
			// a model's fields are its base's but one; the portal's owner has the wrong type; no portal gun is there.
			sdk::RecvProp  base_props[]{ networked( "m_nModelIndex", sdk::DPT_Int, 0x10 ),
			                             networked( "m_clrRender", sdk::DPT_Int, 0x14 ),
			                             networked( "m_iTeamNum", sdk::DPT_Int, 0x18 ),
			                             networked( "m_nRenderMode", sdk::DPT_Int, 0x1c ),
			                             networked( "m_nRenderFX", sdk::DPT_Int, 0x1d ) };
			sdk::RecvTable base{ base_props, 5, nullptr, "DT_BaseEntity", false, false };
			sdk::RecvProp  model_props[]{ networked( "baseclass", sdk::DPT_DataTable, 0, &base ),
			                              networked( "m_nSkin", sdk::DPT_Int, 0x12 ) };
			sdk::RecvTable model{ model_props, 2, nullptr, "DT_BaseAnimating", false, false };
			sdk::RecvProp  portal_props[]{ networked( "m_ptOrigin", sdk::DPT_Vector, 0x20 ),
			                               networked( "m_bIsPortal2", sdk::DPT_Int, 0x2c ),
			                               networked( "m_bActivated", sdk::DPT_Int, 0x2d ),
			                               networked( "m_hFiredByPlayer", sdk::DPT_Float, 0x30 ) };
			sdk::RecvTable portal{ portal_props, 4, nullptr, "DT_Prop_Portal", false, false };

			sdk::ClientClass entities{ nullptr, nullptr, "CBaseEntity", &base, nullptr, 0 };
			sdk::ClientClass models{ nullptr, nullptr, "CBaseAnimating", &model, &entities, 1 };
			sdk::ClientClass portals{ nullptr, nullptr, "CProp_Portal", &portal, &models, 2 };

			alignas( 4 ) std::uint8_t bytes[ 0x40 ]{ };
			put( bytes, 0x10, std::int16_t{ 298 } );
			put( bytes, 0x12, std::uint8_t{ 2 } );
			put( bytes, 0x14, std::uint32_t{ 0x04030201 } );
			put( bytes, 0x18, std::int32_t{ 3 } );
			put( bytes, 0x1c, std::uint8_t{ 4 } );
			put( bytes, 0x1d, std::uint8_t{ 5 } );
			put( bytes, 0x20, vector_t{ 1.0f, 2.0f, 3.0f } );
			put( bytes, 0x2d, std::uint8_t{ 1 } );

			// a model, with the fields of its own table and the base's.
			sdk::find_client_fields( &portals );
			auto*      animating = reinterpret_cast< sdk::C_BaseAnimating* >( bytes );
			const bool read      = animating->m_nModelIndex( ) == 298 && animating->m_nSkin( ) == 2 &&
			                  animating->m_clrRender( )[ 2 ] == 3 && animating->m_iTeamNum( ) == 3 &&
			                  sdk::C_BaseEntity::fields( ).render_known( ) && animating->m_nRenderMode( ) == 4 &&
			                  animating->m_nRenderFX( ) == 5 &&
			                  !sdk::C_BaseAnimating::fields( ).model_known( ) &&
			                  sdk::C_BaseAnimating::client_class( ) == &models;

			// a portal, without the field of another type.
			const auto* placed = reinterpret_cast< const sdk::C_Prop_Portal* >( bytes );
			const bool  known  = placed->m_ptOrigin( ).m_y == 2.0f && placed->m_bActivated( ) &&
			                   !placed->m_bIsPortal2( ) && !sdk::C_Prop_Portal::fields( ).m_hFiredByPlayer.known( ) &&
			                   !sdk::C_Prop_Portal::fields( ).all_known( );

			// a class the client doesn't have knows nothing, and without the list none does.
			const bool absent = !sdk::C_WeaponPortalgun::client_class( ) &&
			                    !sdk::C_WeaponPortalgun::fields( ).portals_known( ) &&
			                    !sdk::C_Portal_Player::fields( ).movement_known( );
			sdk::find_client_fields( nullptr );

			return read && known && absent && !sdk::C_BaseEntity::fields( ).m_iTeamNum.known( ) &&
			       !sdk::C_Prop_Portal::fields( ).m_ptOrigin.known( ) && !sdk::C_Prop_Portal::client_class( );
		}

		// finds a field by name and reads it from the entity.
		bool read_field( EntityFieldCache& cache, const sdk::datamap_t& own, const void* from, const char* name,
		                 std::int64_t& value ) {
			sdk::fieldtype_t type{ };
			std::ptrdiff_t   offset{ };

			return cache.find( &own, name, type, offset ) && entity_field_value( from, type, offset, value );
		}

		// a server entity's field by name, from a fake data map: int, bool, rounded float and handles, from the class
		// or its base; false for an unknown field, another type and a null entity.
		bool test_entity_field( ) {
			// a data map with a base map, and an entity laid out to match.
			const sdk::typedescription_t root_fields[]{ data_field( "m_bDisabled", sdk::FIELD_BOOLEAN, 0x10 ),
			                                            data_field( "m_vecOrigin", sdk::FIELD_VECTOR, 0x20 ),
			                                            data_field( "m_nNextThinkTick", sdk::FIELD_TICK, 0x30 ) };
			const sdk::datamap_t         root{ root_fields, 3, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_nSequence", sdk::FIELD_INTEGER, 0x40 ),
			                                           data_field( "m_flPlaybackRate", sdk::FIELD_FLOAT, 0x44 ),
			                                           data_field( "m_hGroundEntity", sdk::FIELD_EHANDLE, 0x48 ),
			                                           data_field( "m_hSourcePortal", sdk::FIELD_EHANDLE, 0x4c ) };
			const sdk::datamap_t         own{ own_fields, 4, "CBaseAnimating", &root };
			std::uint8_t                 entity[ 0x60 ]{ };
			put( entity, 0x10, std::uint8_t{ 1 } );
			put( entity, 0x30, std::int32_t{ 647 } );
			put( entity, 0x40, std::int32_t{ -7 } );
			put( entity, 0x44, 2.6f );
			put( entity, 0x48, std::uint32_t{ 0x0003012a } );  // serial 3, entity 298
			put( entity, 0x4c, std::uint32_t{ 0xffffffff } );  // none

			// read each supported type by name.
			EntityFieldCache cache;

			std::int64_t sequence = 0, disabled = 0, rate = 0, again = 0, other = 0;
			const bool   found = read_field( cache, own, entity, "m_nSequence", sequence ) && sequence == -7 &&
			                   read_field( cache, own, entity, "m_bDisabled", disabled ) && disabled == 1 &&
			                   read_field( cache, own, entity, "m_flPlaybackRate", rate ) && rate == 3;

			// a handle gives its entity index, or -1 for none.
			std::int64_t ground = 0, source = 0;
			const bool   handles = read_field( cache, own, entity, "m_hGroundEntity", ground ) && ground == 298 &&
			                     read_field( cache, own, entity, "m_hSourcePortal", source ) && source == -1;

			// a tick from the base map, and a second read from the cache.
			std::int64_t think = 0;
			const bool   tick  = read_field( cache, own, entity, "m_nNextThinkTick", think ) && think == 647;
			const bool   kept  = read_field( cache, own, entity, "m_nSequence", again ) && again == -7;

			// an unknown name (twice), another type, a null entity, map or name.
			const bool refused = !read_field( cache, own, entity, "m_nope", other ) &&
			                     !read_field( cache, own, entity, "m_nope", other ) &&
			                     !read_field( cache, own, entity, "m_vecOrigin", other ) &&
			                     !read_field( cache, own, nullptr, "m_nSequence", other );
			sdk::fieldtype_t type{ };
			std::ptrdiff_t   offset{ };
			const bool       empty = !cache.find( nullptr, "m_nSequence", type, offset ) &&
			                   !cache.find( &own, nullptr, type, offset );

			return found && handles && tick && kept && refused && empty;
		}

		// a dotted name goes through embedded structures, their base maps included; the value is read from the entity's
		// start.
		bool test_embedded_field( ) {
			// data maps two structures deep, the middle one reached through a base map.
			const sdk::typedescription_t deep_fields[]{ data_field( "m_nCount", sdk::FIELD_INTEGER, 0x4 ) };
			const sdk::datamap_t         deep{ deep_fields, 1, "deep", nullptr };
			const sdk::typedescription_t inner_fields[]{ data_field( "m_hTractorBeam", sdk::FIELD_EHANDLE, 0x18 ),
			                                             data_field( "m_Deep", sdk::FIELD_EMBEDDED, 0x20, &deep ) };
			const sdk::datamap_t         inner{ inner_fields, 2, "CPortalPlayerLocalData", nullptr };
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_PortalLocal", sdk::FIELD_EMBEDDED, 0x40, &inner ) };
			const sdk::datamap_t         root{ root_fields, 1, "CPortal_Player", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_iHealth", sdk::FIELD_INTEGER, 0x8 ) };
			const sdk::datamap_t         own{ own_fields, 1, "own", &root };

			const auto offset = [ & ]( const char* name, sdk::fieldtype_t type ) {
				return field_offset( &own, name, type );
			};

			// nested names resolve; a wrong type, part or separator doesn't.
			const bool found = offset( "m_PortalLocal.m_hTractorBeam", sdk::FIELD_EHANDLE ) == 0x58 &&
			                   offset( "m_PortalLocal.m_Deep.m_nCount", sdk::FIELD_INTEGER ) == 0x64;
			const bool refused = offset( "m_PortalLocal.m_hTractorBeam", sdk::FIELD_FLOAT ) == -1 &&
			                     offset( "m_PortalLocal.m_nope", sdk::FIELD_EHANDLE ) == -1 &&
			                     offset( "m_nope.m_hTractorBeam", sdk::FIELD_EHANDLE ) == -1 &&
			                     offset( "m_iHealth.m_nCount", sdk::FIELD_INTEGER ) == -1 &&
			                     offset( "m_PortalLocal.", sdk::FIELD_EHANDLE ) == -1 &&
			                     offset( "m_Portal.m_hTractorBeam", sdk::FIELD_EHANDLE ) == -1;

			// an entity with a handle where the embedded field lands.
			std::uint8_t entity[ 0x80 ]{ };
			put( entity, 0x58, std::uint32_t{ 0x0003012a } );
			EntityFieldCache cache;
			sdk::fieldtype_t type{ };
			std::ptrdiff_t   at{ };
			std::int64_t     beam = 0;

			// the offsets add up, bad paths are refused and the value reads from the entity.
			return found && refused && cache.find( &own, "m_PortalLocal.m_hTractorBeam", type, at ) &&
			       entity_field_value( entity, type, at, beam ) && beam == 298;
		}

		// what held_by_game says of a player with these flags at 0x10 and this view entity at 0x14.
		bool player_like_this_held( const sdk::CGlobalVars& globals, std::uint32_t flags, std::uint32_t view ) {
			alignas( 4 ) std::uint8_t bytes[ 0x20 ]{ };
			put( bytes, 0x10, flags );
			put( bytes, 0x14, view );

			return held_by_game( globals, *reinterpret_cast< const sdk::CBasePlayer* >( bytes ) );
		}

		// a player is held while it is frozen or looks through a camera that is still there, and never when a field that
		// says so is missing.
		bool test_held_by_game( ) {
			// the player's two fields.
			const sdk::typedescription_t root_fields[]{ data_field( "m_fFlags", sdk::FIELD_INTEGER, 0x10 ) };
			const sdk::datamap_t         root{ root_fields, 1, "CBaseEntity", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( "m_hViewEntity", sdk::FIELD_EHANDLE, 0x14 ) };
			const sdk::datamap_t         own{ own_fields, 1, "CPortal_Player", &root };

			// a camera with serial 3 in edict 2 of three; the others are empty.
			std::uint32_t         camera_handle{ 0x00030002 };
			constexpr std::size_t handle_slot = os::linux_build ? 3 : 2;
			fake_object_t         camera;
			camera.m_table[ handle_slot ]   = reinterpret_cast< void* >( &note0< handle_slot > );
			camera.m_results[ handle_slot ] = &camera_handle;

			constexpr std::size_t entity_slot = os::linux_build ? 6 : 5;
			fake_object_t         unknown;
			unknown.m_table[ entity_slot ]   = reinterpret_cast< void* >( &note0< entity_slot > );
			unknown.m_results[ entity_slot ] = &camera;

			sdk::edict_t edicts[ 3 ]{ };
			edicts[ 2 ].m_pUnk = reinterpret_cast< sdk::IServerUnknown* >( &unknown );

			sdk::CGlobalVars globals{ };
			globals.maxEntities = 3;
			globals.pEdicts     = edicts;

			const auto held = [ &globals ]( std::uint32_t flags, std::uint32_t view ) {
				return player_like_this_held( globals, flags, view );
			};

			sdk::CBaseEntity::find_fields( &own );
			sdk::CBasePlayer::find_fields( &own );

			// on the ground and crouched is free; frozen or behind the camera is held.
			constexpr std::uint32_t moving = sdk::FL_ONGROUND | sdk::FL_DUCKING;
			const bool              free   = !held( moving, sdk::INVALID_EHANDLE_INDEX );
			const bool              frozen = held( moving | sdk::FL_FROZEN, sdk::INVALID_EHANDLE_INDEX ) && sdk::FL_FROZEN == 0x20;
			const bool              views  = held( moving, camera_handle );

			// a camera that is gone holds nobody: its index is another entity's, empty or out of range.
			const bool stale = !held( moving, 0x00020002 ) && !held( moving, 0x00030001 ) && !held( moving, 0x00030007 );

			// without either field nobody is held, whatever the other one says.
			sdk::CBasePlayer::find_fields( &root );
			const bool no_view = !held( sdk::FL_FROZEN, camera_handle );
			sdk::CBasePlayer::find_fields( &own );
			sdk::CBaseEntity::find_fields( nullptr );
			const bool no_flags = !held( sdk::FL_FROZEN, camera_handle );
			sdk::CBasePlayer::find_fields( nullptr );

			return free && frozen && views && stale && no_view && no_flags;
		}

		// a sweep meets only the entities listed, or everything but one.
		bool test_sweep_filter( ) {
			// a list of two, an empty list, everything but one, and a list with no entities given.
			const std::int32_t only[]{ 2, 298 };
			const SweepFilter  listed{ only, 2, 298 };
			const SweepFilter  none{ only, 0, -1 };
			const SweepFilter  all{ nullptr, 0, 2 };
			const SweepFilter  entities{ nullptr, 1, 2 };

			// each hits what it should and asks for the matching kind of trace.
			return listed.hits( 2 ) && listed.hits( 298 ) && !listed.hits( 0 ) && !listed.hits( 3 ) &&
			       listed.GetTraceType( ) == sdk::TRACE_ENTITIES_ONLY && !none.hits( 2 ) && !none.hits( 0 ) &&
			       none.GetTraceType( ) == sdk::TRACE_ENTITIES_ONLY && all.hits( 0 ) && all.hits( 298 ) &&
			       !all.hits( 2 ) && all.GetTraceType( ) == sdk::TRACE_EVERYTHING && entities.hits( 298 ) &&
			       !entities.hits( 2 ) && entities.GetTraceType( ) == sdk::TRACE_ENTITIES_ONLY;
		}

		// or the world and everything but a list.
		bool test_sweep_past_filter( ) {
			const std::int32_t    past[]{ 1, 298, -1 };
			const SweepPastFilter filter{ past, 3 };

			return !filter.hits( 1 ) && !filter.hits( 298 ) && filter.hits( 0 ) && filter.hits( 2 ) &&
			       filter.GetTraceType( ) == sdk::TRACE_EVERYTHING;
		}

		// the ray is the box's centre and half size, and leads back to the place it was asked for.
		bool test_sweep_ray( ) {
			// a swept player box, and a point that doesn't move.
			const sdk::Ray_t box   = sweep_ray( { 10, 20, 30 }, { 14, 20, 30 }, { -16, -16, 0 }, { 16, 16, 72 } );
			const sdk::Ray_t still = sweep_ray( { 10, 20, 30 }, { 10, 20, 30 }, { }, { } );

			// the box starts at its centre with half extents; only the point is a ray.
			return box.m_Start.m_x == 10 && box.m_Start.m_y == 20 && box.m_Start.m_z == 66 &&
			       box.m_StartOffset.m_z == -36 && box.m_Delta.m_x == 4 && box.m_Delta.m_z == 0 &&
			       box.m_Extents.m_x == 16 && box.m_Extents.m_y == 16 && box.m_Extents.m_z == 36 && box.m_IsSwept &&
			       !box.m_IsRay && !still.m_IsSwept && still.m_IsRay;
		}

		bool near_value( float a, float b ) {
			return std::fabs( a - b ) < 0.01f;
		}

		// the trigger's names, its box and the embedded output before the base map's two.
		bool trigger_was_read( const map_entities_t& entities ) {
			const map_entity_t& read = entities.m_entities[ 0 ];

			// its names, and a box of the right size, turn and centre.
			if( std::strcmp( read.m_class_name, "trigger_once" ) != 0 ||
			    std::strcmp( read.m_target_name, "door_trigger" ) != 0 || !read.m_bounds ||
			    !near_value( read.m_size.m_x, 20.0f ) || !near_value( read.m_size.m_y, 40.0f ) ||
			    !near_value( read.m_size.m_z, 40.0f ) || !near_value( read.m_yaw, 90.0f ) ||
			    !near_value( read.m_center.m_x, 100.0f ) || !near_value( read.m_center.m_y, 10.0f ) ||
			    !near_value( read.m_center.m_z, 20.0f ) )
				return false;

			// the three outputs, in the order the maps give them.
			return read.m_first_output == 0 && read.m_output_count == 3 &&
			       std::strcmp( entities.m_outputs[ 0 ].m_target, "lift" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 1 ].m_target, "door_0" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 1 ].m_input, "Open" ) == 0 &&
			       std::strcmp( entities.m_outputs[ 2 ].m_input, "Trigger" ) == 0;
		}

		// an entity's names, box and outputs, read through its data maps as the server lays them out.
		bool test_map_entities( ) {
			const int ops{ };  // the output fields' save/restore ops

			// the actions: door_0.Open then relay.Trigger; an embedded output's lift.Enable.
			sdk::CEventAction relay{ "relay", "Trigger", nullptr, 0.0f, 0, 0, nullptr };
			sdk::CEventAction door{ "door_0", "Open", nullptr, 0.0f, 0, 0, &relay };
			sdk::CEventAction lift{ "lift", "Enable", nullptr, 0.0f, 0, 0, nullptr };

			// the maps: CBaseEntity's with m_OnUser1 and its collision box; an embedded struct's with
			// an output; the entity's own, embedding that struct, based on the first.
			const sdk::typedescription_t box_fields[]{ data_field( "m_vecMins", sdk::FIELD_VECTOR, 0x8 ),
			                                           data_field( "m_vecMaxs", sdk::FIELD_VECTOR, 0x14 ) };
			const sdk::datamap_t         box{ box_fields, 2, "CCollisionProperty", nullptr };
			const sdk::typedescription_t root_fields[]{
			    data_field( "m_iClassname", sdk::FIELD_STRING, 0x60 ),
			    data_field( "m_iName", sdk::FIELD_STRING, 0xd0 ),
			    data_field( "m_vecAbsOrigin", sdk::FIELD_POSITION_VECTOR, 0x1cc ),
			    data_field( "m_angAbsRotation", sdk::FIELD_VECTOR, 0x1d8 ),
			    data_field( "m_Collision", sdk::FIELD_EMBEDDED, 0xe8, &box ),
			    data_field( known_output, sdk::FIELD_VOID, 0x800, nullptr, &ops ) };
			const sdk::datamap_t         root{ root_fields, 6, "CBaseEntity", nullptr };
			const sdk::typedescription_t inner_fields[]{ data_field( nullptr, sdk::FIELD_VOID, 0x20, nullptr, &ops ) };
			const sdk::datamap_t         inner{ inner_fields, 1, "inner", nullptr };
			const sdk::typedescription_t own_fields[]{ data_field( nullptr, sdk::FIELD_FLOAT, 0 ),
			                                           data_field( nullptr, sdk::FIELD_EMBEDDED, 0x900, &inner ) };
			const sdk::datamap_t         own{ own_fields, 2, "CTriggerOnce", &root };

			// a trigger 20 x 40 x 40 at 100 0 0, its box off its origin and turned a quarter.
			alignas( 4 ) std::uint8_t entity[ 0x1000 ]{ };
			auto*                     trigger = reinterpret_cast< sdk::CBaseEntity* >( entity );
			put( entity, 0x60, "trigger_once" );
			put( entity, 0xd0, "door_trigger" );
			put( entity, 0x1cc, vector_t{ 100.0f, 0.0f, 0.0f } );
			put( entity, 0x1d8, vector_t{ 0.0f, 90.0f, 0.0f } );
			put( entity, 0xf0, vector_t{ 0.0f, -20.0f, 0.0f } );
			put( entity, 0xfc, vector_t{ 20.0f, 20.0f, 40.0f } );
			reinterpret_cast< sdk::CBaseEntityOutput* >( entity + 0x800 )->m_ActionList        = &door;
			reinterpret_cast< sdk::CBaseEntityOutput* >( entity + 0x900 + 0x20 )->m_ActionList = &lift;

			// read it as the game would.
			sdk::CBaseEntity::find_fields( &own );
			const void*    outputs = output_operations( &own );
			map_entities_t entities;
			read_map_entity( trigger, &own, outputs, entities );

			// one entity, with its names, turned box and three outputs.
			const bool read = outputs == &ops && entities.m_entities.size( ) == 1 && trigger_was_read( entities );

			// flat, without outputs: nothing to draw or follow, so not kept.
			put( entity, 0xfc, vector_t{ 20.0f, 20.0f, 0.0f } );
			read_map_entity( trigger, &own, nullptr, entities );
			sdk::CBaseEntity::find_fields( nullptr );

			return read && entities.m_entities.size( ) == 1;
		}

		// a hit of this much is kept from orange; whether it counts as one that would have killed them.
		bool counts_as_deadly( const sdk::CBasePlayer* orange, float damage ) {
			sdk::CTakeDamageInfo hit{ };
			hit.m_flDamage = damage;

			const std::uint32_t before = UnhurtRobots::deadly_hits( 1 );
			UnhurtRobots::keep_off( orange, hit );

			return UnhurtRobots::deadly_hits( 1 ) == before + 1;
		}

		// hits spare only the robot the client made unhurtable, for as long as the game doesn't make it hurtable again.
		// those that would have killed it are counted.
		bool test_unhurt_robots( ) {
			const sdk::typedescription_t fields[]{ data_field( "m_takedamage", sdk::FIELD_CHARACTER, 0x4 ),
			                                       data_field( "m_iHealth", sdk::FIELD_INTEGER, 0x8 ) };
			const sdk::datamap_t         map{ fields, 2, "CBaseEntity", nullptr };

			alignas( 4 ) std::uint8_t blue_bytes[ 0xc ]{ };
			alignas( 4 ) std::uint8_t orange_bytes[ 0xc ]{ };
			auto* const               blue   = reinterpret_cast< sdk::CBasePlayer* >( blue_bytes );
			auto* const               orange = reinterpret_cast< sdk::CBasePlayer* >( orange_bytes );

			// the client protects orange, and the game itself blue.
			sdk::CBaseEntity::find_fields( &map );
			UnhurtRobots::set( 1, orange );
			const bool spared = UnhurtRobots::has( orange ) && !UnhurtRobots::has( blue );

			// of 100, it would live through 99.
			put( orange_bytes, 0x8, std::int32_t{ 100 } );
			const bool counted = !counts_as_deadly( orange, 99.0f ) && counts_as_deadly( orange, 100.0f ) &&
			                     UnhurtRobots::deadly_hits( 0 ) == 0;

			// a spawn makes it hurtable.
			orange->m_takedamage( ) = sdk::DAMAGE_YES;
			const bool spawned      = !UnhurtRobots::has( orange );

			// and the end of its run.
			orange->m_takedamage( ) = sdk::DAMAGE_NO;
			UnhurtRobots::set( 1, nullptr );
			const bool ended = !UnhurtRobots::has( orange );

			sdk::CBaseEntity::find_fields( nullptr );
			return spared && counted && spawned && ended;
		}

		// the method that is hooked for them is the one the game calls at a hit.
		bool test_unhurt_robots_slot( ) {
			// CBaseEntity::TakeDamage's call, with the slot's offset at the end: server.dll 012cfbc8 and server.so ff9c09b4.
			static constexpr std::uint8_t on_windows[]{ 0x8b, 0x07, 0x8b, 0x90, 0x0c, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t on_linux[]{ 0x50, 0x53, 0xff, 0x91, 0x10, 0x01, 0x00, 0x00 };

			std::uint32_t offset{ };
			std::memcpy( &offset, ( os::linux_build ? on_linux : on_windows ) + 4, sizeof( offset ) );

			void*       table[ 80 ]{ };
			void**      object = table;
			const auto* robot  = reinterpret_cast< const sdk::CPortal_Player* >( &object );

			return ( &robot->OnTakeDamage ).m_slot == table + offset / sizeof( void* );
		}

		constexpr test_t tests[]{
		    { "recv_prop_offset", test_recv_prop_offset },
		    { "find_client_class", test_find_client_class },
		    { "client_class_fields", test_client_class_fields },
		    { "map_entities", test_map_entities },
		    { "field_offset", test_field_offset },
		    { "entity_field", test_entity_field },
		    { "embedded_field", test_embedded_field },
		    { "held_by_game", test_held_by_game },
		    { "sweep_filter", test_sweep_filter },
		    { "sweep_past_filter", test_sweep_past_filter },
		    { "sweep_ray", test_sweep_ray },
		    { "server_entity_fields", test_server_entity_fields },
		    { "server_class_fields", test_server_class_fields },
		    { "unhurt_robots", test_unhurt_robots },
		    { "unhurt_robots_slot", test_unhurt_robots_slot },
		};
	}

	const add_tests_t add{ tests };
}
