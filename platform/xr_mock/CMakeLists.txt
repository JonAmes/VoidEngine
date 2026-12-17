# Tier-3 XR fixture (PLAN test tiers): the stand-in runtime behind the
# engine's own XR interface, so XR logic tests never need a headset, the
# loader, or a runtime. It implements the ENGINE interface, never OpenXR —
# which is why this target links no XR library at all.
#
# INTERFACE placeholder until 10.2 lands the engine XR interface header; the
# target name is wired into the build graph now (checklist 10.1) so the
# boundary-2 layout is enforceable from the start. Becomes a STATIC mock with
# scripted sessions in 10.2+.
add_library(ve_xr_mock INTERFACE)
