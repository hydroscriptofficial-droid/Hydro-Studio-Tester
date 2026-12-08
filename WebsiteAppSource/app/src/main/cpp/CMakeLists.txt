cmake_minimum_required(VERSION 3.22.1)
project(hydro_runtime LANGUAGES CXX)

add_library(hydro_runtime SHARED hydro_jni.cpp)

target_compile_features(hydro_runtime PRIVATE cxx_std_20)
target_compile_options(hydro_runtime PRIVATE -O2 -DNDEBUG -fexceptions -frtti)
