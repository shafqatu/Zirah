# Get help from a friend (CONTRACT.md): someone you trust sees your screen and
# shows you how, between two computers, straight and locked.
#
#   /usr/bin/ferrix-friend                        the windows, for both sides
#   /usr/libexec/ferrix/ferrix-friend-line        the line between the two (go/)
#   /usr/libexec/ferrix/ferrix-friend-view        unpacks the friend's pictures, walled off
#   plugin/                                       the friend's mouse and keys: built into the capture plugin
#   mirror/                                       the screen as VP8: built into ferrix-cast-mirror
#
# The desktop's side is shell/ (built into ferrix-shell: sources.cmake); the friend's side in a browser is
# website/help (its proof is proof.js, held against go/proof by tests/page.mjs).
find_package(Qt6 REQUIRED COMPONENTS Network DBus Svg Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FRIEND_VPX IMPORTED_TARGET vpx)
pkg_check_modules(FRIEND_ICU IMPORTED_TARGET icu-i18n icu-uc)

# What can't be built without packages that a computer may not have is left out
# with one line (shown by every compile), so the rest of Ferrix still compiles.
# An image needs them all, so there it's an error (FERRIX_WHOLE, mkosi.build.chroot):
# src/friend/CONTRACT.md, "What it's built with".
function(friend_left_out what packages)
    if(FERRIX_WHOLE)
        message(FATAL_ERROR "src/friend: ${what} can't be built, it needs ${packages}")
    endif()
    string(MAKE_C_IDENTIFIER "${what}" name)
    add_custom_target(friend-without-${name} ALL
        COMMAND ${CMAKE_COMMAND} -E echo "src/friend: ${what} left out, it needs ${packages}" VERBATIM)
endfunction()

# ---- the line ---------------------------------------------------------------
# Go, linked into one file from Debian's packages (pion, gospake2, coder/websocket,
# x/crypto); nothing is downloaded. Go makes programs for another processor
# itself, so GOARCH only names it.
find_program(FRIEND_GO NAMES go HINTS /usr/lib/go-1.24/bin)
set(FRIEND_GO_SOURCES /usr/share/gocode/src)
if(FRIEND_GO AND EXISTS ${FRIEND_GO_SOURCES}/github.com/pion/webrtc AND EXISTS ${FRIEND_GO_SOURCES}/salsa.debian.org/vasudev/gospake2 AND EXISTS ${FRIEND_GO_SOURCES}/github.com/coder/websocket)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64|AMD64")
    set(FRIEND_GOARCH amd64)
else()
    set(FRIEND_GOARCH arm64)
endif()
file(GLOB_RECURSE FRIEND_GO_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/go/*.go)
set(FRIEND_GOPATH ${CMAKE_CURRENT_BINARY_DIR}/gopath)
file(MAKE_DIRECTORY ${FRIEND_GOPATH}/src/ferrix.local)
file(CREATE_LINK ${CMAKE_CURRENT_SOURCE_DIR}/go ${FRIEND_GOPATH}/src/ferrix.local/friend SYMBOLIC)
# Three of the libraries with fixes that Debian doesn't have yet (fixes/*.patch): copies, found before Debian's
file(GLOB FRIEND_FIXES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fixes/*)
set(FRIEND_FIXED ${CMAKE_CURRENT_BINARY_DIR}/go-fixed.stamp)
add_custom_command(OUTPUT ${FRIEND_FIXED}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/fixes/fixed.sh /usr/share/gocode ${FRIEND_GOPATH}
    COMMAND ${CMAKE_COMMAND} -E touch ${FRIEND_FIXED}
    DEPENDS ${FRIEND_FIXES} ${FRIEND_GO_SOURCES}/github.com/pion/dtls/v2/crypto.go ${FRIEND_GO_SOURCES}/github.com/pion/stun/xoraddr.go ${FRIEND_GO_SOURCES}/github.com/pion/sctp/rtx_timer.go
    COMMENT "Putting the fixes into copies of pion's dtls, stun and sctp" VERBATIM)
# An x86-64 image is built on an arm64 computer through qemu-user, which hands out memory at addresses
# Go doesn't expect on x86-64: it crashes at once ("lfstack.push", or a fault in its first second).
# With the older memory layout (setarch -L) it runs, and makes the same file to the byte.
set(FRIEND_LAYOUT)
if(FRIEND_GOARCH STREQUAL "amd64")
    execute_process(COMMAND setarch -L true RESULT_VARIABLE FRIEND_LAYOUT_RESULT OUTPUT_QUIET ERROR_QUIET)
    if(FRIEND_LAYOUT_RESULT EQUAL 0)
        set(FRIEND_LAYOUT setarch -L)
    endif()
endif()
set(FRIEND_GO_RUN ${CMAKE_COMMAND} -E env GO111MODULE=off GOPATH=${FRIEND_GOPATH}:/usr/share/gocode GOCACHE=${CMAKE_CURRENT_BINARY_DIR}/gocache
                  GOFLAGS=-buildvcs=false CGO_ENABLED=0 GOOS=linux GOARCH=${FRIEND_GOARCH} GOTOOLCHAIN=local GOPROXY=off ${FRIEND_LAYOUT} ${FRIEND_GO})
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line
    COMMAND ${FRIEND_GO_RUN} build -trimpath -ldflags "-s -w -buildid=" -o ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line ferrix.local/friend/line
    DEPENDS ${FRIEND_GO_FILES} ${FRIEND_FIXED}
    COMMENT "Building ferrix-friend-line (Go)" VERBATIM)
# The licences of what's linked in go along with it
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line.licences
    COMMAND ${CMAKE_COMMAND} -E env GO111MODULE=off GOPATH=${FRIEND_GOPATH}:/usr/share/gocode GOCACHE=${CMAKE_CURRENT_BINARY_DIR}/gocache
            CGO_ENABLED=0 GOOS=linux GOARCH=${FRIEND_GOARCH} GOTOOLCHAIN=local GOPROXY=off
            ${FRIEND_LAYOUT} sh ${CMAKE_CURRENT_SOURCE_DIR}/go/notices.sh ${FRIEND_GO} ferrix.local/friend/line ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line.licences
    DEPENDS ${FRIEND_GO_FILES} ${FRIEND_FIXED} ${CMAKE_CURRENT_SOURCE_DIR}/go/notices.sh
    VERBATIM)
add_custom_target(ferrix-friend-line-go ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line.licences)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line DESTINATION libexec/ferrix)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/ferrix-friend-line.licences DESTINATION share/doc/ferrix RENAME friend-line-licences.txt)
else()
    friend_left_out("ferrix-friend-line" "golang-go, golang-github-pion-webrtc.v3-dev, golang-debian-vasudev-gospake2-dev, golang-nhooyr-websocket-dev")
endif()

# ---- the pictures that come -------------------------------------------------
if(FRIEND_VPX_FOUND)
add_executable(ferrix-friend-view view/main.cpp ${CMAKE_SOURCE_DIR}/common/seal.h)
target_include_directories(ferrix-friend-view PRIVATE ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(ferrix-friend-view PRIVATE PkgConfig::FRIEND_VPX)
target_compile_options(ferrix-friend-view PRIVATE -Wall -Wextra -O2)
install(TARGETS ferrix-friend-view RUNTIME DESTINATION libexec/ferrix)
else()
    friend_left_out("ferrix-friend-view" "libvpx-dev")
endif()

# ---- what the windows, the desktop and the tests share ----------------------
add_library(ferrixfriend STATIC
    friendwire.cpp friendwire.h
    settings.cpp settings.h
    line.cpp line.h
)
set_target_properties(ferrixfriend PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_include_directories(ferrixfriend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ferrixfriend PUBLIC Qt6::Core)
target_compile_options(ferrixfriend PRIVATE -Wall -Wextra)

# ---- the windows ------------------------------------------------------------
qt_add_executable(ferrix-friend
    window/main.cpp
    ${CMAKE_SOURCE_DIR}/common/ferrixapp.cpp ${CMAKE_SOURCE_DIR}/common/ferrixapp.h
    ${CMAKE_SOURCE_DIR}/common/opener.cpp ${CMAKE_SOURCE_DIR}/common/opener.h
    ${CMAKE_SOURCE_DIR}/common/activation.cpp ${CMAKE_SOURCE_DIR}/common/activation.h ${CMAKE_SOURCE_DIR}/common/launchtoken.h
    ${CMAKE_SOURCE_DIR}/common/sysfacts.cpp ${CMAKE_SOURCE_DIR}/common/sysfacts.h
    ${CMAKE_SOURCE_DIR}/common/themeicon.cpp ${CMAKE_SOURCE_DIR}/common/themeicon.h
)
file(GLOB FRIEND_QML CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/window/*.qml)
foreach(qml IN LISTS FRIEND_QML)
    get_filename_component(name ${qml} NAME)
    set_source_files_properties(${qml} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
set_source_files_properties(window/FriendLook.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(ferrix-friend
    URI Ferrix.Friend
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES ${FRIEND_QML}
    SOURCES window/askedapp.cpp window/askedapp.h window/giveapp.cpp window/giveapp.h
            window/friendpicture.cpp window/friendpicture.h window/picturenames.h
            pictures.cpp pictures.h picturenames.cpp threepictures.cpp
)
qt_add_resources(ferrix-friend friendpictures PREFIX "/friend" BASE pictures FILES pictures/pictures.json)
target_include_directories(ferrix-friend PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/window ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/language)
target_link_libraries(ferrix-friend PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickPrivate Qt6::DBus Qt6::Svg
    ferrixfriend ferrixuiplugin
)
# (numbers in words, "forty-two": with ICU, which Qt brings along)
if(FRIEND_ICU_FOUND)
    target_link_libraries(ferrix-friend PRIVATE PkgConfig::FRIEND_ICU)
    target_compile_definitions(ferrix-friend PRIVATE FERRIX_FRIEND_ICU)
else()
    friend_left_out("numbers in words" "libicu-dev")
endif()
target_compile_options(ferrix-friend PRIVATE -Wall -Wextra)
install(TARGETS ferrix-friend RUNTIME DESTINATION bin)
install(FILES org.ferrix.Friend.desktop org.ferrix.FriendGive.desktop DESTINATION share/applications)

# ---- tests (not installed): make tests APP=friend ---------------------------
# The code, the messages, the line's pipe, what a friend reaches, the record; and
# with Go the line's own tests (proof, meeting point, connection), everything on
# this computer. tests/interop.py and tests/page.mjs are run by hand.
qt_add_executable(ferrix-friend-tests EXCLUDE_FROM_ALL
    tests/tst_friend.cpp
    visits.cpp visits.h plugin/rules.hpp
    pictures.cpp pictures.h picturenames.cpp threepictures.cpp
)
qt_add_resources(ferrix-friend-tests friendpictures PREFIX "/friend" BASE pictures FILES pictures/pictures.json)
target_include_directories(ferrix-friend-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/plugin ${CMAKE_SOURCE_DIR}/language)
target_link_libraries(ferrix-friend-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Quick Qt6::Svg Qt6::Test ferrixfriend)
target_compile_options(ferrix-friend-tests PRIVATE -Wall -Wextra)
if(FRIEND_GOPATH)
    target_compile_definitions(ferrix-friend-tests PRIVATE FERRIX_FRIEND_GO="${FRIEND_GO}"
        FERRIX_FRIEND_GOPATH="${FRIEND_GOPATH}:/usr/share/gocode" FERRIX_FRIEND_GOCACHE="${CMAKE_CURRENT_BINARY_DIR}/gocache")
    add_dependencies(ferrix-friend-tests ferrix-friend-line-go)
endif()
