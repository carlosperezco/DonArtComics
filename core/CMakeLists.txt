# artcore: núcleo sin interfaz. Se compila solo o dentro de otra aplicación
# (add_subdirectory), para que la de animación pueda reutilizarlo.
cmake_minimum_required(VERSION 3.16)
project(artcore VERSION 0.1.0 LANGUAGES CXX)
# C++17 exacto: GCC 16 usa C++20 si no se indica nada.
if(NOT DEFINED CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
find_package(Freetype REQUIRED)
find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
add_library(artcore STATIC src/bitmap.cpp src/body.cpp src/building.cpp src/construction.cpp src/creature.cpp src/detmath.cpp src/field.cpp src/font.cpp src/io.cpp src/json.cpp src/math.cpp
  src/mesh.cpp src/i18n.cpp src/interior.cpp src/parallel.cpp src/brush.cpp src/plan.cpp src/seat.cpp src/nature.cpp src/sculpt.cpp src/pdf.cpp src/project.cpp src/render.cpp src/surface.cpp src/rig.cpp src/scene.cpp src/terrain.cpp src/vectorize.cpp)
target_include_directories(artcore PUBLIC include)
target_compile_features(artcore PUBLIC cxx_std_17)
# Sin contracción FMA: su uso depende del procesador y cambiaría el resultado.
target_compile_options(artcore PUBLIC -ffp-contract=off PRIVATE -Wall -Wextra -Wshadow)
target_link_libraries(artcore PUBLIC ZLIB::ZLIB Freetype::Freetype PNG::PNG JPEG::JPEG Threads::Threads)
option(ARTCORE_TESTS "Compilar las pruebas del núcleo" ON)
if(ARTCORE_TESTS)
  enable_testing()
  add_executable(artcore_tests tests/tests.cpp)
  target_link_libraries(artcore_tests PRIVATE artcore)
  target_compile_definitions(artcore_tests PRIVATE ART_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
  add_test(NAME artcore COMMAND artcore_tests)
endif()
