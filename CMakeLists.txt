# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED YES)

set(HOMEKIT_PATH ${CMAKE_CURRENT_LIST_DIR}/homekit-sdk)

set(EXTRA_COMPONENT_DIRS
	components
	${HOMEKIT_PATH}/components/homekit
	${HOMEKIT_PATH}/examples/common
	${HOMEKIT_PATH}/examples/common/app_hap_setup_payload
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
add_compile_options("-Wno-format")
project(example_qspi_with_ram)
