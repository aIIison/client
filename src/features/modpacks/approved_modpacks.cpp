#include "modpack_approval.h"

#include <algorithm>
#include <iterator>

// the modpacks the speedrun moderators approved for Run mode, by content: each one's files and their BLAKE3 hashes, in
// path order. add one only once the moderators approved it, from what p2sr_modpacks_manifest <name> prints for the
// approved copy, and say which moderator approved it in a comment above its files. none is yet.
namespace p2sr::modpacks {
	namespace {
		constexpr approved_pack_t approved_list[]{
		    { nullptr, nullptr, 0 },
		};

		// the community's verified modpacks as the moderators list them (2026-12-31): the CRC-32 of each one's whole VPK,
		// the checksum SAR writes into demos (docs/re/modpacks.md, "Run mode").
		constexpr std::uint32_t verified_vpks[]{
		    0x921f2871,  // Rex's Apothicons Servant
		    0x25b9ef9e,  // Rex's Apothicons Servant Cube Mask
		    0xe40fdadc,  // Rex's Mel Gun
		    0x9e6e5158,  // Rex Paralyzer
		    0xe4aaff7d,  // Rex Phlogistinator
		    0x2f0abfbd,  // Rex's Ray Gun
		    0xef509a73,  // Rex's Ray Gun Mk2
		    0x2b274b07,  // Rex's Thundergun
		    0xc0ad601e,  // Blue Planet
		    0x53aa423d,  // Red Planet
		    0xf02e8712,  // Hero's COD4 Deagle
		    0x17ef0612,  // Hero's CSS USP
		    0xbb9c3c2a,  // Hero's M40A3
		    0xf18c66a8,  // Hero's Rocket Launcher
		    0x0da7138b,  // Metallica Bundle
		    0xb78c18d0,  // SickleBrick Pear Gun
		    0x5b304ede,  // Bigger Console Font Size
		    0x166b721c,  // CM Full Map List
		    0xfd4d2c50,  // Fridge Dark Mode UI
		    0x3200599a,  // Old Chat
		    0x159a61b4,  // Old CM Timer
		    0xe899a1c8,  // Old Contimes
		    0xf82b6387,  // Rex's Bendy
		    0xc44679dc,  // Taunt Cheats
		    0xcbe1966c,  // Unity Better Chat
		    0x62bde876,  // Base Pack
		    0xfb56a7b8,  // Ichiban Model
		    0x26117f26,  // 10 fps animated Portal Gun
		    0xf17e62b5,  // Portal Noise Texture
		    0x7ddc995f,  // Ping Menu
		    0x8bb51e9c,  // Hero's COD4 Deagle 2
		    0x8616c67a,  // Alternate Bigger Console Font
		    0xf4a31e27,  // Lexica Minecraft Portal Gun
		    0x7859206d,  // Thwomp Pack
		    0x6ef62a8a,  // UnityUI
		    0x8e2add1b,  // Plush Cubes Glitched
		    0xd13edd60,  // Plush Cubes Not Glitched
		    0x2a7e065d,  // Plushy Ball by Shane
		    0x12562488,  // Antique Cube Plushy by Shane
		    0x20c075aa,  // Water Ripple Portal Textures
		    0xcf3152af,  // Remove Chapter Text Popups
		    0x76eba457,  // RTX Cube
		    0x47055f25,  // CleanUI
		    0x3704262c,  // Hero's Kunai
		    0x2916947e,  // Burger40-4k-UI
		    0x3988cdf9,  // Hero's Kunai
		    0xac70ef3a,  // Hero's Hud
		    0xb231fe2f,  // CleanUI Original
		    0xb4accc0a,  // No PotatOS Portal Gun
		    0xf99263e7,  // Mute Peti Music
		    0x9e93c641,  // Glass Portal Gun
		    0xc4f15639,  // Hopping
		};
	}

	const approved_pack_t* approved_modpacks( ) noexcept {
		return approved_list;
	}

	bool verified_vpk( std::uint32_t crc ) noexcept {
		return std::find( std::begin( verified_vpks ), std::end( verified_vpks ), crc ) != std::end( verified_vpks );
	}
}
