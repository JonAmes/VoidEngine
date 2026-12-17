# Tier-3 XR fixture (PLAN test tiers): the stand-in runtime behind the
# engine's own XR interface, so XR logic tests never need a headset, the
# loader, or a runtime. It implements the ENGINE interface, never OpenXR —
# which is why this target links no XR library at all.
add_library(ve_xr_mock STATIC src/xr_mock_session.cpp)
target_include_directories(ve_xr_mock PUBLIC include)
# ve_platform carries the xr_session vocabulary + volk (its PUBLIC chain);
# nothing here may reach a loader — that is boundary 2 made structural.
target_link_libraries(ve_xr_mock PUBLIC ve_platform)
