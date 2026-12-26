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
    action session style
)
set(OS_SRCS file host listimpl math memory string ustring)
set(DISPATCH_SRCS dispatcher iohandler)
set(IV2_6_SRCS interactor painter scene sensor shape tform2_6 world)

# the Qt backend: what libIV's IV-X11 directory supplies on X11
set(SRCS qtcanvas.cpp qtresources.cpp qtdispatcher.cpp qtevent.cpp qtwindow.cpp qtcursor.cpp
    qtpattern.cpp qtpainter.cpp qtinter.cpp qtevent2_6.cpp)
foreach(f ${INTERVIEWS_SRCS})
    list(APPEND SRCS ${IVSRC}/InterViews/${f}.c)
endforeach()
foreach(f ${IV2_6_SRCS})
    list(APPEND SRCS ${IVSRC}/IV-2_6/${f}.c)
endforeach()
foreach(f ${DISPATCH_SRCS})
    list(APPEND SRCS ${IVSRC}/Dispatch/${f}.c)
endforeach()
foreach(f ${OS_SRCS})
    list(APPEND SRCS ${IVSRC}/OS/${f}.c)
endforeach()

set_source_files_properties(${SRCS} PROPERTIES LANGUAGE CXX)

# the resource paths imake passes to session.c; the spike reads none of them
set_source_files_properties(${IVSRC}/InterViews/session.c PROPERTIES COMPILE_DEFINITIONS
    "ABSLIBALLDIR=\"/usr/local/lib/ivtools\";RELLIBALLDIR=\"../lib/ivtools\";X_LIBDIR=\"/usr/X11R6/lib\"")

add_library(ivqt STATIC ${SRCS})
target_include_directories(ivqt PUBLIC ${IVSRC}/include ${IVSRC}/include/ivstd)
target_compile_definitions(ivqt PUBLIC cplusplus_2_1)
target_compile_options(ivqt PUBLIC -Wno-deprecated-register -Wno-write-strings)
target_link_libraries(ivqt PUBLIC Qt6::Widgets)

# The test driver needs a command line, which an iOS app doesn't have.
if(NOT IOS)
    add_executable(qtspike main.cpp tree.cpp dispatchtest.cpp glyphwidget.cpp eventtest.cpp
        reentertest.cpp canvastest.cpp)
    target_link_libraries(qtspike PRIVATE ivqt)
endif()

# An InterViews program: a plain executable on the desktop, an app bundle
# on iOS, where qt_add_executable also pulls in the static platform plugin.
# A device build is signed by IVQT_TEAM, an Apple team ID; a free team
# needs a bundle ID prefix nobody else has registered.
set(IVQT_TEAM "" CACHE STRING "Apple development team ID for iOS device builds")
set(IVQT_BUNDLE_PREFIX "org.ivtools" CACHE STRING "Bundle identifier prefix for iOS apps")

function(iv_program name)
    if(IOS)
        qt_add_executable(${name} MACOSX_BUNDLE ${ARGN})
        set_target_properties(${name} PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER ${IVQT_BUNDLE_PREFIX}.${name}
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${IVQT_BUNDLE_PREFIX}.${name}
            MACOSX_BUNDLE_BUNDLE_NAME ${name}
            XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
        if(IVQT_TEAM)
            set_target_properties(${name} PROPERTIES
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM ${IVQT_TEAM}
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic)
        endif()
    else()
        add_executable(${name} ${ARGN})
    endif()
    target_link_libraries(${name} PRIVATE ivqt)
endfunction()

# dclock, its sources unmodified, on the 2.6 Interactor and Painter
set(DCLOCK_SRCS clocktime data dclock dface digit segment)
set(DCLOCK_FILES)
foreach(f ${DCLOCK_SRCS})
    list(APPEND DCLOCK_FILES ${IVSRC}/dclock/${f}.c)
endforeach()
set_source_files_properties(${DCLOCK_FILES} PROPERTIES LANGUAGE CXX)
iv_program(dclock ${DCLOCK_FILES})
# what imake's Use_2_6() adds
target_include_directories(dclock PRIVATE ${IVSRC}/include/IV-2_6)
target_compile_definitions(dclock PRIVATE iv2_6_compatible)

# x11/xtree.cpp, unmodified: Session, ApplicationWindow and run_window on Qt
iv_program(ivtree x11/xtree.cpp tree.cpp)

# -DQTSPIKE_ASAN=ON builds the spike and the InterViews sources it compiles
# with AddressSanitizer; Qt itself stays uninstrumented.
option(QTSPIKE_ASAN "Build with AddressSanitizer" OFF)
if(QTSPIKE_ASAN)
    target_compile_options(ivqt PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
    target_link_options(ivqt PUBLIC -fsanitize=address)
endif()
