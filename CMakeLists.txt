# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Add this line to disable the specific warning
add_compile_options(-Wno-missing-field-initializers)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)

# OpenAgent fork version namespace — independent from upstream xiaozhi.
# Must match the catalog release version exactly: the device reports this
# string verbatim and server-side integer comparison treats any mismatch
# (including missing/extra components) as a version difference, which would
# loop OTA offers. Bump per docs/ota.md + OTA-DECISION.md.
set(PROJECT_VER "0.2.2.1")
project(xiaozhi)
