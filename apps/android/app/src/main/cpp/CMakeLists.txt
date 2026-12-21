cmake_minimum_required(VERSION 3.20)
project(onlooker_jni LANGUAGES C CXX)

# The core, built from source with the app.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../core core)

# The core's C API for Kotlin (dev.onlooker.app.core.OnlookerCore).
add_library(onlooker_jni SHARED onlooker_jni.cpp)
set_target_properties(onlooker_jni PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(onlooker_jni PRIVATE onlooker log)
