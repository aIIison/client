#pragma once

#include <cstddef>
#include <cstdint>

// a texture's file (the public SDK's vtf/vtf.h).
namespace p2sr::sdk {

	// clamped on both sides, without mip levels and level of detail, and with a whole byte of alpha.
	inline constexpr std::uint32_t TEXTUREFLAGS_CLAMPS{ 0x4 };
	inline constexpr std::uint32_t TEXTUREFLAGS_CLAMPT{ 0x8 };
	inline constexpr std::uint32_t TEXTUREFLAGS_NOMIP{ 0x100 };
	inline constexpr std::uint32_t TEXTUREFLAGS_NOLOD{ 0x200 };
	inline constexpr std::uint32_t TEXTUREFLAGS_EIGHTBITALPHA{ 0x2000 };

	// three ImageFormats (bitmap/imageformat.h).
	inline constexpr std::int32_t IMAGE_FORMAT_UNKNOWN{ -1 };
	inline constexpr std::int32_t IMAGE_FORMAT_BGRA8888{ 12 };
	inline constexpr std::int32_t IMAGE_FORMAT_DXT1{ 13 };

#pragma pack( push, 1 )
	// the header of version 7.2; the pixels follow. in the SDK it is three structures, each made of the one before it.
	struct VTFFileHeaderV7_2_t {
		char          fileTypeString[ 4 ];
		std::int32_t  version[ 2 ];
		std::int32_t  headerSize;
		std::uint16_t width;
		std::uint16_t height;
		std::uint32_t flags;
		std::uint16_t numFrames;
		std::uint16_t startFrame;
		std::uint8_t  m_unknown_1c[ 4 ];
		float         reflectivity[ 3 ];
		std::uint8_t  m_unknown_2c[ 4 ];
		float         bumpScale;
		std::int32_t  imageFormat;
		std::uint8_t  numMipLevels;
		std::int32_t  lowResImageFormat;
		std::uint8_t  lowResImageWidth;
		std::uint8_t  lowResImageHeight;
		std::uint16_t depth;
		std::uint8_t  m_unknown_41[ 15 ];
	};
#pragma pack( pop )

	static_assert( offsetof( VTFFileHeaderV7_2_t, reflectivity ) == 32, "VTFFileHeaderV7_2_t ABI changed" );
	static_assert( offsetof( VTFFileHeaderV7_2_t, imageFormat ) == 52, "VTFFileHeaderV7_2_t ABI changed" );
	static_assert( offsetof( VTFFileHeaderV7_2_t, lowResImageFormat ) == 57, "VTFFileHeaderV7_2_t ABI changed" );
	static_assert( offsetof( VTFFileHeaderV7_2_t, depth ) == 63, "VTFFileHeaderV7_2_t ABI changed" );
	static_assert( sizeof( VTFFileHeaderV7_2_t ) == 80, "VTFFileHeaderV7_2_t ABI changed" );

}
