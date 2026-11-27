// P2SR Client module list for the vendored FreeType, read through
// FT_CONFIG_MODULES_H (set in third_party/CMakeLists.txt). It replaces the
// stock ftmodule.h and must match the modules third_party/CMakeLists.txt
// compiles: TrueType and OpenType (TrueType outlines), the auto-hinter and
// the anti-aliased renderer, which is all RmlUi's font engine uses.
FT_USE_MODULE( FT_Module_Class, autofit_module_class )
FT_USE_MODULE( FT_Driver_ClassRec, tt_driver_class )
FT_USE_MODULE( FT_Module_Class, psnames_module_class )
FT_USE_MODULE( FT_Module_Class, sfnt_module_class )
FT_USE_MODULE( FT_Renderer_Class, ft_smooth_renderer_class )
