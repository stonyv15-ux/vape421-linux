cmake_minimum_required(VERSION 3.21)
project(Vape421Native VERSION 1.0 LANGUAGES C)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "This repository builds the Linux port; use a Linux build host")
endif()
enable_language(ASM)
find_package(Threads REQUIRED)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Only 64-bit Minecraft/JVM targets are supported")
endif()

set(VAPE421_JAVA_HOME "$ENV{JAVA_HOME}" CACHE PATH "JDK containing JNI/JVMTI headers")
if(VAPE421_JAVA_HOME)
    set(ENV{JAVA_HOME} "${VAPE421_JAVA_HOME}")
endif()
find_package(Java 8 REQUIRED COMPONENTS Development)
if(NOT VAPE421_JAVA_HOME)
    get_filename_component(java_real "${Java_JAVAC_EXECUTABLE}" REALPATH)
    get_filename_component(java_bin "${java_real}" DIRECTORY)
    get_filename_component(VAPE421_JAVA_HOME "${java_bin}" DIRECTORY)
endif()
find_path(VAPE421_JNI_INCLUDE jni.h HINTS "${VAPE421_JAVA_HOME}/include" REQUIRED)
find_path(VAPE421_JNI_MD_INCLUDE jni_md.h HINTS "${VAPE421_JAVA_HOME}/include/linux" REQUIRED)
find_path(VAPE421_JVMTI_INCLUDE jvmti.h HINTS "${VAPE421_JAVA_HOME}/include" REQUIRED)

set(VAPE421_PRODUCT_JAR "" CACHE FILEPATH "Recovered product JAR embedded into libVape421Native.so")
if(NOT VAPE421_PRODUCT_JAR OR NOT EXISTS "${VAPE421_PRODUCT_JAR}")
    message(FATAL_ERROR "VAPE421_PRODUCT_JAR must name an existing recovered product JAR")
endif()
get_filename_component(VAPE421_PRODUCT_JAR "${VAPE421_PRODUCT_JAR}" ABSOLUTE)
configure_file(payload.S.in generated/payload.S @ONLY)
set(payload_source "${CMAKE_CURRENT_BINARY_DIR}/generated/payload.S")
set_property(SOURCE "${payload_source}" APPEND PROPERTY OBJECT_DEPENDS "${VAPE421_PRODUCT_JAR}")
add_library(Vape421Native SHARED linux_agent.c linux_loader_bootstrap.c
        payload_loader.c native_bridge.c "${payload_source}")
target_include_directories(Vape421Native PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
        "${VAPE421_JNI_INCLUDE}" "${VAPE421_JNI_MD_INCLUDE}" "${VAPE421_JVMTI_INCLUDE}")
target_compile_options(Vape421Native PRIVATE -Wall -Wextra -Werror=implicit-function-declaration)
target_link_libraries(Vape421Native PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
set_target_properties(Vape421Native PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist")

set(injector_classes "${CMAKE_CURRENT_BINARY_DIR}/injector-classes")
set(injector_jar "${CMAKE_CURRENT_BINARY_DIR}/dist/Vape421Injector.jar")
if(Java_VERSION_STRING VERSION_LESS 9)
    set(java_release_flags -source 8 -target 8)
else()
    set(java_release_flags --release 8)
endif()
add_custom_command(OUTPUT "${injector_jar}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${injector_classes}" "${CMAKE_CURRENT_BINARY_DIR}/dist"
        COMMAND "${Java_JAVAC_EXECUTABLE}" ${java_release_flags} -d "${injector_classes}"
                "${CMAKE_CURRENT_SOURCE_DIR}/java/gg/vape/launcher/LinuxInjector.java"
        COMMAND "${Java_JAR_EXECUTABLE}" cf "${injector_jar}" -C "${injector_classes}" .
        DEPENDS java/gg/vape/launcher/LinuxInjector.java VERBATIM)
add_custom_target(Vape421Injector ALL DEPENDS "${injector_jar}")
configure_file(Vape421Injector.sh "${CMAKE_CURRENT_BINARY_DIR}/dist/Vape421Injector" COPYONLY)
file(CHMOD "${CMAKE_CURRENT_BINARY_DIR}/dist/Vape421Injector"
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME Vape421LinuxAgentSmoke
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_agent_smoke.py"
                "${Java_JAVA_EXECUTABLE}" "${Java_JAVAC_EXECUTABLE}" "${VAPE421_PRODUCT_JAR}"
                "$<TARGET_FILE:Vape421Native>" "${injector_jar}")
    set_tests_properties(Vape421LinuxAgentSmoke PROPERTIES TIMEOUT 90)
endif()
