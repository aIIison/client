# ui/: RmlUi integration, theme and screens (tasks 1.2, 1.5).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/ui/render/ui_image.cpp
  src/ui/render/ui_jpeg.cpp
  src/ui/render/ui_png.cpp
  src/ui/render/ui_images.cpp
  src/ui/render/avatar_cache.cpp
  src/ui/render/ui_fonts.cpp
  src/ui/render/render_d3d9.cpp
  src/ui/render/world_labels.cpp
  src/ui/ui.cpp
  src/ui/ui_backend.cpp
  src/ui/elements/ui_list.cpp
  src/ui/elements/dropdown.cpp
  src/ui/elements/colour_picker.cpp
  src/ui/elements/text_hit.cpp
  src/ui/mouse_events.cpp
  src/ui/elements/graph_element.cpp
  src/ui/elements/icon_button.cpp
  src/ui/elements/keep_in_view.cpp
  src/ui/elements/place_slot.cpp
  src/ui/elements/label_tween.cpp
  src/ui/elements/fit_table.cpp
  src/ui/elements/row_window.cpp
  src/ui/elements/scroll_spy.cpp
  src/ui/elements/commit_field.cpp
  src/ui/elements/find_field.cpp
  src/ui/pointer_cursor.cpp
  src/ui/test_pointer.cpp
  src/ui/render/frame_recorder.cpp
  src/ui/ui_sounds.cpp
)
