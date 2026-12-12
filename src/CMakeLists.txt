set(CANVAS_SOURCES
    Canvas.cpp
    Canvas.h
    Library.cpp
    Library.h
)

if(WIN32)
    set(CANVAS_PLATFORM Windows)
    set(CANVAS_PLATFORM_EXTENSION .cpp)
    set(CANVAS_PLATFORM_LIBRARIES user32 gdi32 ole32 comctl32 msimg32 windowscodecs)
elseif(APPLE)
    set(CANVAS_PLATFORM Mac)
    set(CANVAS_PLATFORM_EXTENSION .mm)
    find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
    set(CANVAS_PLATFORM_LIBRARIES ${COCOA_FRAMEWORK})
elseif(UNIX)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTKMM IMPORTED_TARGET gtkmm-3.0)
    if(NOT TARGET PkgConfig::GTKMM)
        message(FATAL_ERROR
            "gtkmm 3 is required to build the canvas library on ${CMAKE_SYSTEM_NAME}. "
            "Install libgtkmm-3.0-dev (Debian/Ubuntu) or gtkmm3-devel (Fedora).")
    endif()
    set(CANVAS_PLATFORM Linux)
    set(CANVAS_PLATFORM_EXTENSION .cpp)
    set(CANVAS_PLATFORM_LIBRARIES PkgConfig::GTKMM)
endif()
# The platform defines the canvas's surface, and its Natives.h has what the canvas keeps of it
list(APPEND CANVAS_SOURCES ${CANVAS_PLATFORM}/Surface${CANVAS_PLATFORM_EXTENSION} ${CANVAS_PLATFORM}/Natives.h)

luwow_add_library(Luwow.Canvas
    NAME canvas
    MODES SERIAL
    SOURCES ${CANVAS_SOURCES}
)
# The gui library's topics, which it finds the windows by
target_include_directories(Luwow.Canvas PRIVATE
    ${CANVAS_ROOT}/src
    ${CANVAS_ROOT}/src/${CANVAS_PLATFORM}
    ${GUI_ROOT}/src
)
# PUBLIC so executables linking this static library also link the platform's libraries
target_link_libraries(Luwow.Canvas PUBLIC ${CANVAS_PLATFORM_LIBRARIES})

if(APPLE)
    set_target_properties(Luwow.Canvas PROPERTIES OBJCXX_STANDARD 20)
    target_compile_options(Luwow.Canvas PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
endif()

# Its pointer's events are signals
target_link_libraries(Luwow.Canvas PRIVATE Luwow.SignalCore)
