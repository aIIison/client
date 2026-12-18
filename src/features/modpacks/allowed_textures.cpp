#include "modpack_approval.h"

#include <algorithm>
#include <cstring>
#include <iterator>

// the textures a modpack may change in Run mode without the moderators'
// approval (#1338): the speedrun rules' list of allowed custom textures,
// https://rules.portal2.sr/textures/ (source: github.com/p2sr/rules, commit
// 3cb881691a4c84bcfdc29b6336ee97515624f66a), every path on it as written
// there, in lowercase and sorted. update it only from that page.
namespace p2sr::modpacks {
	namespace {
		constexpr const char* allowed_list[]{
		    "materials/models/npcs/glados/glados_selfillum.vtf",
		    "materials/models/npcs/monsters/turret_box.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_angry.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_clean.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_damage.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_light_damaged.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_lights.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_lights01.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_lights02.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_lights03.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_lights_damage.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_skin01.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_skin02.vtf",
		    "materials/models/npcs/personality_sphere/personality_sphere_skin03.vtf",
		    "materials/models/npcs/turret/turret_casing.vtf",
		    "materials/models/npcs/turret/turret_eye.vtf",
		    "materials/models/props/ball_button.vtf",
		    "materials/models/props/ball_button_orange.vtf",
		    "materials/models/props/box_socket.vtf",
		    "materials/models/props/box_socket_orange.vtf",
		    "materials/models/props/metal_box.vtf",
		    "materials/models/props/metal_box_skin001.vtf",
		    "materials/models/props/metal_box_skin002.vtf",
		    "materials/models/props/metal_box_skin003.vtf",
		    "materials/models/props/metal_box_skin004.vtf",
		    "materials/models/props/metal_box_skin005.vtf",
		    "materials/models/props/portal_button_blue.vtf",
		    "materials/models/props/portal_button_destroyed_blue.vtf",
		    "materials/models/props/portal_button_destroyed_orange.vtf",
		    "materials/models/props/portal_button_orange.vtf",
		    "materials/models/props/portal_door_02.vtf",
		    "materials/models/props/portal_door_destroyed.vtf",
		    "materials/models/props/reflecto_cube_shell.vtf",
		    "materials/models/props/reflecto_cube_shell_rusted.vtf",
		    "materials/models/props/stopwatch_finish_line/stopwatch_finish_line_2_colors.vtf",
		    "materials/models/props/stopwatch_finish_line/stopwatch_finish_line_blue.vtf",
		    "materials/models/props/stopwatch_finish_line/stopwatch_finish_line_no_color.vtf",
		    "materials/models/props/stopwatch_finish_line/stopwatch_finish_line_orange.vtf",
		    "materials/models/props/switch.vtf",
		    "materials/models/props/switch_skin002.vtf",
		    "materials/models/props/vert_door/vert_door.vtf",
		    "materials/models/props_bts/bts_clipboard.vtf",
		    "materials/models/props_bts/bts_clipboard_a.vtf",
		    "materials/models/props_bts/bts_clipboard_b.vtf",
		    "materials/models/props_bts/bts_clipboard_c.vtf",
		    "materials/models/props_bts/bts_clipboard_d.vtf",
		    "materials/models/props_gameplay/laser_disc.vtf",
		    "materials/models/props_gameplay/mp_ball.vtf",
		    "materials/models/props_gameplay/mp_ball_orange.vtf",
		    "materials/models/props_motel/tv_screen001.vtf",
		    "materials/models/props_underground/test_chamber_door.vtf",
		    "materials/models/props_underground/underground_door_dynamic.vtf",
		    "materials/models/props_underground/underground_floor_button.vtf",
		    "materials/models/props_underground/underground_testchamber_button.vtf",
		    "materials/models/props_underground/underground_weighted_cube.vtf",
		    "materials/models/weapons/v_models/v_portalgun/potatos_vmodel.vtf",
		    "materials/models/weapons/v_models/v_portalgun/v_portalgun.vtf",
		    "materials/models/weapons/v_models/v_portalgun/v_portalgun_blue.vtf",
		    "materials/models/weapons/v_models/v_portalgun/v_portalgun_orange.vtf",
		    "materials/models/weapons/w_models/portalgun/w_portalgun_orange.vtf",
		    "materials/models/weapons/w_models/portalgun/wportalgun_potatos.vtf",
		    "materials/models/weapons/w_models/w_portalgun/w_portalgun.vtf",
		    "materials/models/weapons/w_models/w_portalgun/w_portalgun_blue.vtf",
		    "materials/signage/coop_animals.vtf",
		    "materials/signage/coop_periodic_table.vtf",
		    "materials/signage/underground_80s_implosion02.vtf",
		    "materials/signage/underground_80s_paradoxes.vtf",
		    "materials/skybox/moon_card_1a.vtf",
		    "materials/sprites/purpleglow1.vtf",
		    "materials/sprites/purplelaser1.vtf",
		    "materials/vgui/portal2logo.vtf",
		    "materials/vgui/spinner.vtf",
		};
	}

	bool allowed_texture( const std::string& path ) noexcept {
		return std::binary_search( std::begin( allowed_list ), std::end( allowed_list ), path.c_str( ), []( const char* left, const char* right ) {
			return std::strcmp( left, right ) < 0;
		} );
	}
}
