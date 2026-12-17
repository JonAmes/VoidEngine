# AGENTS.md boundary 2: this directory is the ONLY place in the engine that
# includes <openxr/*> or calls the loader. openxr_loader is linked PRIVATE
# (the ve_glfw trick): even the include path stops here, so an accidental
# openxr.h upstream is a compile error, not a review convention.
add_library(ve_xr STATIC src/xr_probe.cpp)
target_include_directories(ve_xr PUBLIC include)
target_compile_features(ve_xr PUBLIC cxx_std_23)
target_link_libraries(ve_xr PRIVATE openxr_loader)
