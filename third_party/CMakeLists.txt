# Vendored third-party libraries, built from the pinned sources in this
# folder (versions, sources and licenses are in THIRD_PARTY_NOTICES.md).
# Nothing here downloads anything. Each library builds as a static library
# with the runtime settings the root CMakeLists.txt sets (static CRT on MSVC,
# position-independent code, -m32 from the linux-x86 preset).

# vendored code isn't ours to fix, so its warnings are off and its headers
# are SYSTEM includes: first-party targets keep /WX and -Werror without
# tripping on them.
function(p2sr_configure_third_party target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W0 /utf-8 /guard:cf)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -w)
    set_target_properties(${target} PROPERTIES
      C_VISIBILITY_PRESET hidden
      CXX_VISIBILITY_PRESET hidden
      VISIBILITY_INLINES_HIDDEN ON
    )
    # the core is preloaded into the game, so none of these symbols may end
    # up in its dynamic symbol table, where they would interpose the game's
    # own copies (FreeType marks its API visibility("default") regardless).
    target_link_options(${target} INTERFACE "-Wl,--exclude-libs,lib${target}.a")
  endif()
endfunction()

# FreeType: TrueType and OpenType fonts with TrueType outlines, the
# auto-hinter and the anti-aliased renderer, which is all RmlUi's default
# font engine needs. p2sr_config/ holds the module list and the options that
# go with it.
add_library(freetype STATIC
  freetype/src/autofit/autofit.c
  freetype/src/base/ftbase.c
  freetype/src/base/ftbbox.c
  freetype/src/base/ftbitmap.c
  freetype/src/base/ftdebug.c
  freetype/src/base/ftinit.c
  freetype/src/base/ftmm.c
  freetype/src/base/ftsystem.c
  freetype/src/psnames/psnames.c
  freetype/src/sfnt/sfnt.c
  freetype/src/smooth/smooth.c
  freetype/src/truetype/truetype.c
)
p2sr_configure_third_party(freetype)
target_include_directories(freetype SYSTEM PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/freetype/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/freetype/p2sr_config"
)
target_compile_definitions(freetype
  PRIVATE FT2_BUILD_LIBRARY "FT_CONFIG_MODULES_H=<p2sr_ftmodule.h>"
  PUBLIC "FT_CONFIG_OPTIONS_H=<p2sr_ftoption.h>"
)

# SQLite amalgamation, with the options sqlite.org recommends for a library
# that is only ever used through our own store.
add_library(sqlite3 STATIC sqlite/sqlite3.c)
p2sr_configure_third_party(sqlite3)
target_include_directories(sqlite3 SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/sqlite")
target_compile_definitions(sqlite3
  PRIVATE
    SQLITE_DQS=0
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_OMIT_SHARED_CACHE
  PUBLIC
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
)
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(sqlite3 PUBLIC Threads::Threads m)
endif()

# stb_image, PNG only (the client's UI decodes TGA and JPEG itself):
# stb/stb_image.c holds the implementation and its options.
add_library(stb_image STATIC stb/stb_image.c)
p2sr_configure_third_party(stb_image)
target_include_directories(stb_image SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/stb")
target_compile_definitions(stb_image PUBLIC STBI_ONLY_PNG STBI_NO_STDIO STBI_NO_HDR STBI_NO_LINEAR STBI_MAX_DIMENSIONS=8192)

# Monocypher, for the demo signature (#980): the core and its optional
# RFC 8032 Ed25519 (SHA-512), which openssl's ed25519 keys match.
add_library(monocypher STATIC
  monocypher/monocypher.c
  monocypher/optional/monocypher-ed25519.c
)
p2sr_configure_third_party(monocypher)
target_include_directories(monocypher SYSTEM PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/monocypher"
  "${CMAKE_CURRENT_SOURCE_DIR}/monocypher/optional"
)

# RmlUi Core with its default (FreeType) font engine. Lua, SVG, Lottie and
# the samples aren't vendored.
add_library(rmlui STATIC
  rmlui/Source/Core/BaseXMLParser.cpp
  rmlui/Source/Core/Box.cpp
  rmlui/Source/Core/BoxShadowCache.cpp
  rmlui/Source/Core/CallbackTexture.cpp
  rmlui/Source/Core/Clock.cpp
  rmlui/Source/Core/CompiledFilterShader.cpp
  rmlui/Source/Core/ComputeProperty.cpp
  rmlui/Source/Core/ComputedValues.cpp
  rmlui/Source/Core/Context.cpp
  rmlui/Source/Core/ContextInstancer.cpp
  rmlui/Source/Core/ContextInstancerDefault.cpp
  rmlui/Source/Core/ConvolutionFilter.cpp
  rmlui/Source/Core/Core.cpp
  rmlui/Source/Core/DataController.cpp
  rmlui/Source/Core/DataControllerDefault.cpp
  rmlui/Source/Core/DataExpression.cpp
  rmlui/Source/Core/DataModel.cpp
  rmlui/Source/Core/DataModelHandle.cpp
  rmlui/Source/Core/DataTypeRegister.cpp
  rmlui/Source/Core/DataVariable.cpp
  rmlui/Source/Core/DataView.cpp
  rmlui/Source/Core/DataViewDefault.cpp
  rmlui/Source/Core/Decorator.cpp
  rmlui/Source/Core/DecoratorGradient.cpp
  rmlui/Source/Core/DecoratorNinePatch.cpp
  rmlui/Source/Core/DecoratorShader.cpp
  rmlui/Source/Core/DecoratorText.cpp
  rmlui/Source/Core/DecoratorTiled.cpp
  rmlui/Source/Core/DecoratorTiledBox.cpp
  rmlui/Source/Core/DecoratorTiledHorizontal.cpp
  rmlui/Source/Core/DecoratorTiledImage.cpp
  rmlui/Source/Core/DecoratorTiledVertical.cpp
  rmlui/Source/Core/DecoratorUtilities.cpp
  rmlui/Source/Core/DocumentHeader.cpp
  rmlui/Source/Core/EffectSpecification.cpp
  rmlui/Source/Core/Element.cpp
  rmlui/Source/Core/ElementAnimation.cpp
  rmlui/Source/Core/ElementBackgroundBorder.cpp
  rmlui/Source/Core/ElementDefinition.cpp
  rmlui/Source/Core/ElementDocument.cpp
  rmlui/Source/Core/ElementEffects.cpp
  rmlui/Source/Core/ElementHandle.cpp
  rmlui/Source/Core/ElementInstancer.cpp
  rmlui/Source/Core/ElementMeta.cpp
  rmlui/Source/Core/ElementScroll.cpp
  rmlui/Source/Core/ElementStyle.cpp
  rmlui/Source/Core/ElementText.cpp
  rmlui/Source/Core/ElementUtilities.cpp
  rmlui/Source/Core/Elements/ElementForm.cpp
  rmlui/Source/Core/Elements/ElementFormControl.cpp
  rmlui/Source/Core/Elements/ElementFormControlInput.cpp
  rmlui/Source/Core/Elements/ElementFormControlSelect.cpp
  rmlui/Source/Core/Elements/ElementFormControlTextArea.cpp
  rmlui/Source/Core/Elements/ElementImage.cpp
  rmlui/Source/Core/Elements/ElementLabel.cpp
  rmlui/Source/Core/Elements/ElementProgress.cpp
  rmlui/Source/Core/Elements/ElementTabSet.cpp
  rmlui/Source/Core/Elements/ElementTextSelection.cpp
  rmlui/Source/Core/Elements/InputType.cpp
  rmlui/Source/Core/Elements/InputTypeButton.cpp
  rmlui/Source/Core/Elements/InputTypeCheckbox.cpp
  rmlui/Source/Core/Elements/InputTypeRadio.cpp
  rmlui/Source/Core/Elements/InputTypeRange.cpp
  rmlui/Source/Core/Elements/InputTypeSubmit.cpp
  rmlui/Source/Core/Elements/InputTypeText.cpp
  rmlui/Source/Core/Elements/WidgetDropDown.cpp
  rmlui/Source/Core/Elements/WidgetSlider.cpp
  rmlui/Source/Core/Elements/WidgetTextInput.cpp
  rmlui/Source/Core/Elements/WidgetTextInputMultiLine.cpp
  rmlui/Source/Core/Elements/WidgetTextInputSingleLine.cpp
  rmlui/Source/Core/Elements/WidgetTextInputSingleLinePassword.cpp
  rmlui/Source/Core/Elements/XMLNodeHandlerSelect.cpp
  rmlui/Source/Core/Elements/XMLNodeHandlerTabSet.cpp
  rmlui/Source/Core/Elements/XMLNodeHandlerTextArea.cpp
  rmlui/Source/Core/Event.cpp
  rmlui/Source/Core/EventDispatcher.cpp
  rmlui/Source/Core/EventInstancer.cpp
  rmlui/Source/Core/EventInstancerDefault.cpp
  rmlui/Source/Core/EventListenerInstancer.cpp
  rmlui/Source/Core/EventSpecification.cpp
  rmlui/Source/Core/Factory.cpp
  rmlui/Source/Core/FileInterface.cpp
  rmlui/Source/Core/FileInterfaceDefault.cpp
  rmlui/Source/Core/Filter.cpp
  rmlui/Source/Core/FilterBasic.cpp
  rmlui/Source/Core/FilterBlur.cpp
  rmlui/Source/Core/FilterDropShadow.cpp
  rmlui/Source/Core/FontEffect.cpp
  rmlui/Source/Core/FontEffectBlur.cpp
  rmlui/Source/Core/FontEffectGlow.cpp
  rmlui/Source/Core/FontEffectInstancer.cpp
  rmlui/Source/Core/FontEffectOutline.cpp
  rmlui/Source/Core/FontEffectShadow.cpp
  rmlui/Source/Core/FontEngineDefault/FontEngineInterfaceDefault.cpp
  rmlui/Source/Core/FontEngineDefault/FontFace.cpp
  rmlui/Source/Core/FontEngineDefault/FontFaceHandleDefault.cpp
  rmlui/Source/Core/FontEngineDefault/FontFaceLayer.cpp
  rmlui/Source/Core/FontEngineDefault/FontFamily.cpp
  rmlui/Source/Core/FontEngineDefault/FontProvider.cpp
  rmlui/Source/Core/FontEngineDefault/FreeTypeInterface.cpp
  rmlui/Source/Core/FontEngineInterface.cpp
  rmlui/Source/Core/Geometry.cpp
  rmlui/Source/Core/GeometryBackgroundBorder.cpp
  rmlui/Source/Core/GeometryBoxShadow.cpp
  rmlui/Source/Core/Layout/BlockContainer.cpp
  rmlui/Source/Core/Layout/BlockFormattingContext.cpp
  rmlui/Source/Core/Layout/ContainerBox.cpp
  rmlui/Source/Core/Layout/FlexFormattingContext.cpp
  rmlui/Source/Core/Layout/FloatedBoxSpace.cpp
  rmlui/Source/Core/Layout/FormattingContext.cpp
  rmlui/Source/Core/Layout/InlineBox.cpp
  rmlui/Source/Core/Layout/InlineContainer.cpp
  rmlui/Source/Core/Layout/InlineLevelBox.cpp
  rmlui/Source/Core/Layout/LayoutBox.cpp
  rmlui/Source/Core/Layout/LayoutDetails.cpp
  rmlui/Source/Core/Layout/LayoutEngine.cpp
  rmlui/Source/Core/Layout/LayoutPools.cpp
  rmlui/Source/Core/Layout/LineBox.cpp
  rmlui/Source/Core/Layout/ReplacedFormattingContext.cpp
  rmlui/Source/Core/Layout/TableFormattingContext.cpp
  rmlui/Source/Core/Layout/TableFormattingDetails.cpp
  rmlui/Source/Core/Log.cpp
  rmlui/Source/Core/LogDefault.cpp
  rmlui/Source/Core/Math.cpp
  rmlui/Source/Core/Memory.cpp
  rmlui/Source/Core/MeshUtilities.cpp
  rmlui/Source/Core/ObserverPtr.cpp
  rmlui/Source/Core/Plugin.cpp
  rmlui/Source/Core/PluginRegistry.cpp
  rmlui/Source/Core/Profiling.cpp
  rmlui/Source/Core/PropertiesIteratorView.cpp
  rmlui/Source/Core/Property.cpp
  rmlui/Source/Core/PropertyDefinition.cpp
  rmlui/Source/Core/PropertyDictionary.cpp
  rmlui/Source/Core/PropertyParserAnimation.cpp
  rmlui/Source/Core/PropertyParserBoxShadow.cpp
  rmlui/Source/Core/PropertyParserColorStopList.cpp
  rmlui/Source/Core/PropertyParserColour.cpp
  rmlui/Source/Core/PropertyParserDecorator.cpp
  rmlui/Source/Core/PropertyParserFilter.cpp
  rmlui/Source/Core/PropertyParserFontEffect.cpp
  rmlui/Source/Core/PropertyParserKeyword.cpp
  rmlui/Source/Core/PropertyParserNumber.cpp
  rmlui/Source/Core/PropertyParserRatio.cpp
  rmlui/Source/Core/PropertyParserString.cpp
  rmlui/Source/Core/PropertyParserTransform.cpp
  rmlui/Source/Core/PropertySpecification.cpp
  rmlui/Source/Core/RenderInterface.cpp
  rmlui/Source/Core/RenderInterfaceCompatibility.cpp
  rmlui/Source/Core/RenderManager.cpp
  rmlui/Source/Core/RenderManagerAccess.cpp
  rmlui/Source/Core/ScriptInterface.cpp
  rmlui/Source/Core/ScrollController.cpp
  rmlui/Source/Core/Spritesheet.cpp
  rmlui/Source/Core/Stream.cpp
  rmlui/Source/Core/StreamFile.cpp
  rmlui/Source/Core/StreamMemory.cpp
  rmlui/Source/Core/StringUtilities.cpp
  rmlui/Source/Core/StyleSheet.cpp
  rmlui/Source/Core/StyleSheetContainer.cpp
  rmlui/Source/Core/StyleSheetFactory.cpp
  rmlui/Source/Core/StyleSheetNode.cpp
  rmlui/Source/Core/StyleSheetParser.cpp
  rmlui/Source/Core/StyleSheetSelector.cpp
  rmlui/Source/Core/StyleSheetSpecification.cpp
  rmlui/Source/Core/SystemInterface.cpp
  rmlui/Source/Core/Template.cpp
  rmlui/Source/Core/TemplateCache.cpp
  rmlui/Source/Core/Texture.cpp
  rmlui/Source/Core/TextureDatabase.cpp
  rmlui/Source/Core/TextureLayout.cpp
  rmlui/Source/Core/TextureLayoutRectangle.cpp
  rmlui/Source/Core/TextureLayoutRow.cpp
  rmlui/Source/Core/TextureLayoutTexture.cpp
  rmlui/Source/Core/Traits.cpp
  rmlui/Source/Core/Transform.cpp
  rmlui/Source/Core/TransformPrimitive.cpp
  rmlui/Source/Core/TransformState.cpp
  rmlui/Source/Core/TransformUtilities.cpp
  rmlui/Source/Core/Tween.cpp
  rmlui/Source/Core/TypeConverter.cpp
  rmlui/Source/Core/URL.cpp
  rmlui/Source/Core/Variant.cpp
  rmlui/Source/Core/WidgetScroll.cpp
  rmlui/Source/Core/XMLNodeHandler.cpp
  rmlui/Source/Core/XMLNodeHandlerBody.cpp
  rmlui/Source/Core/XMLNodeHandlerDefault.cpp
  rmlui/Source/Core/XMLNodeHandlerHead.cpp
  rmlui/Source/Core/XMLNodeHandlerTemplate.cpp
  rmlui/Source/Core/XMLParseTools.cpp
  rmlui/Source/Core/XMLParser.cpp
)
p2sr_configure_third_party(rmlui)
# RmlUi is most of the vendored code, ~190 small files that each parse the same
# large headers again, so it compiles in unity batches of 16 files (#1156); its
# sources are unchanged. The files below define a file-scope name another file
# also defines (instance, IsTextElement, ...) and compile on their own; with
# them out, all of RmlUi compiles as a single batch, so any batching does.
set_target_properties(rmlui PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)
set_source_files_properties(
  rmlui/Source/Core/StyleSheetFactory.cpp
  rmlui/Source/Core/StyleSheetParser.cpp
  rmlui/Source/Core/StyleSheetSelector.cpp
  rmlui/Source/Core/StyleSheetSpecification.cpp
  rmlui/Source/Core/TemplateCache.cpp
  rmlui/Source/Core/WidgetScroll.cpp
  PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON
)
target_include_directories(rmlui SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/rmlui/Include")
target_compile_definitions(rmlui
  PRIVATE RMLUI_FONT_ENGINE_FREETYPE RMLUI_VERSION="6.3"
    # a batch with a file that includes <windows.h> must keep std::min, std::max
    # and RmlUi's own names (URL::SetPort) free of its macros.
    NOMINMAX WIN32_LEAN_AND_MEAN
  PUBLIC RMLUI_STATIC_LIB
)
target_link_libraries(rmlui PRIVATE freetype)

# the RmlUi debugger overlay, for ui_sandbox and development builds.
add_library(rmlui_debugger STATIC
  rmlui/Source/Debugger/Debugger.cpp
  rmlui/Source/Debugger/DebuggerPlugin.cpp
  rmlui/Source/Debugger/DebuggerSystemInterface.cpp
  rmlui/Source/Debugger/ElementContextHook.cpp
  rmlui/Source/Debugger/ElementDataModels.cpp
  rmlui/Source/Debugger/ElementDebugDocument.cpp
  rmlui/Source/Debugger/ElementInfo.cpp
  rmlui/Source/Debugger/ElementLog.cpp
  rmlui/Source/Debugger/Geometry.cpp
)
p2sr_configure_third_party(rmlui_debugger)
target_link_libraries(rmlui_debugger PUBLIC rmlui)

# DXVK-native's D3D9 headers stand in for the Windows SDK's <d3d9.h> on
# Linux, so D3D9-facing code compiles unchanged on both OSes. On Windows the
# target is empty and the SDK header is used.
add_library(dxvk_native_headers INTERFACE)
if(NOT WIN32)
  target_include_directories(dxvk_native_headers SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/dxvk_native_headers/directx"
    "${CMAKE_CURRENT_SOURCE_DIR}/dxvk_native_headers/windows"
  )
endif()

# builds a small program with the first-party flags (/W4 /WX, -Wall -Wextra
# -Werror) that includes every vendored header and links every library, so
# CI proves on both OSes that the headers stay quiet and the libraries link.
# Given a .ttf path it also loads the font through FreeType and RmlUi.
set(P2SR_THIRD_PARTY_CHECK_D3D9 "")
if(NOT WIN32)
  set(P2SR_THIRD_PARTY_CHECK_D3D9 "#include <d3d9.h>\nstatic_assert( sizeof( D3DPRESENT_PARAMETERS ) > 0 && sizeof( IDirect3DDevice9* ) == 4, \"d3d9.h\" );")
endif()
set(P2SR_THIRD_PARTY_CHECK_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/third_party_check.cpp")
file(CONFIGURE OUTPUT "${P2SR_THIRD_PARTY_CHECK_SOURCE}" @ONLY CONTENT [=[
#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <sqlite3.h>
@P2SR_THIRD_PARTY_CHECK_D3D9@

int main( int argc, char** argv ) {
  sqlite3* db = nullptr;
  if ( sqlite3_open( ":memory:", &db ) != SQLITE_OK )
    return 1;
  const bool sql_ok = sqlite3_exec( db, "create table t ( x ); insert into t values ( 1 );", nullptr, nullptr, nullptr ) == SQLITE_OK;
  sqlite3_close( db );
  if ( !sql_ok )
    return 2;

  FT_Library library = nullptr;
  if ( FT_Init_FreeType( &library ) != 0 )
    return 3;
  if ( argc > 1 ) {
    FT_Face face = nullptr;
    if ( FT_New_Face( library, argv[ 1 ], 0, &face ) != 0 )
      return 4;
    const bool glyph_ok = FT_Set_Pixel_Sizes( face, 0, 16 ) == 0 && FT_Load_Char( face, 'A', FT_LOAD_RENDER ) == 0 &&
                          face->glyph->bitmap.width > 0;
    FT_Done_Face( face );
    if ( !glyph_ok )
      return 5;
  }
  FT_Done_FreeType( library );

  if ( !Rml::Initialise( ) )
    return 6;
  const bool font_ok = argc < 2 || Rml::LoadFontFace( argv[ 1 ] );
  Rml::Shutdown( );
  return font_ok ? 0 : 7;
}
]=])
add_executable(third_party_check "${P2SR_THIRD_PARTY_CHECK_SOURCE}")
p2sr_configure_target(third_party_check)
target_link_libraries(third_party_check PRIVATE rmlui_debugger rmlui freetype sqlite3 dxvk_native_headers)

# srconfigs' viewsnap routes (Unlicense), data only: copied unchanged next to
# the core with its licence, where the viewsnaps feature reads them.
add_custom_target(srconfigs_data ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/srconfigs" "$<TARGET_FILE_DIR:p2sr_core>/srconfigs"
  VERBATIM
)
add_dependencies(srconfigs_data p2sr_core)
