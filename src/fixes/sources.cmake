# fixes/: performance fixes ported from p2boost (task 2.7).
# list every file explicitly; *_windows.cpp / *_linux.cpp are picked per OS.
list(APPEND P2SR_LIBRARY_SOURCES
  src/fixes/coop_spawn.cpp
  src/fixes/crosshair_scale.cpp
  src/fixes/entity_serials.cpp
  src/fixes/fixes.cpp
  src/fixes/flashlight_buckets.cpp
  src/fixes/frame_limiter.cpp
  src/fixes/frametime_uncap.cpp
  src/fixes/heavy_entities.cpp
  src/fixes/hide_coop_score.cpp
  src/fixes/hide_sar_chat.cpp
  src/fixes/hold_fov.cpp
  src/fixes/load_progress.cpp
  src/fixes/load_screen_delays.cpp
  src/fixes/load_trace.cpp
  src/fixes/load_uncap.cpp
  src/fixes/no_focus_sleep.cpp
  src/fixes/occlusion_skip.cpp
  src/fixes/partner_view.cpp
  src/fixes/splitscreen_fullscreen.cpp
  src/fixes/projected_frustum.cpp
  src/fixes/projected_shadow_cache.cpp
  src/fixes/queued_frames.cpp
  src/fixes/shadow_depth_reuse.cpp
  src/fixes/signature_patch.cpp
  src/fixes/steam_logon.cpp
  src/fixes/stock_cm_timer.cpp
  src/fixes/ugc_download_guard.cpp
  src/fixes/vgui_screen_shadow_skip.cpp
  src/fixes/viewmodel_restore.cpp
  src/fixes/viewmodel_shadow.cpp
  src/fixes/viewmodel_sway.cpp
  src/fixes/xinput_throttle.cpp
  src/fixes/signatures_windows.cpp
  src/fixes/signatures_linux.cpp
)
