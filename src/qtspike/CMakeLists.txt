cmake_minimum_required(VERSION 3.21)
project(qtspike LANGUAGES CXX)

# Standalone on purpose: the spike stays out of the imake build until the
# design it tests is settled.  Point CMAKE_PREFIX_PATH at a Qt 6 install.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(IVSRC ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The backend-neutral InterViews sources a static Glyph tree needs, compiled
# here instead of linking libIV, which carries the X11 Canvas.
set(INTERVIEWS_SRCS
    adjust align alloctbl background box deck observe geometry glyph hit label layout
    handler monoglyph place polyglyph resource scrbox superpose tile transformer
)
set(OS_SRCS listimpl math memory string)
set(DISPATCH_SRCS dispatcher iohandler)

set(SRCS main.cpp tree.cpp qtcanvas.cpp qtresources.cpp qtdispatcher.cpp dispatchtest.cpp
    qtevent.cpp glyphwidget.cpp eventtest.cpp reentertest.cpp)
foreach(f ${INTERVIEWS_SRCS})
    list(APPEND SRCS ${IVSRC}/InterViews/${f}.c)
endforeach()
foreach(f ${DISPATCH_SRCS})
    list(APPEND SRCS ${IVSRC}/Dispatch/${f}.c)
endforeach()
foreach(f ${OS_SRCS})
    list(APPEND SRCS ${IVSRC}/OS/${f}.c)
endforeach()

set_source_files_properties(${SRCS} PROPERTIES LANGUAGE CXX)

add_executable(qtspike ${SRCS})
target_include_directories(qtspike PRIVATE ${IVSRC}/include ${IVSRC}/include/ivstd)
target_compile_definitions(qtspike PRIVATE cplusplus_2_1)
target_compile_options(qtspike PRIVATE -Wno-deprecated-register -Wno-write-strings)
target_link_libraries(qtspike PRIVATE Qt6::Widgets)

# -DQTSPIKE_ASAN=ON builds the spike and the InterViews sources it compiles
# with AddressSanitizer; Qt itself stays uninstrumented.
option(QTSPIKE_ASAN "Build with AddressSanitizer" OFF)
if(QTSPIKE_ASAN)
    target_compile_options(qtspike PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
    target_link_options(qtspike PRIVATE -fsanitize=address)
endif()
