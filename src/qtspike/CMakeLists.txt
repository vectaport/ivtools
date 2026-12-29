cmake_minimum_required(VERSION 3.21)
project(qtspike LANGUAGES C CXX)

# Standalone on purpose: the spike stays out of the imake build until the
# design it tests is settled.  Point CMAKE_PREFIX_PATH at a Qt 6 install.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets OPTIONAL_COMPONENTS Test)

set(IVSRC ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The backend-neutral InterViews sources, compiled here instead of linking
# libIV, which carries the X11 backend.  psfont.c is left out: it needs
# fontconfig, and qtresources.cpp has a PSFont31 on Qt's fonts.
set(INTERVIEWS_SRCS
    action adjust aggr align alloctbl arrcomp background bevel border box browser button
    character composition compositor debug deck dialogs fbrowser fchooser field geometry
    glyph group handler hit image input kit label layout lrmarker menu mf_dialogs mf_kit
    mono_kit monoglyph observe ol_dialogs ol_kit page patch place polyglyph printer regexp
    resource rule scrbox session shadow simpcomp slider smf_kit stencil stepper style
    superpose target telltale texcomp tformsetter tiff tile transformer xymarker
)
set(OS_SRCS directory file host listimpl math memory string ustring)
set(DISPATCH_SRCS dispatcher iohandler)
set(IV2_6_SRCS
    adjuster2_6 banner border2_6 box2_6 button2_6 compeditor control deck2_6 dialog2_6
    filebrowser filechooser frame glue2_6 interactor matcheditor menu2_6 message painter
    panner2_6 perspective rubband rubcurve rubgroup rubline rubrect rubverts scene
    scrollbar2_6 scroller2_6 sensor shape strbrowser strchooser streditor subject
    textbuffer textdisplay texteditor tform2_6 tray viewport world
)

# the Qt backend: what libIV's IV-X11 directory supplies on X11
set(SRCS qtcanvas.cpp qtresources.cpp qtdispatcher.cpp qtevent.cpp qtwindow.cpp qtcursor.cpp
    qtpattern.cpp qtpainter.cpp qtinter.cpp qtevent2_6.cpp qtraster.cpp
    qtbitmap.cpp qtselection.cpp qttouch.cpp)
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

# imake's KitFlags: the look-and-feel kits built in, and the default one
set_source_files_properties(${IVSRC}/InterViews/kit.c ${IVSRC}/InterViews/dialogs.c PROPERTIES
    COMPILE_DEFINITIONS "motif_kit;sgi_motif_kit;openlook_kit;bw_kit;default_kit=SMFKit")

add_library(ivqt STATIC ${SRCS})
target_include_directories(ivqt PUBLIC ${IVSRC}/include ${IVSRC}/include/ivstd)
target_compile_definitions(ivqt PUBLIC cplusplus_2_1)
target_compile_options(ivqt PUBLIC -Wno-deprecated-register -Wno-write-strings)
target_link_libraries(ivqt PUBLIC Qt6::Widgets)
# the sources that call system() or wordexp(), which iOS doesn't have
if(IOS)
    set_source_files_properties(${IVSRC}/ComTerp/ctrlfunc.c ${IVSRC}/ComTerp/soundfunc.c
        ${IVSRC}/OverlayUnidraw/oved.c ${IVSRC}/OverlayUnidraw/ovexport.c
        ${IVSRC}/OverlayUnidraw/ovprint.c ${IVSRC}/Unidraw/catcmds.c PROPERTIES
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/iosprocess.h")
endif()

# ivtools' own libtiff, with the options imake gives it on a Mac; glibc hides
# the BSD types it uses under _XOPEN_SOURCE.  Its Group 3 and 4 decoding
# tables come from a program run during the build, compiled for the machine
# building even when the target is iOS.
if(CMAKE_HOST_APPLE)
    # Xcode's environment names the iOS deployment target, which -target overrides
    set(HOST_CC xcrun --sdk macosx clang -target ${CMAKE_HOST_SYSTEM_PROCESSOR}-apple-macos11)
else()
    set(HOST_CC ${CMAKE_C_COMPILER})
endif()
set(TIFFSRC ${IVSRC}/TIFF)
set(TIFF_FLAGS -DHAVE_IEEEFP)
if(APPLE)
    list(APPEND TIFF_FLAGS -D_XOPEN_SOURCE)
endif()
set(G3STATES ${CMAKE_CURRENT_BINARY_DIR}/tiff/g3states.h)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tiff)
add_custom_command(OUTPUT ${G3STATES}
    COMMAND ${HOST_CC} -std=gnu2x ${TIFF_FLAGS} -I${IVSRC}/include/TIFF
        -o tiff/mkg3states ${TIFFSRC}/mkg3states.c
    COMMAND tiff/mkg3states > ${G3STATES}
    DEPENDS ${TIFFSRC}/mkg3states.c ${TIFFSRC}/t4.h
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} VERBATIM)
set(TIFF_SRCS aux ccittrle close compat compress dir dirinfo dirread dirwrite dumpmode error
    fax3 fax4 flush getimage jpeg lzw machdep next open packbits print read strip swab
    thunder tile version warning write)
list(TRANSFORM TIFF_SRCS REPLACE "(.+)" "${TIFFSRC}/tif_\\1.c")
add_library(ivtiff STATIC ${TIFF_SRCS} ${G3STATES})
target_include_directories(ivtiff PRIVATE ${IVSRC}/include/TIFF ${CMAKE_CURRENT_BINARY_DIR}/tiff)
target_compile_options(ivtiff PRIVATE -std=gnu2x -fno-common ${TIFF_FLAGS})
set_source_files_properties(${TIFFSRC}/tif_compress.c PROPERTIES
    COMPILE_DEFINITIONS "PACKBITS_SUPPORT;LZW_SUPPORT")
set_target_properties(ivtiff PROPERTIES AUTOMOC OFF)
target_link_libraries(ivqt PRIVATE ivtiff)

# The test driver needs a command line, which an iOS app doesn't have.
if(NOT IOS)
    add_executable(qtspike main.cpp tree.cpp dispatchtest.cpp glyphwidget.cpp eventtest.cpp
        reentertest.cpp canvastest.cpp)
    target_link_libraries(qtspike PRIVATE ivqt)
    if(TARGET Qt6::Test)
        target_sources(qtspike PRIVATE inputtest.cpp)
        target_link_libraries(qtspike PRIVATE Qt6::Test)
        target_compile_definitions(qtspike PRIVATE HAVE_QTTEST)
        set_source_files_properties(inputtest.cpp PROPERTIES
            COMPILE_DEFINITIONS iv2_6_compatible INCLUDE_DIRECTORIES ${IVSRC}/include/IV-2_6)
    endif()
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

# idraw, its sources and those of the Unidraw libraries under it unmodified
file(GLOB UNIDRAW_FILES CONFIGURE_DEPENDS ${IVSRC}/Unidraw/*.c)
file(GLOB UNIIDRAW_FILES CONFIGURE_DEPENDS ${IVSRC}/UniIdraw/*.c)
set_source_files_properties(${UNIDRAW_FILES} ${UNIIDRAW_FILES} ${IVSRC}/idraw/main.c
    PROPERTIES LANGUAGE CXX)
add_library(unidrawqt STATIC ${UNIDRAW_FILES})
target_link_libraries(unidrawqt PUBLIC ivqt)
iv_program(idraw ${IVSRC}/idraw/main.c ${UNIIDRAW_FILES})
target_link_libraries(idraw PRIVATE unidrawqt)
target_include_directories(idraw PRIVATE ${IVSRC} ${IVSRC}/include/IV-2_6)
target_compile_definitions(idraw PRIVATE iv2_6_compatible)
# the same program taking its input from a script, for tests
if(TARGET Qt6::Test AND NOT IOS)
    iv_program(idraw_drive ${IVSRC}/idraw/main.c ${UNIIDRAW_FILES} drive.cpp)
    target_link_libraries(idraw_drive PRIVATE unidrawqt Qt6::Test)
    target_include_directories(idraw_drive PRIVATE ${IVSRC} ${IVSRC}/include/IV-2_6)
    target_compile_definitions(idraw_drive PRIVATE iv2_6_compatible)
    set_source_files_properties(drive.cpp PROPERTIES SKIP_AUTOMOC ON)
endif()

# drawtool, its sources and those of the libraries under it unmodified
# the .c files of some src directories, as C++
function(iv_sources var)
    set(files)
    foreach(dir ${ARGN})
        file(GLOB found CONFIGURE_DEPENDS ${IVSRC}/${dir}/*.c)
        list(APPEND files ${found})
    endforeach()
    set_source_files_properties(${files} PROPERTIES LANGUAGE CXX)
    set(${var} ${files} PARENT_SCOPE)
endfunction()

# the interpreter, and the ACE-lite reactor waiting in Qt's event loop
iv_sources(COMTERP_FILES ComUtil Attribute Time ComTerp ACE-lite AceDispatch)
add_library(comterpqt STATIC ${COMTERP_FILES} qtreactor.cpp)
target_link_libraries(comterpqt PUBLIC ivqt)
target_include_directories(comterpqt PUBLIC ${IVSRC} ${IVSRC}/include/ACE-lite)
target_compile_definitions(comterpqt PUBLIC HAVE_ACE __ACE_INLINE__)
set_source_files_properties(${IVSRC}/ACE-lite/reactor.c PROPERTIES
    COMPILE_DEFINITIONS ACE_LITE_CUSTOM_WAIT)
set_source_files_properties(${IVSRC}/ComUtil/errsys.c PROPERTIES COMPILE_DEFINITIONS
    "ABSLIBALLDIR=\"/usr/local/lib/ivtools/\";RELLIBALLDIR=\"ivtools/lib/ivtools/\"")

if(TARGET qtspike)
    target_sources(qtspike PRIVATE reactortest.cpp)
    target_link_libraries(qtspike PRIVATE comterpqt)
endif()

iv_sources(GLYPH_FILES IVGlyph AttrGlyph ComGlyph TopoFace)
add_library(ivglyphqt STATIC ${GLYPH_FILES})
target_link_libraries(ivglyphqt PUBLIC comterpqt)

# OverlayUnidraw mixes sources on the 2.6 classes with ones on 3.1's,
# which imake's Obj31 and ObjACE mark: those look in IV-2_6 last.
iv_sources(OVERLAY_FILES OverlayUnidraw)
# these need the optional clippoly library
list(FILTER OVERLAY_FILES EXCLUDE REGEX "/(ovclip|cliplinepoly|clippoly)\\.c$")
set(OVERLAY31_FILES ${OVERLAY_FILES})
set(OVERLAY31 grloctool ovabout ovcamcmds ovchainview ovcmds ovctrl ovexport ovfixview
    ovgdialog ovimport ovipcmds ovkit ovprint ovshowhide setattrbyexpr setattrcmd
    slctbyattr aceimport)
list(JOIN OVERLAY31 "|" OVERLAY31_NAMES)
list(FILTER OVERLAY31_FILES INCLUDE REGEX "/(${OVERLAY31_NAMES})\\.c$")
list(REMOVE_ITEM OVERLAY_FILES ${OVERLAY31_FILES})
add_library(overlay31qt OBJECT ${OVERLAY31_FILES})
target_link_libraries(overlay31qt PUBLIC ivglyphqt unidrawqt)
target_include_directories(overlay31qt PRIVATE
    ${IVSRC}/include ${IVSRC}/include/IV-2_6 ${IVSRC}/OverlayUnidraw)
target_compile_definitions(overlay31qt PRIVATE iv2_6_incompatible iv2_6_compatible)
add_library(overlayqt STATIC ${OVERLAY_FILES} ${UNIIDRAW_FILES} $<TARGET_OBJECTS:overlay31qt>)
target_link_libraries(overlayqt PUBLIC ivglyphqt unidrawqt)
target_include_directories(overlayqt PUBLIC ${IVSRC}/include/IV-2_6)
target_compile_definitions(overlayqt PUBLIC iv2_6_compatible)

set_source_files_properties(${IVSRC}/drawtool/main.c PROPERTIES LANGUAGE CXX)
iv_program(drawtool ${IVSRC}/drawtool/main.c)
target_link_libraries(drawtool PRIVATE overlayqt)
if(TARGET Qt6::Test AND NOT IOS)
    iv_program(drawtool_drive ${IVSRC}/drawtool/main.c drive.cpp)
    target_link_libraries(drawtool_drive PRIVATE overlayqt Qt6::Test)
endif()

# x11/xtree.cpp, unmodified: Session, ApplicationWindow and run_window on Qt
iv_program(ivtree x11/xtree.cpp tree.cpp)

# -DQTSPIKE_ASAN=ON builds the spike and the InterViews sources it compiles
# with AddressSanitizer; Qt itself stays uninstrumented.  Use after scope goes
# unchecked: idarrows.c's temporaries drop a Transformer that is on the stack
# just after it.
option(QTSPIKE_ASAN "Build with AddressSanitizer" OFF)
if(QTSPIKE_ASAN)
    target_compile_options(ivqt PUBLIC -fsanitize=address -fno-sanitize-address-use-after-scope -fno-omit-frame-pointer -g)
    target_link_options(ivqt PUBLIC -fsanitize=address)
endif()
