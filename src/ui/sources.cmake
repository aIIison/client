# ui/: RmlUi integration, theme and screens (tasks 1.2, 1.5).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/ui/ui_image.cpp
  src/ui/ui_jpeg.cpp
  src/ui/ui_png.cpp
  src/ui/ui_images.cpp
  src/ui/avatar_cache.cpp
  src/ui/ui_fonts.cpp
  src/ui/render_d3d9.cpp
  src/ui/world_labels.cpp
  src/ui/ui.cpp
  src/ui/ui_backend.cpp
  src/ui/ui_list.cpp
  src/ui/dropdown.cpp
  src/ui/colour_picker.cpp
  src/ui/text_hit.cpp
  src/ui/mouse_events.cpp
  src/ui/graph_element.cpp
  src/ui/icon_button.cpp
  src/ui/keep_in_view.cpp
  src/ui/place_slot.cpp
  src/ui/label_tween.cpp
  src/ui/fit_table.cpp
  src/ui/row_window.cpp
  src/ui/scroll_spy.cpp
  src/ui/commit_field.cpp
  src/ui/find_field.cpp
  src/ui/pointer_cursor.cpp
  src/ui/test_pointer.cpp
  src/ui/frame_recorder.cpp
  src/ui/ui_sounds.cpp
)
