# Pruebas del algoritmo en el ordenador:
#   cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests -V
cmake_minimum_required(VERSION 3.16)
project(csi_presence_tests C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror)
add_subdirectory(../components/csi_presence csi_presence)
add_executable(test_csi_presence test_csi_presence.c)
target_link_libraries(test_csi_presence PRIVATE csi_presence)
enable_testing()
add_test(NAME csi_presence COMMAND test_csi_presence)

add_subdirectory(../components/improv_serial improv_serial)
add_executable(test_improv test_improv.c)
target_link_libraries(test_improv PRIVATE improv_serial)
add_test(NAME improv COMMAND test_improv)
