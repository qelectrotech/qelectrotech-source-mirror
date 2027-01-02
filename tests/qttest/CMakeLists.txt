# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech.
#
# QElectroTech is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 2 of the License, or
# (at your option) any later version.
#
# QElectroTech is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.

cmake_minimum_required(VERSION 3.5)

message("..___________________________________________________________________")

project(qt_unittests LANGUAGES CXX)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

SET(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

message(".. PROJECT_NAME              :" ${PROJECT_NAME})
message(".. PROJECT_SOURCE_DIR        :" ${PROJECT_SOURCE_DIR})
if(NOT DEFINED QET_DIR)
  set(QET_DIR "../..")
  message(".. QET_DIR is not set, assuming QET is ../..")
endif()
message(".. QET_DIR                   :" ${QET_DIR})
if(NOT DEFINED QET_COMPONENTS)
  message(".. QET_COMPONENTS is not set !!! I set them up !!!")
  include(../../cmake/qet_compilation_vars.cmake)
endif()

find_package(
 Qt6
 COMPONENTS
 ${QET_COMPONENTS}
 Test
 REQUIRED)

# tst_crashhandler compiles crashhandler.cpp, which on a non-Windows build
# may pull in backtrace(). Resolved the same way as in the top-level
# CMakeLists so this directory also configures standalone -- on FreeBSD the
# symbol lives in libexecinfo, not libc.
if(NOT DEFINED Backtrace_FOUND)
  find_package(Backtrace QUIET)
  if(Backtrace_FOUND)
    include_directories(${Backtrace_INCLUDE_DIRS})
    add_compile_definitions(QET_CRASH_BACKTRACE)
  endif()
endif()

include(../../cmake/fetch_kdeaddons.cmake)
include(../../cmake/fetch_singleapplication.cmake)
include(../../cmake/fetch_pugixml.cmake)

enable_testing()

add_executable(tst_darkimagelayers tst_darkimagelayers.cpp
  ${QET_DIR}/sources/palettegraphicsview.cpp ${QET_DIR}/sources/palettegraphicsview.h
  ${QET_DIR}/sources/qetpalette.cpp)
add_test(NAME tst_darkimagelayers COMMAND tst_darkimagelayers)
set_tests_properties(tst_darkimagelayers PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_darkimagelayers PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_darkimagelayers PRIVATE Qt::Test Qt::Widgets)
# The frame of a selected item, deferred past the inversion of a dark sheet.
add_executable(tst_darkselectionframe tst_darkselectionframe.cpp
  ${QET_DIR}/sources/palettegraphicsview.cpp ${QET_DIR}/sources/palettegraphicsview.h
  ${QET_DIR}/sources/qetpalette.cpp)
add_test(NAME tst_darkselectionframe COMMAND tst_darkselectionframe)
target_include_directories(tst_darkselectionframe PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_darkselectionframe PRIVATE Qt::Test Qt::Widgets)
# The docks of a main window keep their saved width when the window system
# grows the window as it opens (Wayland).
add_executable(tst_mainwindowstate tst_mainwindowstate.cpp
  ${QET_DIR}/sources/utils/mainwindowstate.cpp ${QET_DIR}/sources/utils/mainwindowstate.h)
add_test(NAME tst_mainwindowstate COMMAND tst_mainwindowstate)
set_tests_properties(tst_mainwindowstate PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_mainwindowstate PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_mainwindowstate PRIVATE Qt::Test Qt::Widgets)
# MSVC's Debug libraries make QElectroTech five to eight times slower than a
# GCC build, for which the tests' time limits were chosen. Every limit is
# multiplied by this scale: ctest's below, and the tests' own through
# QET_TEST_TIMEOUT_SCALE (qettesttimeout.h, ninja_probe.py), set at the end.
if(MSVC)
  set(qet_test_timeout_scale 5)
else()
  set(qet_test_timeout_scale 1)
endif()
math(EXPR qet_probe_ctest_timeout "300 * ${qet_test_timeout_scale}")
# Each probe test below links its probe with ninja in this build folder.
# ninja_probe.py locks that build step, so two ninja runs never share the
# folder; the probes themselves run side by side, each in its own folder.
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND AND CMAKE_GENERATOR STREQUAL "Ninja")
  add_test(NAME tst_handlersizeintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_handle_size_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/handle_size_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_handlersizeintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_test(NAME tst_attachedplainpaste
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_attached_plain_paste_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/attached_plain_paste_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_attachedplainpaste PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The probe opens and saves the whole industrial example: about 10 minutes
  # in a Debug build with GCC, and five to eight times as long with MSVC's
  # Debug libraries.
  if(MSVC)
    set(qet_lazyfolios_timeout 7200)
  else()
    set(qet_lazyfolios_timeout 2400)
  endif()
  math(EXPR qet_lazyfolios_ctest_timeout "${qet_lazyfolios_timeout} + 600")
  add_test(NAME tst_lazyfolios
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_lazy_folios_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/lazy_folios_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/../../examples/industrial.qet
      --timeout ${qet_lazyfolios_timeout})
  set_tests_properties(tst_lazyfolios PROPERTIES TIMEOUT ${qet_lazyfolios_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Deleting a cable, undoing the delete twice and then editing anything
  # has both cable commands tearing down the same cable. Runs under the
  # same objects the application uses, so a second free is caught.
  add_test(NAME tst_cableundointegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_cable_undo_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/cable_undo_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_cableundointegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The folio-wide crosshair follows the mouse on the grid, on screen
  # only, and goes when the mouse leaves or the option is off.
  add_test(NAME tst_crosshairintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_crosshair_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/crosshair_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_crosshairintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The label of a terminal strip at its first terminal: it moves with it,
  # goes to a new first terminal, follows a rename; not saved.
  add_test(NAME tst_striplabelintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_strip_label_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/strip_label_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/strip_labels.qet)
  set_tests_properties(tst_striplabelintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The pointer: a four-way arrow over what a drag moves; with the
  # crosshair, drawn on its grid point in place of the system's.
  add_test(NAME tst_movepointerintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_move_pointer_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/move_pointer_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_movepointerintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # A linked folio report shows a pointing hand and jumps to its other
  # end on a double click, on the arrow and on its label text; the end
  # jumped to is highlighted for a moment.
  add_test(NAME tst_reportjumpintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_report_jump_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/report_jump_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/linked_reports.qet)
  set_tests_properties(tst_reportjumpintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # "Place symbol texts": label and notes as one block at one of nine
  # points beside the drawing, aligned to hang on it; one undo step.
  add_test(NAME tst_symboltextplacementintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_symbol_text_placement_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/symbol_text_placement_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_symboltextplacementintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The outline and the click area of a fixed-width text are the lines
  # written, not the whole box.
  add_test(NAME tst_textoutlineintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_text_outline_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/text_outline_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_textoutlineintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # A group of symbol texts keeps the point it is aligned on when a text
  # grows: the right edge when aligned right, the middle when centred.
  add_test(NAME tst_textgroupanchorintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_text_group_anchor_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/text_group_anchor_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_textgroupanchorintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Width and height of a symbol's text, each fixed or not: a fixed
  # height cuts off the lines that do not fit; saved and undone.
  add_test(NAME tst_textfixedsizeintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_text_fixed_size_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/text_fixed_size_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_textfixedsizeintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Automatic connections kept up to date: wires removed and found again
  # as terminals move out of and back into line, interruption points,
  # wires drawn by hand left alone, undo as one step.
  add_test(NAME tst_autoconnectintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_auto_connect_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/auto_connect_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/auto_connect.qet)
  set_tests_properties(tst_autoconnectintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Corners, T-junctions and folio reports placed along a drag, one on
  # each line it crosses, joined automatically, in one undo step.
  add_test(NAME tst_autoconnectdragintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_auto_connect_drag_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/auto_connect_drag_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/auto_connect_drag.qet)
  set_tests_properties(tst_autoconnectdragintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # A drawing aid (an interruption point): light grey on screen, never
  # printed nor exported, hidden with View > Show, no label of its own.
  add_test(NAME tst_drawingaidintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_drawing_aid_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/drawing_aid_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/auto_connect.qet)
  set_tests_properties(tst_drawingaidintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
if(Python3_Interpreter_FOUND AND CMAKE_GENERATOR STREQUAL "Ninja")
  add_test(NAME tst_darkimageintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_image_dark_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/image_dark_integration_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_darkimageintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # A dark custom sheet shows the lines light, or yellow symbols and red
  # conductors; printing and exporting stay black on white.
  add_test(NAME tst_sheetinkintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_sheet_ink_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/sheet_ink_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/coil_contact_wired.qet)
  set_tests_properties(tst_sheetinkintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Dragging the left width handle of a symbol's text keeps its right
  # edge in place, the right handle its left edge; undo restores both.
  add_test(NAME tst_elementtextresizeintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_element_text_resize_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/element_text_resize_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_elementtextresizeintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Branches fuse - contactor - motor are straightened, and spread evenly
  # along a line drawn with the mouse or over the sheet, as one undo step.
  add_test(NAME tst_spreadbranchesintegration
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_spread_branches_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/spread_branches_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/motor_branches.qet)
  set_tests_properties(tst_spreadbranchesintegration PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The Sheet tab gives its free height to the title block widget and
  # the Template row keeps its own height -- on both pages, so a widget
  # added after it later cannot bring the empty band at the bottom back.
  add_test(NAME tst_sheettablayout
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_sheet_tab_layout_probe.py
      --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:qelectrotech>
      --source ${CMAKE_CURRENT_SOURCE_DIR}/sheet_tab_layout_probe.cpp
      --fixture ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unlinked_contact_label.qet)
  set_tests_properties(tst_sheettablayout PROPERTIES TIMEOUT ${qet_probe_ctest_timeout}
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(${PROJECT_NAME} tst_mytest.cpp)
add_test(NAME ${PROJECT_NAME} COMMAND ${PROJECT_NAME})

target_link_libraries(
  ${PROJECT_NAME}
  PRIVATE
  Qt::Test
  ${KF_PRIVATE_LIBRARIES}
  ${QET_PRIVATE_LIBRARIES})

# diagramsortkeys.h is a header-only helper (no QET link deps needed
# beyond Qt itself), so this test builds independently of the rest of
# the QET sources.
add_executable(tst_diagramsortkeys tst_diagramsortkeys.cpp)
add_test(NAME tst_diagramsortkeys COMMAND tst_diagramsortkeys)
target_include_directories(tst_diagramsortkeys PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_diagramsortkeys PRIVATE Qt::Test)

add_executable(tst_devicenavigator tst_devicenavigator.cpp)
add_test(NAME tst_devicenavigator COMMAND tst_devicenavigator)
target_include_directories(tst_devicenavigator PRIVATE ${QET_DIR}/sources ${QET_DIR}/sources/ui)
target_link_libraries(tst_devicenavigator PRIVATE qelectrotech_objects Qt::Test)

add_executable(tst_dimensionitem tst_dimensionitem.cpp)
add_test(NAME tst_dimensionitem COMMAND tst_dimensionitem)
target_include_directories(tst_dimensionitem PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_dimensionitem PRIVATE qelectrotech_objects Qt::Test)

# The project file of a crash-recovery file, from the URL that QElectroTech's
# own KAutoSaveFile gives and from the one KDE's gives.
add_executable(tst_autosavemanagedfilepath tst_autosavemanagedfilepath.cpp)
add_test(NAME tst_autosavemanagedfilepath COMMAND tst_autosavemanagedfilepath)
target_include_directories(tst_autosavemanagedfilepath PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_autosavemanagedfilepath PRIVATE qelectrotech_objects Qt::Test)

# The 7-Zip reader of the EDZ import keeps every entry inside the folder it
# extracts to: an absolute name or one that climbs out with ".." is refused.
add_executable(tst_sevenzipextract tst_sevenzipextract.cpp)
add_test(NAME tst_sevenzipextract COMMAND tst_sevenzipextract)
target_include_directories(tst_sevenzipextract PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_sevenzipextract PRIVATE qelectrotech_objects Qt::Test)

# positionorder.h is header-only: the position comparisons behind element
# renumbering and terminal numbering, as strict weak orderings for std::sort.
add_executable(tst_positionorder tst_positionorder.cpp)
target_include_directories(tst_positionorder PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_positionorder PRIVATE Qt::Test Qt::Core)
add_test(NAME tst_positionorder COMMAND tst_positionorder)

# bordercelllabels.h is header-only too.
add_executable(tst_bordercelllabels tst_bordercelllabels.cpp)
add_test(NAME tst_bordercelllabels COMMAND tst_bordercelllabels)
target_include_directories(tst_bordercelllabels PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_bordercelllabels PRIVATE Qt::Test)

# contactusage.h is a header-only helper holding the contact counting
# rules, so this test builds independently of the rest of the QET sources.
add_executable(tst_contactusage tst_contactusage.cpp)
add_test(NAME tst_contactusage COMMAND tst_contactusage)
target_include_directories(tst_contactusage PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_contactusage PRIVATE Qt::Test)

# textgrid.h is a header-only helper holding the text snap rules, so this
# test builds independently of the rest of the QET sources.
add_executable(tst_textgrid tst_textgrid.cpp)
add_test(NAME tst_textgrid COMMAND tst_textgrid)
target_include_directories(tst_textgrid PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_textgrid PRIVATE Qt::Test)

# foliogrid.h is header-only: the folio grid step as read from the
# settings, never 0 or negative, so no reader can divide by it or loop on it.
add_executable(tst_foliogrid tst_foliogrid.cpp)
target_include_directories(tst_foliogrid PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_foliogrid PRIVATE Qt::Test Qt::Core)
add_test(NAME tst_foliogrid COMMAND tst_foliogrid)

# ProjectLanguages is the project's texts in other languages: what is shown
# for a text, the XML it is saved as and the CSV a translator works with.
add_executable(tst_projectlanguages tst_projectlanguages.cpp
  ${QET_DIR}/sources/properties/projectlanguages.cpp)
add_test(NAME tst_projectlanguages COMMAND tst_projectlanguages)
target_include_directories(tst_projectlanguages PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_projectlanguages PRIVATE Qt::Test Qt::Core Qt::Xml)

# The project's texts in other languages are saved as read, only when there
# are any, and held by the project database (project_setting).
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_projectlanguagesfile
    tst_projectlanguagesfile.cpp)
  add_test(NAME tst_projectlanguagesfile COMMAND tst_projectlanguagesfile)
  add_dependencies(tst_projectlanguagesfile qelectrotech)
  target_link_libraries(tst_projectlanguagesfile PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_projectlanguagesfile PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  add_executable(
    tst_tabletranslation
    tst_tabletranslation.cpp)
  add_test(NAME tst_tabletranslation COMMAND tst_tabletranslation)
  add_dependencies(tst_tabletranslation qelectrotech)
  target_link_libraries(tst_tabletranslation PRIVATE Qt::Test)
  target_compile_definitions(tst_tabletranslation PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  add_executable(
    tst_titleblocklanguage
    tst_titleblocklanguage.cpp)
  add_test(NAME tst_titleblocklanguage COMMAND tst_titleblocklanguage)
  add_dependencies(tst_titleblocklanguage qelectrotech)
  target_include_directories(tst_titleblocklanguage PRIVATE ${QET_DIR}/sources)
  target_link_libraries(tst_titleblocklanguage PRIVATE qelectrotech_objects Qt::Test)
  target_compile_definitions(tst_titleblocklanguage PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  add_executable(
    tst_textclearance
    tst_textclearance.cpp)
  add_test(NAME tst_textclearance COMMAND tst_textclearance)
  add_dependencies(tst_textclearance qelectrotech)
  target_link_libraries(tst_textclearance PRIVATE Qt::Test)
  target_compile_definitions(tst_textclearance PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")
endif()

# textlines.h is header-only: the lines of a text as they are laid out,
# for the exports that write a text line by line.
add_executable(tst_textlines tst_textlines.cpp)
add_test(NAME tst_textlines COMMAND tst_textlines)
set_tests_properties(tst_textlines PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_textlines PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_textlines PRIVATE Qt::Test Qt::Gui)

# elementviewgrid.h is header-only: the symbol editor's snap step at each
# zoom (bugtracker #112), tested without an editor window.
add_executable(tst_elementviewgrid tst_elementviewgrid.cpp)
add_test(NAME tst_elementviewgrid COMMAND tst_elementviewgrid)
target_include_directories(tst_elementviewgrid PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_elementviewgrid PRIVATE Qt::Test)

# alignment.h is header-only too (it builds on textgrid.h): the geometry
# behind the align commands, tested without a scene.
add_executable(tst_alignment tst_alignment.cpp)
add_test(NAME tst_alignment COMMAND tst_alignment)
target_include_directories(tst_alignment PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_alignment PRIVATE Qt::Test)

# branchlayout.h is header-only: which symbols make up a branch, and where
# straightening and spreading put them, tested without a scene.
add_executable(tst_branchlayout tst_branchlayout.cpp)
add_test(NAME tst_branchlayout COMMAND tst_branchlayout)
target_include_directories(tst_branchlayout PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_branchlayout PRIVATE Qt::Test Qt::Gui)

# terminalnamecheck.h is header-only: the terminal name rule applied by the
# element editor on save and by --check-elements.
add_executable(tst_terminalnamecheck tst_terminalnamecheck.cpp)
add_test(NAME tst_terminalnamecheck COMMAND tst_terminalnamecheck)
target_include_directories(tst_terminalnamecheck PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_terminalnamecheck PRIVATE Qt::Test)

# symbolgridcheck.h is header-only: the grid rule of --check-elements --grid.
add_executable(tst_symbolgridcheck tst_symbolgridcheck.cpp)
add_test(NAME tst_symbolgridcheck COMMAND tst_symbolgridcheck)
target_include_directories(tst_symbolgridcheck PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_symbolgridcheck PRIVATE Qt::Test)

# symbolscale.h is header-only: which factors the element editor offers
# for scaling an element without taking its terminals off the grid.
add_executable(tst_symbolscale tst_symbolscale.cpp)
add_test(NAME tst_symbolscale COMMAND tst_symbolscale)
target_include_directories(tst_symbolscale PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_symbolscale PRIVATE Qt::Test)

# genericdevice.cpp is pure: the generic device wizard's layout, pattern
# lines, groups and pin numbers, and the symbol it writes.
add_executable(tst_genericdevice tst_genericdevice.cpp
  ${QET_DIR}/sources/genericdevice/genericdevice.cpp)
add_test(NAME tst_genericdevice COMMAND tst_genericdevice)
set_tests_properties(tst_genericdevice PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_genericdevice PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_genericdevice PRIVATE Qt::Test Qt::Gui Qt::Xml)
target_compile_definitions(tst_genericdevice PRIVATE
  "QET_FONTS_DIR=\"${QET_DIR}/fonts\"")

# configprofile.h is header-only: which settings a saved configuration
# profile carries, and how loading one replaces the live settings.
# borderproperties.cpp: the real writer of the folio size defaults, to check
# that what it writes falls in the part for new projects.
add_executable(tst_configprofile tst_configprofile.cpp
  ${QET_DIR}/sources/borderproperties.cpp)
add_test(NAME tst_configprofile COMMAND tst_configprofile)
target_include_directories(tst_configprofile PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_configprofile PRIVATE Qt::Test Qt::Gui Qt::Xml)

# itemgroups.cpp keeps group membership and the selection rule apart from
# Diagram, so it is tested here on a plain scene of rectangles.
add_executable(tst_itemgroups tst_itemgroups.cpp ${QET_DIR}/sources/itemgroups.cpp)
add_test(NAME tst_itemgroups COMMAND tst_itemgroups)
target_include_directories(tst_itemgroups PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_itemgroups PRIVATE Qt::Test Qt::Widgets Qt::Xml)

# shownkinds.cpp keeps View > Show (bugtracker #301) apart from the item
# classes, so it is tested here on a plain scene of rectangles.
add_executable(tst_shownkinds tst_shownkinds.cpp ${QET_DIR}/sources/shownkinds.cpp)
add_test(NAME tst_shownkinds COMMAND tst_shownkinds)
set_tests_properties(tst_shownkinds PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_shownkinds PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_shownkinds PRIVATE Qt::Test Qt::Widgets)

# textanchor.h is header-only: the point of a text chosen by its alignment,
# shown as Position X/Y in the text properties (#1155).
add_executable(tst_textanchor tst_textanchor.cpp)
add_test(NAME tst_textanchor COMMAND tst_textanchor)
set_tests_properties(tst_textanchor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_textanchor PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_textanchor PRIVATE Qt::Test Qt::Widgets)

# printdrawing.h is header-only: a folio printed or exported to SVG fits
# its page on a 96 dpi screen and on a 72 dpi one, as on macOS (#1977).
add_executable(tst_printdrawing tst_printdrawing.cpp)
foreach(dpi 96 72)
  add_test(NAME tst_printdrawing_${dpi}dpi COMMAND tst_printdrawing)
  set_tests_properties(tst_printdrawing_${dpi}dpi PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FONT_DPI=${dpi}")
endforeach()
target_include_directories(tst_printdrawing PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_printdrawing PRIVATE Qt::Test Qt::Widgets Qt::Svg)

# Shared handle geometry and picking, including fractional sizes.
add_executable(tst_handlersize tst_handlersize.cpp
  ${QET_DIR}/sources/QetGraphicsItemModeler/qetgraphicshandleritem.cpp)
add_test(NAME tst_handlersize COMMAND tst_handlersize)
set_tests_properties(tst_handlersize PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_handlersize PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_handlersize PRIVATE Qt::Test Qt::Widgets)

# The Add menus draw no radio button in front of their
# tools; the toolbar buttons still show the tool in use.
add_executable(tst_toolmenu tst_toolmenu.cpp)
add_test(NAME tst_toolmenu COMMAND tst_toolmenu)
set_tests_properties(tst_toolmenu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_toolmenu PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_toolmenu PRIVATE Qt::Test Qt::Widgets)

# Tests that need the application around the class they test -- a folio,
# its view, the editor window and its actions -- link the application's own
# code (the qelectrotech_objects library) and run a real QETApp offscreen,
# with settings and folders of their own (qetapptest.h).
function(qet_add_app_test name)
  add_executable(${name} ${ARGN} qetapptest.h)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  target_include_directories(${name} PRIVATE ${QET_DIR}/sources)
  target_link_libraries(${name} PRIVATE qelectrotech_objects Qt::Test)
endfunction()

# Like qet_add_app_test(), for several test classes in one program: each
# program linking the whole application is hundreds of MB in a Debug build.
# ctest runs each class on its own, named as its file, in a process of its
# own: <suite> <class> [QTest arguments].
function(qet_add_app_test_suite suite)
  set(sources qetapptestsuite.cpp qetapptest.h)
  foreach(name ${ARGN})
    list(APPEND sources ${name}.cpp)
  endforeach()
  add_executable(${suite} ${sources})
  target_compile_definitions(${suite} PRIVATE QET_APP_TEST_SUITE)
  target_include_directories(${suite} PRIVATE ${QET_DIR}/sources)
  target_link_libraries(${suite} PRIVATE qelectrotech_objects Qt::Test)
  foreach(name ${ARGN})
    add_test(NAME ${name} COMMAND ${suite} ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endforeach()
endfunction()

# The Connections toolbar: a button per symbol on the wires, a click
# places it, and the symbol of a button can be changed.
qet_add_app_test(tst_connectionsymbols tst_connectionsymbols.cpp)

# Where symbols overlap, a click takes the one whose drawing is nearest.
qet_add_app_test(tst_picknearestsymbol tst_picknearestsymbol.cpp)

# The hash of a .qet just saved, by which a change from outside is noticed.
qet_add_app_test(tst_savedfilehash tst_savedfilehash.cpp)

# The Align toolbar: a button for every command of Edit > Align.
qet_add_app_test(tst_aligntoolbar tst_aligntoolbar.cpp)

# The junction element type: the connection symbol on a wire, which is never
# numbered and never a terminal (#1500).
qet_add_app_test(tst_junctiontype tst_junctiontype.cpp)
target_compile_definitions(tst_connectionsymbols PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")
# Connectivity-aware duplicate labels and clickable occurrences, through the
# real application.
qet_add_app_test(tst_duplicatelabels tst_duplicatelabels.cpp)
target_compile_definitions(tst_duplicatelabels PRIVATE
  QET_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/lang")
add_dependencies(tst_duplicatelabels qelectrotech_lrelease)
# Copying a folio whose numbering counts per folio ("Zahlenformat 1 - Seite"):
# the copy is numbered from its own folio, starting at 1 like the page it was
# made from, and that folio's counter reads the numbers it has handed out.
qet_add_app_test(tst_folioautonumcopy tst_folioautonumcopy.cpp)
# Numbering the folios from the project properties: shown everywhere at once,
# the same numbers when applied again, taken back by one undo.
qet_add_app_test(tst_folionumbering tst_folionumbering.cpp)
# Copying a folio, a plant or a selection with a table on it: the copy is a
# table of its own, and the one it was made of keeps its list.
qet_add_app_test(tst_copiedtables tst_copiedtables.cpp)
# A folio's group and sub-group: named, or its plant and location; title
# block variables, kept by .qet and .qetdb, absent from older files.
qet_add_app_test(tst_foliogroup tst_foliogroup.cpp)
qet_add_app_test(tst_groupscale tst_groupscale.cpp)
qet_add_app_test(tst_drawingstandard tst_drawingstandard.cpp)
target_compile_definitions(tst_drawingstandard PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# Moving the corner the cells are counted from rewrites the cells in the
# project database, of the folios not built yet too (lazy folios).
qet_add_app_test(tst_projectorigincells tst_projectorigincells.cpp)
target_compile_definitions(tst_projectorigincells PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# A project drawn to scale (docs/mm-scale.md), one program:
# tst_mmscale, step 1: the scale and module M of the project;
# tst_mmscaleprint, step 3: print and --export-pdf to scale;
# tst_mmscalelines, step 5: line widths in mm;
# tst_mmscaletext, step 6: text heights in mm;
# tst_mmscaledimension, step 7: dimensions at 4 px per mm;
# tst_clearancecheck, step 8: IEC 61082-1 clearance checks in the project check;
# tst_dxfmm: the DXF in mm.
qet_add_app_test_suite(tst_mmscalesuite
  tst_mmscale tst_mmscaleprint tst_mmscalelines tst_mmscaletext
  tst_mmscaledimension tst_clearancecheck tst_dxfmm)
add_dependencies(tst_mmscalesuite qelectrotech)
target_compile_definitions(tst_mmscalesuite PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")
# tst_contactdirection: IEC 61082-1 7.4.4.4, contacts operating left to right
# or upwards: the Contact direction check and Space while placing.
qet_add_app_test(tst_contactdirection tst_contactdirection.cpp)
# Sheet shape widths in mm with the ISO 128-20 presets in a project drawn
# to scale; px as before otherwise (discussion #1971, row 5.10).
qet_add_app_test(tst_shapewidthmm tst_shapewidthmm.cpp)
# Shape properties dialog (non-live-edit mode): geometry (width/height/length/angle)
# and closed-polygon state apply cleanly and support undo.
qet_add_app_test(tst_shapepropertiesdialog tst_shapepropertiesdialog.cpp)
# Issue #2169: the symbol editor's tape measure in mm at the project's
# scale, 2 px/mm otherwise, with the decimal separator of the language.
qet_add_app_test(tst_elementmeasure tst_elementmeasure.cpp)
# Issue #2169 stage 1: symbol editor fields in mm by setting, stored in px.
qet_add_app_test(tst_lengthspinbox tst_lengthspinbox.cpp)
# Symbol line weights at the ISO 128-20 widths in mm in a project drawn to
# scale; 1, 2 and 5 px otherwise (discussion #1971, row 5.10).
qet_add_app_test(tst_symbolweightsmm tst_symbolweightsmm.cpp)
# The project check "Line widths": wire and sheet shape widths against the
# series of ISO 128-20, in a project drawn to scale (discussion #1971, row 5.10).
qet_add_app_test(tst_linewidthcheck tst_linewidthcheck.cpp)
# tst_designationside: IEC 61082-1 7.1.6.1, the designation left of or above
# its symbol: the Designation side check and the placing setting.
qet_add_app_test(tst_designationside tst_designationside.cpp)
# Project templates (#852, #1878 B13): a new project from a .qet template
# has its folios, title block, paper size, numbering and drawing standard.
qet_add_app_test(tst_projecttemplates tst_projecttemplates.cpp)
target_compile_definitions(tst_projecttemplates PRIVATE
  QET_TEMPLATES_DIR="${QET_DIR}/templates")
qet_add_app_test(tst_documentkind tst_documentkind.cpp)
# ISO 7200 document fields in Project properties (IEC-61082-GAPS-PLAN G1)
qet_add_app_test(tst_iso7200fields tst_iso7200fields.cpp)
qet_add_app_test(tst_revisionlist tst_revisionlist.cpp)
qet_add_app_test(tst_revisionfolios tst_revisionfolios.cpp)
qet_add_app_test(tst_revisionautomark tst_revisionautomark.cpp)
qet_add_app_test(tst_revisionlock tst_revisionlock.cpp)
qet_add_app_test(tst_revisionusermarks tst_revisionusermarks.cpp)
# The device, wiring, PLC and signal lists as tables on a folio (#1878 B9-B11)
qet_add_app_test(tst_listtables tst_listtables.cpp)
# Redoing no work: a text is not written again unchanged, and a clean or
# dirty turn of the undo stack is not a project information change.
qet_add_app_test(tst_textrefresh tst_textrefresh.cpp)
# The project panel lists folios as a tree by folio group and sub-group
# (#1878 C9); a level shows only where it splits the folios.
qet_add_app_test(tst_foliotree tst_foliotree.cpp)
# "number format 1 - Plant": a conductor numbering part counting each plant
# (=) on its own; counts kept by .qet and .qetdb.
qet_add_app_test(tst_plantcounter tst_plantcounter.cpp)
# Wires or symbols numbered in one step (automatic connection, "insert
# n x") each take a number; the counter goes on by as many; one undo.
qet_add_app_test(tst_autonumonestep tst_autonumonestep.cpp)

# A symbol put on a numbered wire: the numbers of the two sides, by the
# setting; the question and its remembered answer; one undo.
qet_add_app_test(tst_splitwirenumbers tst_splitwirenumbers.cpp)
# Renumber conductors: one number per potential, folio then top-left order,
# frozen and unchosen kept, plant counters, one undo step.
qet_add_app_test(tst_renumberwires tst_renumberwires.cpp)
# A wire numbering counting per folio: each folio goes on from its own last
# number after another one was looked at, and symbols count apart.
qet_add_app_test(tst_wirefoliocounter tst_wirefoliocounter.cpp)
# Wires a folio could not join to a terminal and kept (F127, F128): taken
# out of the folio by the Clean project option, given back by undo.
qet_add_app_test(tst_unreconnectedwires tst_unreconnectedwires.cpp)
# The same, for wires whose ends cannot be read: kept with no uuid at all,
# so that two of them are one uuid to the set of wire uuids.
qet_add_app_test(tst_unreadablewires tst_unreadablewires.cpp)
# Placing a macro: its labels and question-mark texts.
qet_add_app_test(tst_macrolabels tst_macrolabels.cpp)
# qet_plc_io: one row per PLC I/O entry, with the slave linked to it.
qet_add_app_test(tst_plcio tst_plcio.cpp)
# qet_plc_list: the SPS list, one row per channel of a PLC master, and
# its pages broken at the masters.
qet_add_app_test(tst_plclist tst_plclist.cpp)
# The sheet title of the "Add a table" dialog: its text on every sheet
# the table lands on, with the variables of the Content tab read from
# the first row of each of those sheets.
qet_add_app_test(tst_sheettitle tst_sheettitle.cpp)
# tst_plclinkundo: undo of a link gives back the PLC entry or contact group.
qet_add_app_test(tst_plclinkundo tst_plclinkundo.cpp)
# tst_plclooseends: IEC 61082-1 7.4.7, PLC entries with no channel and channels with no card.
qet_add_app_test(tst_plclooseends tst_plclooseends.cpp)
# One address on several channels of the PLC cards.
qet_add_app_test(tst_plcaddresstwice tst_plcaddresstwice.cpp)
# Title block fields empty or not the same on every folio, and empty folios.
qet_add_app_test(tst_titleblockcheck tst_titleblockcheck.cpp)
target_compile_definitions(tst_titleblockcheck PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# tst_plcchannelplacement: IEC 61082-1 7.4.7, Project > Place a PLC channel...
qet_add_app_test(tst_plcchannelplacement tst_plcchannelplacement.cpp)
qet_add_app_test(tst_plccrossref tst_plccrossref.cpp)
# tst_typedtextalignment: a text typed in on the folio keeps its alignment point (#2275).
qet_add_app_test(tst_typedtextalignment tst_typedtextalignment.cpp)
# tst_plctablelinks: what a PLC card's table leads to, clicked or in a PDF (#2286).
qet_add_app_test(tst_plctablelinks tst_plctablelinks.cpp)
# Device types: parts and their ways to be drawn, kept by .qet, .qetdb and
# the user's library of .qetdt files.
qet_add_app_test(tst_devicetype tst_devicetype.cpp)
# Is a device drawn the way its type says: parts not drawn, symbols beyond.
qet_add_app_test(tst_devicetypecheck tst_devicetypecheck.cpp)
# The Device Navigator lists a device's free parts and places them
qet_add_app_test(tst_devicenavigatorparts tst_devicenavigatorparts.cpp)
qet_add_app_test(tst_placepartsafterhead tst_placepartsafterhead.cpp)
# Project > Device types: the list of types and the editor of one
qet_add_app_test(tst_devicetypeeditor tst_devicetypeeditor.cpp)
# A contact linked to a device with a type takes a free part of the type
qet_add_app_test(tst_devicetypelink tst_devicetypelink.cpp)
# Linking a contact by typing the ID of its device
qet_add_app_test(tst_devicebyid tst_devicebyid.cpp)
# Contacts waiting for the device of their ID
qet_add_app_test(tst_waitingcontacts tst_waitingcontacts.cpp)
# Asking which device type a master placed is
qet_add_app_test(tst_devicetypechooser tst_devicetypechooser.cpp)
# The label and the part asked when a symbol is placed
qet_add_app_test(tst_placelabelpart tst_placelabelpart.cpp)
# Finding a part by the words typed: exact, prefix, inside, rough, wildcard.
qet_add_app_test(tst_partsearch tst_partsearch.cpp)
# The Find part window: faceted filters, chips, reset, empty state, categories.
qet_add_app_test(tst_findpart tst_findpart.cpp)
# Giving a device another device type, its contacts carried over
qet_add_app_test(tst_devicetypechange tst_devicetypechange.cpp)
# The device types listed, full and brief; contacts without their device
qet_add_app_test(tst_devicetypelist tst_devicetypelist.cpp)
# Giving a placed symbol the terminals of a part of its device type.
qet_add_app_test(tst_devicetypeassign tst_devicetypeassign.cpp)
# Part data: unit price, labour time and size, kept by .qet and .qetdb,
# columns of the parts list; every field the export offers is a column.
qet_add_app_test(tst_partdata tst_partdata.cpp)
# Axis lock and original position snap during paste placement.
qet_add_app_test(tst_pasteaxislock tst_pasteaxislock.cpp)
# A copy carried under the cursor shows what will land: the erased label
# is erased already (issue #2122).
qet_add_app_test(tst_pastepreviewlabels tst_pastepreviewlabels.cpp)
# Cut and paste keeps the label and the links (discussion #1174).
qet_add_app_test(tst_cutpastelinks tst_cutpastelinks.cpp)
# A paste still on the mouse goes on to the folio shown (after #2260).
qet_add_app_test(tst_pastetabchange tst_pastetabchange.cpp)
target_compile_definitions(tst_pastetabchange PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# A paste leaves the originals alone when their folio is not built yet.
qet_add_app_test(tst_pasteunbuiltsource tst_pasteunbuiltsource.cpp)
target_compile_definitions(tst_pasteunbuiltsource PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# Split-view materials list dialog with inline editing and creation.
qet_add_app_test(tst_materiallistedit tst_materiallistedit.cpp)
# Several materials lists searched together, only the user's own written to.
qet_add_app_test(tst_materialotherlists tst_materialotherlists.cpp)
qet_add_app_test(tst_partplacement tst_partplacement.cpp)
# The picture of a device for a cabinet layout, on its symbol, and its
# picker in the symbol editor.
qet_add_app_test(tst_layoutreference tst_layoutreference.cpp)
target_link_libraries(tst_layoutreference PRIVATE Qt::Svg)
# Layers of the free drawing: kept, shown and hidden.
qet_add_app_test(tst_drawinglayers tst_drawinglayers.cpp)
# Saying once the device type of a part of the material list.
qet_add_app_test(tst_parttypes tst_parttypes.cpp)
# The project's lists: on screen, per place, to CSV and PDF.
qet_add_app_test(tst_projectreports tst_projectreports.cpp)
# Suggesting the project's plants and locations while one is typed.
qet_add_app_test(tst_placesuggestions tst_placesuggestions.cpp)

# Renaming a plant or a location in the whole project, in one undo step.
qet_add_app_test(tst_placerename tst_placerename.cpp)
# Copying a plant with its folios under a new name, in one undo step.
qet_add_app_test(tst_placecopy tst_placecopy.cpp)
# A read-only project builds its lazy folios whole: shown, exported, written out.
qet_add_app_test(tst_readonlyfolios tst_readonlyfolios.cpp)
target_compile_definitions(tst_readonlyfolios PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# A double click on a cross-reference goes to the symbol it names.
qet_add_app_test(tst_crossreferencejump tst_crossreferencejump.cpp)
target_compile_definitions(tst_crossreferencejump PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# The link tab lists are filled without building folios (#1842).
qet_add_app_test(tst_linklists tst_linklists.cpp)
target_compile_definitions(tst_linklists PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# IEC 81346 plant/location: an element takes its folio's, %{structure_id} composes them.
qet_add_app_test(tst_structureid tst_structureid.cpp)
# What a symbol's label field shows: the label, or its designation (#1878 C5).
qet_add_app_test(tst_designationdisplay tst_designationdisplay.cpp)
# BorderTitleBlock::convertPosition() and cellRect(): the column and row of a
# point with a header hidden, with the drawn-headers setting off and on.
qet_add_app_test(tst_convertposition tst_convertposition.cpp)
qet_add_app_test(tst_stripplacefrombox tst_stripplacefrombox.cpp)
# A terminal's label and the strip it is in stay the same, with the setting.
qet_add_app_test(tst_terminallabelstrip tst_terminallabelstrip.cpp)
# What is copied gets the next free labels and wire numbers, with the setting.
qet_add_app_test(tst_copiedids tst_copiedids.cpp)
# Devices numbered again by their labels, with no numbering scheme.
qet_add_app_test(tst_devicerenumber tst_devicerenumber.cpp)
# A symbol placed on a wire turns to it, and a wire drawn over a symbol is
# cut by it, each with its setting.
qet_add_app_test(tst_symbolonwire tst_symbolonwire.cpp)
# What the terminal block manager offers with its own settings.
qet_add_app_test(tst_stripwindow tst_stripwindow.cpp)
# An ID typed with a reserved sign is refused, with the setting.
qet_add_app_test(tst_reservedsigns tst_reservedsigns.cpp)
# A folio deleted from the project takes its terminals out of their strips.
qet_add_app_test(tst_folioremovalstrips tst_folioremovalstrips.cpp)
qet_add_app_test(tst_outsidebox tst_outsidebox.cpp)
# qet_device_list: one row per reference designation, a contact with its coil.
qet_add_app_test(tst_devicelist tst_devicelist.cpp)
# qet_terminals: one row per terminal of a strip, in the strip's order.
qet_add_app_test(tst_terminallist tst_terminallist.cpp)
# the terminal list as a table on a folio: its rows read the strips the
# way the terminal strip manager does, its pages break at the strips and
# its CSV export writes the columns it is asked for
qet_add_app_test(tst_terminallisttable tst_terminallisttable.cpp)
# A script exports the terminal list as CSV: the bytes the diagram
# editor's export action writes, BOM, header line, a bad path refused.
qet_add_app_test(tst_exportterminallist tst_exportterminallist.cpp)
# A script writes a query's rows as CSV: the read-only SQL qet.query()
# takes, the format every CSV export writes, a write statement refused.
qet_add_app_test(tst_exportquery tst_exportquery.cpp)
# qet_cables: one row per cable, in its own place or its first folio's (tst_cablelist, above).
# The labels file behind a symbol's prefix is read once, and again only when it changes.
qet_add_app_test(tst_labelsfilecache tst_labelsfilecache.cpp)
# The drawing does not move on screen when a dock beside the folio is
# widened, narrowed or folded.
qet_add_app_test(tst_diagramviewresize tst_diagramviewresize.cpp)
# The medium of a terminal (electrical, pipe, signal): read, written
# only when not electrical, kept by a placed element and by the project.
qet_add_app_test(tst_terminalmedium tst_terminalmedium.cpp)
# The medium of a conductor (electrical, pipe, signal): taken from the
# terminal it starts from, kept, saved only when not electrical; only an
# electrical one has a potential and a wire number.
qet_add_app_test(tst_conductormedium tst_conductormedium.cpp)
# The functions made for wires leave a pipe and a signal line alone: numbers,
# lists and exports, cables, bridges, strips, search and replace, checks.
qet_add_app_test(tst_mediumguards tst_mediumguards.cpp)
add_dependencies(tst_mediumguards qelectrotech)
target_compile_definitions(tst_mediumguards PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")
# The prefix dialog names the folders the way the collection panel does (#1802).
qet_add_app_test(tst_prefixdialogtitles tst_prefixdialogtitles.cpp)
# The prefix dialog also edits the company collection, and shows where the
# user collection's prefix wins over it (#1918).
qet_add_app_test(tst_companyprefixes tst_companyprefixes.cpp)
# A quick second click on the same spot reaches the shape tools as a
# double-click: it must still start the next line, rectangle or ellipse.
qet_add_app_test(tst_shapequickclick tst_shapequickclick.cpp)
qet_add_app_test(tst_shieldtool tst_shieldtool.cpp)
# While a tool runs, a double-click it does not use reaches it as a click
# and never opens the properties of the item under the cursor.
qet_add_app_test(tst_tooldoubleclick tst_tooldoubleclick.cpp)
# The symbol editor's text and dynamic text field editors have a colour
# button, with KDE Frameworks and without them.
qet_add_app_test(tst_textcolourbutton tst_textcolourbutton.cpp)
# A conductor's colour and section at a slanted stroke across it.
qet_add_app_test(tst_conductordefinitionmark tst_conductordefinitionmark.cpp)
target_compile_definitions(tst_conductordefinitionmark PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")
# Two different symbols carrying the same uuid (one copied from the other and
# redrawn) each keep their own drawing (#1789).
qet_add_app_test(tst_symbolpicturecache tst_symbolpicturecache.cpp)
# What a terminal strip says about the wires which end at it, and how
# long the stub it draws above itself has to be for it.
qet_add_app_test(tst_stripwires tst_stripwires.cpp)
# The cross-references and the header of a terminal strip plan, shrunk
# until they fit when the user wants it.
qet_add_app_test(tst_stripplantexts tst_stripplantexts.cpp)
# How the terminal plans write their cross-references: a label set for the
# project, as before without one.
qet_add_app_test(tst_terminalplanxref tst_terminalplanxref.cpp)
# The clamping point of each wire of a terminal block (issue #2136): the
# manager and terminal list columns, and the plans' setting, off by default.
qet_add_app_test(tst_terminalclamping tst_terminalclamping.cpp)
qet_add_app_test(tst_terminaljoin tst_terminaljoin.cpp)
# The internal and the external side of a terminal, a project option off by
# default: the Side column, the terminal list and both plans.
qet_add_app_test(tst_terminalsides tst_terminalsides.cpp)
# The options a new project starts with, chosen in Configure QElectroTech >
# New project > Options (discussion #2351).
qet_add_app_test(tst_newprojectdefaults tst_newprojectdefaults.cpp)
# Settings > Workflow: saved settings change what they hold, and are undone.
qet_add_app_test(tst_workflowpresets tst_workflowpresets.cpp)
qet_add_app_test(tst_jointerminaldialog tst_jointerminaldialog.cpp)
# A copy of a conductor definition keeps the point its right-aligned texts
# stand on, as a copy of a folio report does.
qet_add_app_test(tst_conductordefcopy tst_conductordefcopy.cpp)
# A wire shaped by hand is saved with its shape after moving a symbol to the
# other side, shaping it there and undoing both.
qet_add_app_test(tst_shapedwireundo tst_shapedwireundo.cpp)
# The projects of the last session are opened again at start, and the
# ones open when the editor closes are kept for the next start.
qet_add_app_test(tst_autoconnecthand tst_autoconnecthand.cpp)
# Automatic connections: only a symbol's frame stops a wire, not the pixel
# of line width around its drawing.
qet_add_app_test(tst_autoconnectframe tst_autoconnectframe.cpp)
# A T-junction shown as a dot: drawn, saved and undone.
qet_add_app_test(tst_junctiondot tst_junctiondot.cpp)
qet_add_app_test(tst_reopenprojects tst_reopenprojects.cpp)
target_compile_definitions(tst_reopenprojects PRIVATE
  QET_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/folio_freeze_flags.qet")

# Space on a picture turns its own transform, which the file saves (#1413),
# alone and with a group.
# Closing a project takes its symbols down with them: their terminals say
# "a wire left" on the way out, and what a symbol shows of its wire must not
# be filled while its texts are being deleted -- which took the whole
# application down with a real drawing.
qet_add_app_test(tst_symbolteardown tst_symbolteardown.cpp)

# A symbol which cannot be built leaves no dangling pending element
# behind in the placing tool, and a symbol goes down without warnings.
qet_add_app_test(tst_brokenelementplacement tst_brokenelementplacement.cpp)

qet_add_app_test(tst_rotateselectionimage tst_rotateselectionimage.cpp)

# Editing the information of several elements at once (#1439): kept, set
# and cleared fields, restore and reset, one undo step, the selection
# panel's editor and the Edit action.
qet_add_app_test(tst_multielementinfo tst_multielementinfo.cpp)
target_compile_definitions(tst_multielementinfo PRIVATE
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

qet_add_app_test(tst_elementarticleswidget tst_elementarticleswidget.cpp)
target_compile_definitions(tst_elementarticleswidget PRIVATE
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# An elements collection item set up after the application object is gone.
qet_add_app_test(tst_collectionitemafterquit tst_collectionitemafterquit.cpp)

# The model stops its loading threads when the application quits (#1689).
qet_add_app_test(tst_collectionmodelquit tst_collectionmodelquit.cpp)
target_compile_definitions(tst_collectionmodelquit PRIVATE
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")
# The dialog that picks a symbol from the collections has a search field.
qet_add_app_test(tst_elementdialogsearch tst_elementdialogsearch.cpp)
# The first call of QETApp::langFromSetting() can come from several of the
# collection's loading threads at once.
qet_add_app_test(tst_langfromsettingthreads tst_langfromsettingthreads.cpp)

# Accepting the settings dialog writes qet-assistant.json with the
# collection paths just chosen, not the ones they replace.
qet_add_app_test(tst_assistantinfopaths tst_assistantinfopaths.cpp)

# Formatting the text of several title block cells at once: only what is
# checked changes, one undo step, saved with the cell and drawn.
qet_add_app_test(tst_titleblockbulkformat tst_titleblockbulkformat.cpp)

# A title block cell can wrap a long text instead of shrinking it (#2347).
qet_add_app_test(tst_titleblockwrap tst_titleblockwrap.cpp)

# %T in a report or cross reference formula is the target folio's title.
qet_add_app_test(tst_reportfoliotitle tst_reportfoliotitle.cpp)
qet_add_app_test(tst_reportendpoint tst_reportendpoint.cpp)

# %sf and %sF leave the folio out of a cross reference to the same sheet
# ("/.B2", IEC 61082-1 5.8), and the IEC drawing standard gives the cross
# references and folio reports still at their defaults the labels /3.B2.
qet_add_app_test(tst_xrefsamefolio tst_xrefsamefolio.cpp)

# The short-form variables a formula picker lists are the ones
# AssignVariables works out, each listed where it works.
qet_add_app_test(tst_formulavariables tst_formulavariables.cpp)

# IEC 61082-1 (7.1.3.5): the IEC drawing standard puts the text of new
# wires above a horizontal wire and to the left of a vertical one.
qet_add_app_test(tst_wiretextside tst_wiretextside.cpp)

# A box in the project properties moves the texts of the existing wires
# to the IEC side too, in one step that can be undone.
qet_add_app_test(tst_wiretextexisting tst_wiretextexisting.cpp)

# "Keep wire texts off other wires": a wire text placed automatically that
# would cross another wire slides along its own wire (IEC 61082-1 7.1.3.5).
qet_add_app_test(tst_wiretextclear tst_wiretextclear.cpp)

# The cable cells of a terminal strip are worked out from the cables of
# the project: wired shows the cable and its core read only, unwired keeps
# what was typed in, and nothing stale is written into the element.
qet_add_app_test(tst_terminalcableauto tst_terminalcableauto.cpp)

# A terminal's label is drawn whole in one field, or split into its label
# and its terminal number: in their own fields when the symbol carries a
# field for the number, one under the other when it does not. Only the
# drawing changes; the stored label, the numbering and the exports keep
# the whole label.
qet_add_app_test(tst_terminallabeldisplay tst_terminallabeldisplay.cpp)
qet_add_app_test(tst_terminalconductortext tst_terminalconductortext.cpp)
# A terminal symbol shows the name, installation and location of the
# terminal strip it is assigned to (#2046).
qet_add_app_test(tst_terminalstriptext tst_terminalstriptext.cpp)

# A symbol's user-defined custom property (#642) can be shown on the
# drawing (discussion #561): picked as the information of a text, or
# typed as %{key} in a composite text, and both follow its value.
qet_add_app_test(tst_custominfotext tst_custominfotext.cpp)

# The text alignment and composite text dialogs open next to what opened
# them (issue #1952): under their cell of the Texts tab, under the Alignment
# buttons of the symbol editor, and inside the screen under the button. Two
# offscreen screens side by side, for the screen under the button.
qet_add_app_test(tst_dialogplacement tst_dialogplacement.cpp)
set(two_screens "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/two_screens.json")
set_tests_properties(tst_dialogplacement PROPERTIES ENVIRONMENT
  "QT_QPA_PLATFORM=offscreen:configfile=${two_screens}")

# The text alignment dialog applies a point as soon as it is picked (#1973).
# The composite text dialog of the Texts tab saves its text only with OK
# (#1979).
qet_add_app_test(tst_textdialogs tst_textdialogs.cpp)

# The list of information a text can show is longer than a screen: the
# combo boxes that show it open a plain list 20 rows high under the box,
# not over the box where on Linux its first entries could be off the
# screen (#2061).
qet_add_app_test(tst_infocombopopup tst_infocombopopup.cpp)

# A symbol can define its own custom properties (discussion #561): every
# placed copy has them, filled in or not, an empty one adds nothing to
# the saved project, and a typed name becomes a key every version opens.
qet_add_app_test(tst_symbolcustominfo tst_symbolcustominfo.cpp)

# A PLC contact draws its master's BMK: the master's label comes from its
# numbering formula, which holds the page number, so a folio moved to
# another place changes it -- the contact shows the new label at once, the
# way a contact of a coil shows the coil's.
qet_add_app_test(tst_plcslavelabel tst_plcslavelabel.cpp)

# The label of a symbol is kept twice, as the formula it is made from and
# as the string that formula gave: a sheet renumbered changed what the
# drawing showed while the stored copy -- which the file and the lists
# read -- kept the label the sheet had then.
qet_add_app_test(tst_storedlabel tst_storedlabel.cpp)

# Deleting a folio and then linking one of its symbols to another symbol:
# undo twice brings the folio back and the symbol with the partner it had
# before, which it used to lose entirely.
qet_add_app_test(tst_linkundoafterfolioremoval tst_linkundoafterfolioremoval.cpp)
target_compile_definitions(tst_linkundoafterfolioremoval PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")

# The bridge drawn over terminals: what a bridge holds (colour, how many
# terminals it may take, its sections), which terminals a line about to be
# drawn crosses, and which parallel track a new bridge takes at them --
# the first free one, side by side with the bridges already there.
qet_add_app_test(tst_bridgetool tst_bridgetool.cpp)
qet_add_app_test(tst_bridgepotential tst_bridgepotential.cpp)

# Escape during a picture's resize, rotate or pivot drag puts it back, keeps
# it selected and records no undo step (#1414); the key goes to the view.
qet_add_app_test(tst_imagehandleescape tst_imagehandleescape.cpp)

# "Remember the last folder a picture or a PDF was picked from" (a setting,
# off by default): off, the dialog starts in the pictures or the documents
# folder as it always did; on, where the last file was picked from, the two
# folders kept apart, and the standard folder back when that one is gone.
qet_add_app_test(tst_importdirs tst_importdirs.cpp)

# The zoom step (a setting, off by default): zooming goes by a fixed number
# of percent, also from between two steps and from a smooth mouse wheel.
qet_add_app_test(tst_zoomstep tst_zoomstep.cpp)

# The mouse wheel zooms the symbol editor in proportion to the wheel delta,
# as on the folio: one notch, and a smooth wheel's small turns add up.
qet_add_app_test(tst_wheelzoom tst_wheelzoom.cpp)

# A conductor between two terminals on the same point (symbols placed
# against each other) connects them but is not drawn nor clicked.
qet_add_app_test(tst_touchingconductor tst_touchingconductor.cpp)
# A symbol that draws beyond its frame is drawn whole, at every zoom: its
# bounding rect covers the drawing, not only the frame.
qet_add_app_test(tst_symboloutsideframe tst_symboloutsideframe.cpp)
qet_add_app_test(tst_updateelements tst_updateelements.cpp)
# Update elements from the collections, with the setting on: a symbol whose
# insertion point moved is moved back, its terminals and conductors kept.
qet_add_app_test(tst_updatefollowsorigin tst_updatefollowsorigin.cpp)
# Editing a placed element: redrawn on save; optionally found and edited
# in the collection it was taken from, which updates the open projects.
qet_add_app_test(tst_editcollectionsource tst_editcollectionsource.cpp)
# The terminal block manager: the independent terminals, folding the
# tree, sorting their table, OK.
qet_add_app_test(tst_terminalstripmanager tst_terminalstripmanager.cpp)
qet_add_app_test(tst_selectionrectangle tst_selectionrectangle.cpp)
# The selection filter (status bar): what a click, a selection rectangle
# and Select All pick; a click goes through what is left out.
qet_add_app_test(tst_selectionfilter tst_selectionfilter.cpp)
# The arrow keys: the crosshair on the leftmost selected symbol's terminal
# or a text's middle; the folio's grid step when set so.
qet_add_app_test(tst_keyboardmovereference tst_keyboardmovereference.cpp)
# "Pointer on the grid only while placing": off by default, the grid as before.
qet_add_app_test(tst_pointerfreeunlessplacing tst_pointerfreeunlessplacing.cpp)
qet_add_app_test(tst_tidyeditmenu tst_tidyeditmenu.cpp)
# Edit > Replace the symbols: place, label and wires kept, one undo step.
qet_add_app_test(tst_replacesymbols tst_replacesymbols.cpp)
# The names of a symbol's terminals and how they are drawn belong to the
# copy they are set on: three copies of one symbol read differently, the
# definition keeps its own values, and taking the values back shows them
qet_add_app_test(tst_terminallabels tst_terminallabels.cpp)
# Edit > Select the same symbols: the folio's symbols drawn from the
# definition of a selected one, the rest deselected.
qet_add_app_test(tst_selectsamesymbols tst_selectsamesymbols.cpp)
# Duplicate repeating the move of the copy (a setting), and Ctrl+Shift+D
qet_add_app_test(tst_duplicaterepeatmove tst_duplicaterepeatmove.cpp)
qet_add_app_test(tst_terminalcolor tst_terminalcolor.cpp)
# A symbol whose definition says it takes the color of its conductors is
# drawn in it: the checkbox of the element editor, off by default.
qet_add_app_test(tst_symbolconductorcolor tst_symbolconductorcolor.cpp)
# The corner radius of the frame around a selected symbol: 10 as before,
# 0 square.
qet_add_app_test(tst_selectionframeradius tst_selectionframeradius.cpp)
# Selected symbols framed clearly in the highlight colour, a setting.
qet_add_app_test(tst_strongselection tst_strongselection.cpp)
# Ctrl drag copies, Duplicate on the mouse: two settings, off by default.
qet_add_app_test(tst_ctrldragcopy tst_ctrldragcopy.cpp)
# Text grid, "Snap the middle of the text": the middle of a dragged text on
# the grid instead of the corner of its frame; off by default.
qet_add_app_test(tst_textgridmiddle tst_textgridmiddle.cpp)

# The element editor's collections dock: an element dropped on the drawing
# pastes its parts, centred on the drop and on the grid; double-clicked, the
# user chooses where; a read-only element refuses the drag.
qet_add_app_test(tst_elementeditorcollection tst_elementeditorcollection.cpp)
# The symbol editor like the folio: frame on the grid around the origin,
# "Set the insertion point".
qet_add_app_test(tst_editorlikefolio tst_editorlikefolio.cpp)

# A folio's pictures, decoded in parallel, each come back with its own
# pixels and position; an <image> with no picture does not stop the others.
qet_add_app_test(tst_folioimageload tst_folioimageload.cpp)

# The Selection properties panel shrinks while the selection has nothing to
# edit (#1566) and gets back the height the user gave it (#1439).
qet_add_app_test(tst_selectionpanelheight tst_selectionpanelheight.cpp)

# The Auto numbering panel's Increment spin boxes get the width their style
# asks for; a fixed 55 px cut the number off on Windows (#1566).
qet_add_app_test(tst_autonumincrementwidth tst_autonumincrementwidth.cpp)
# An arrow beside the drawing folds the docks of its side away and back.
qet_add_app_test(tst_dockfold tst_dockfold.cpp)

# View > Snap to the grid switches every snap off and on, as Ctrl held does;
# View > Grid step sets a fine, medium or coarse step.
qet_add_app_test(tst_gridsnap tst_gridsnap.cpp)

# The docks of the right side could not be made narrower than about 310 px:
# the Assistant's check box text never wraps, the Auto numbering fields
# never shrink.
qet_add_app_test(tst_dockminwidth tst_dockminwidth.cpp)
# Without the setting "Narrow docks" (the default) they stay as before.
qet_add_app_test(tst_dockfitoff tst_dockfitoff.cpp)

# Opening a project before the elements panel's first reload() left its tree
# item detached, and selecting the item's first child crashed in QTreeModel
# (pre-existing since a82f6de23).
qet_add_app_test(tst_elementspanelprojectopen tst_elementspanelprojectopen.cpp)

# SVG export with smaller pictures (--svg-small-pictures, the export dialog's
# option): a picture drawn at a tenth of its size is stored at four times
# that, a small one whole; without the option every picture is whole.
qet_add_app_test(tst_svgsmallpictures tst_svgsmallpictures.cpp)
add_dependencies(tst_svgsmallpictures qelectrotech)
target_link_libraries(tst_svgsmallpictures PRIVATE Qt::Svg)
target_compile_definitions(tst_svgsmallpictures PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# TextResizeHandles: the corner handles that change the width of a text box,
# on a plain QGraphicsTextItem with the "textWidth" property QET texts have.
add_executable(
  tst_textresizehandles
  tst_textresizehandles.cpp
  ${QET_DIR}/sources/QetGraphicsItemModeler/qetgraphicshandleritem.cpp
  ${QET_DIR}/sources/QetGraphicsItemModeler/textresizehandles.cpp)
add_test(NAME tst_textresizehandles COMMAND tst_textresizehandles)
set_tests_properties(tst_textresizehandles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_textresizehandles PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_textresizehandles PRIVATE Qt::Test Qt::Widgets)

# A line's pivot follows its centre when one of its ends is dragged, as a
# rectangle's does; a pivot placed by hand stays.
qet_add_app_test(tst_linepivotresize tst_linepivotresize.cpp)

# A shape that was only moved saves its folio position in x1..y2, as 0.100
# did; only a rotated or skewed shape writes posX/posY (issue #1997).
qet_add_app_test(tst_shapesaveposition tst_shapesaveposition.cpp)

# The terminal strip sorts into the plan's own order -- folio by folio, then
# left to right -- instead of by label; the auto import and
# SortTerminalStripCommand share one comparator for it, so a strip the import
# creates cannot come out in another order than the sort it then pushes.
qet_add_app_test(tst_terminalstriporder tst_terminalstriporder.cpp)

# A terminal strip's kind (terminal strip, plug or socket): kept by the
# strip's xml, .qet, .qetz and .qetdb, told by qet_terminals, set by the editor.
qet_add_app_test(tst_terminalstripkind tst_terminalstripkind.cpp)

# A connector's device type: its pins are the type's parts of role terminal.
# The check of the device types reads the connector as one device (a pin the
# type lacks, a pin drawn twice, the free pins); strips are checked as before.
qet_add_app_test(tst_connectordevicetype tst_connectordevicetype.cpp)

# The plan of a connector as data: one row for each pin, the pins of its
# device type drawn nowhere as spare rows, given to the drawer as they are.
qet_add_app_test(tst_connectorpinplan tst_connectorpinplan.cpp)

# A connector drawn as a device (a head symbol with its pins): the same rows,
# read from the terminals of its symbols and their wires; offered in the
# dialog adding a plan, saved with the folio by the uuid of its head.
qet_add_app_test(tst_connectordeviceplan tst_connectordeviceplan.cpp)

# The break of a terminal strip: a strip wider than the width set in the
# project is placed as several drawings of a part of its terminals. The
# dialog placing one lists the parts, says which of them are already placed
# and can place them all at once, every part on a folio of its own.
qet_add_app_test(tst_terminalstripbreak tst_terminalstripbreak.cpp)

# The plans of terminal strips and the dimension lines of a folio are kept
# in a project saved as .qetdb: as they were, edited, removed or pasted.
qet_add_app_test(tst_qetdbdrawnplans tst_qetdbdrawnplans.cpp)
target_compile_definitions(tst_qetdbdrawnplans
  PRIVATE
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\"")

# An end stop after a terminal (issue #2136): the column of the terminal
# block manager, the saved choice, and the room the realistic plan gives it.
qet_add_app_test(tst_terminalendstop tst_terminalendstop.cpp)

# Deleting the symbol of a terminal a bridge of its terminal block
# joins: the bridge loses it and the undo brings both back. A terminal
# held by a level of a multi-level one is left to the strip editor.
qet_add_app_test(tst_deleteterminal tst_deleteterminal.cpp)

# What a wire which is no core of a cable is named by: what it reaches
# past the folio reports (cross-references) it runs into. The plan of a
# terminal strip and the lists both name a wire by it.
qet_add_app_test(tst_wiretargets tst_wiretargets.cpp)

# The strip graphic names where a cable goes at its far end -- Installation,
# Location and Label of the first piece its wires land on past the strip, in
# plan order, the same three fields the cable list computes for a target.
qet_add_app_test(tst_cabletarget tst_cabletarget.cpp)
qet_add_app_test(tst_cablelist tst_cablelist.cpp)
# Picking a cable from the cable type file brings its manufacturer and
# part number, and an empty cell keeps what was typed (#2002).
qet_add_app_test(tst_cabletypepick tst_cabletypepick.cpp)
# Cores given by colour and role (PE takes green-yellow) behind a setting,
# the check of a core on the wrong wire, spare cores, the standard cable
# numbering rule (#2043).
qet_add_app_test(tst_cablecoreroles tst_cablecoreroles.cpp)

# What a junction's chain says: how a stub beside the strip names the wire
# which ends on the junction, and where a cable list says each cable starts
# and ends, neither of them naming the junction itself (#1500).
qet_add_app_test(tst_junctionchain tst_junctionchain.cpp)
# A wire dropped on a terminal that already has a wire is made.
qet_add_app_test(tst_wireonusedterminal tst_wireonusedterminal.cpp)
# Only a terminal takes its clicks, not its name (bugtracker #349).
qet_add_app_test(tst_terminalnamehitarea tst_terminalnamehitarea.cpp)

# An undone step of a symbol and its wires, dropped later, deletes the
# wires without reading the symbol's deleted terminals.
qet_add_app_test(tst_undonewires tst_undonewires.cpp)

# Joining two potentials offers only the two potentials.
qet_add_app_test(tst_potentialchoices tst_potentialchoices.cpp)

# A double-click on the middle of a wire opens its properties.
qet_add_app_test(tst_wiredoubleclick tst_wiredoubleclick.cpp)

# Blocking a global overwrite: the checkbox of the conductor properties
# dialog marks one wire, which an edit of the whole potential leaves alone.
qet_add_app_test(tst_conductorblockoverwrite tst_conductorblockoverwrite.cpp)

# Copying a cable leaves the cable it was copied from whole.
qet_add_app_test(tst_cablecopy tst_cablecopy.cpp)

# A wire drawn across the line of an existing cable takes the core whose
# mark it stands under, without the cable being moved first.
qet_add_app_test(tst_cableorphan tst_cableorphan.cpp)

# The colors a project gives its cable texts and terminal strip labels.
qet_add_app_test(tst_textcolors tst_textcolors.cpp)

# The default font of one text of a cable, each of the five having one of its
# own on the "Texte" page; what an installation picked before they were set
# apart still reaches all five.
qet_add_app_test(tst_cabletextfont tst_cabletextfont.cpp)

# Adding a list table is one undo step.
qet_add_app_test(tst_tableundo tst_tableundo.cpp)

# What lies outside the sheet: named per folio, for the warning before
# printing and exporting; off with the setting.
qet_add_app_test(tst_outsidesheet tst_outsidesheet.cpp)

# Text field cursor badge and rich text editor font controls
qet_add_app_test(tst_textfieldcursorandfont tst_textfieldcursorandfont.cpp)

# legacyelementtypes.h is header-only: the rewrite of element type names in
# nomenclature queries saved before June 2022.
add_executable(tst_legacyelementtypes tst_legacyelementtypes.cpp)
add_test(NAME tst_legacyelementtypes COMMAND tst_legacyelementtypes)
target_include_directories(tst_legacyelementtypes PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_legacyelementtypes PRIVATE Qt::Test)

# The cable type catalogue is plain data (it reads and writes the CSV file
# holding the cable kinds), so it is compiled here on its own, together with
# the material file helpers it shares and the element information wording.
add_executable(
  tst_cabletypelist
  tst_cabletypelist.cpp
  ${QET_DIR}/sources/cablelist/cabletypelist.cpp
  ${QET_DIR}/sources/cablelist/cabletypelist.h
  ${QET_DIR}/sources/materiallist/materiallist.cpp
  ${QET_DIR}/sources/materiallist/materiallist.h
  ${QET_DIR}/sources/qetinformation.cpp
  ${QET_DIR}/sources/qetinformation.h)
add_test(NAME tst_cabletypelist COMMAND tst_cabletypelist)
target_include_directories(tst_cabletypelist PRIVATE ${QET_DIR}/sources)
# qetinformation.h uses QRegularExpressionValidator, which lives in QtGui.
target_link_libraries(tst_cabletypelist PRIVATE Qt::Test Qt::Gui)

add_executable(
  tst_qetpalette
  tst_qetpalette.cpp
  inkcontrast.h
  ${QET_DIR}/sources/palettegraphicsview.cpp
  ${QET_DIR}/sources/palettegraphicsview.h
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetpalette.h
  ${QET_DIR}/sources/ElementsCollection/elementpreviewdelegate.cpp
  ${QET_DIR}/sources/ElementsCollection/elementpreviewdelegate.h)
add_test(NAME tst_qetpalette COMMAND tst_qetpalette)
target_include_directories(tst_qetpalette PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_qetpalette PRIVATE Qt::Test Qt::Widgets)

# qeticons.cpp is compiled in so the test can check the table entries
# themselves (icon sizes in the element panel), not only the theme files.
add_executable(
  tst_qeticons
  tst_qeticons.cpp
  inkcontrast.h
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/qeticons.h
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetstyle.cpp
  ${QET_DIR}/sources/qetpalette.h
  ${QET_DIR}/ico/icon-themes.qrc)
add_test(NAME tst_qeticons COMMAND tst_qeticons)
target_include_directories(tst_qeticons PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_qeticons PRIVATE Qt::Test Qt::Widgets Qt::Svg)

add_executable(
  tst_smart_device
  tst_smart_device.cpp
  ${QET_DIR}/sources/bomexport.cpp
  ${QET_DIR}/sources/bomexport.h
  ${QET_DIR}/sources/xlsxexport.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_smart_device COMMAND tst_smart_device)
target_include_directories(tst_smart_device PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_smart_device PRIVATE Qt::Test Qt::Sql)

# BomExport::groupedQuery(): identical parts become one line, quantities added.
add_executable(
  tst_groupedbom
  tst_groupedbom.cpp
  ${QET_DIR}/sources/bomexport.cpp
  ${QET_DIR}/sources/bomexport.h
  ${QET_DIR}/sources/xlsxexport.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_groupedbom COMMAND tst_groupedbom)
target_include_directories(tst_groupedbom PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_groupedbom PRIVATE Qt::Test Qt::Sql)

# The formulas of a table column compile to SQLite expressions.
add_executable(
  tst_formulabuilder
  tst_formulabuilder.cpp
  ${QET_DIR}/sources/formulabuilder.cpp
  ${QET_DIR}/sources/formulabuilder.h)
add_test(NAME tst_formulabuilder COMMAND tst_formulabuilder)
target_include_directories(tst_formulabuilder PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_formulabuilder PRIVATE Qt::Test Qt::Sql)

# qet.cpp carries the SingleApplication argument wire format
# (joinWithSpaces/splitWithSpaces); it pulls in qeticons and shortcutmanager,
# so those are compiled alongside rather than linking the whole application.
add_executable(
  tst_qetstrings
  tst_qetstrings.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_qetstrings COMMAND tst_qetstrings)
target_include_directories(tst_qetstrings PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_qetstrings PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# File > Import FluidSIM circuit: where the Python program is found, what it
# is given and how its answer is read.
add_executable(tst_fluidsimimport tst_fluidsimimport.cpp
  ${QET_DIR}/sources/import/fluidsim/fluidsimimport.cpp
  ${QET_DIR}/sources/import/fluidsim/fluidsimimport.h)
add_test(NAME tst_fluidsimimport COMMAND tst_fluidsimimport)
set_tests_properties(tst_fluidsimimport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_fluidsimimport PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_fluidsimimport PRIVATE Qt::Test Qt::Widgets)
# The import program itself, on circuits the test builds; with QET_BINARY it
# also writes a project through the qelectrotech of this build.
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME tst_fluidsimimport_python
    COMMAND ${Python3_EXECUTABLE} -m unittest -v test_fluidsim_import
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/fluidsim_import)
  set_tests_properties(tst_fluidsimimport_python PROPERTIES TIMEOUT 600
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QET_BINARY=$<TARGET_FILE:qelectrotech>")
endif()

# CommandSearchPopup: accent-blind matching, ranking, and that Enter runs
# only the owning window's highlighted, enabled command.
add_executable(
  tst_commandsearch
  tst_commandsearch.cpp
  ${QET_DIR}/sources/commandsearchpopup.cpp
  ${QET_DIR}/sources/commandsearchpopup.h
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_commandsearch COMMAND tst_commandsearch)
set_tests_properties(tst_commandsearch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_commandsearch PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_commandsearch PRIVATE Qt::Test Qt::Widgets)

# ShortcutsConfigPage: icon and menu columns, category filter, finding a
# command by pressing its key, and the copied list.
add_executable(
  tst_shortcutspage
  tst_shortcutspage.cpp
  ${QET_DIR}/sources/ui/configpage/shortcutsconfigpage.cpp
  ${QET_DIR}/sources/ui/configpage/shortcutsconfigpage.h
  ${QET_DIR}/sources/ui/configpage/configpage.h
  ${QET_DIR}/sources/shortcutmanager.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetstyle.cpp)
add_test(NAME tst_shortcutspage COMMAND tst_shortcutspage)
set_tests_properties(tst_shortcutspage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_shortcutspage PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_shortcutspage PRIVATE Qt::Test Qt::Widgets Qt::Svg)

# ToolbarSettings and its configuration page: defaults change nothing,
# saved values reach every open window that took them, panels are left alone.
add_executable(
  tst_toolbarsettings
  tst_toolbarsettings.cpp
  ${QET_DIR}/sources/toolbarsettings.cpp
  ${QET_DIR}/sources/toolbarsettings.h
  ${QET_DIR}/sources/ui/configpage/toolbarsconfigpage.cpp
  ${QET_DIR}/sources/ui/configpage/toolbarsconfigpage.h
  ${QET_DIR}/sources/ui/configpage/configpage.h
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetstyle.cpp)
add_test(NAME tst_toolbarsettings COMMAND tst_toolbarsettings)
set_tests_properties(tst_toolbarsettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_toolbarsettings PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_toolbarsettings PRIVATE Qt::Test Qt::Widgets Qt::Svg)

# DiagramToolbarSettings and its configuration page: unchanged toolbars
# store nothing and build as before, unknown ids and stray separators are
# skipped, the user's own toolbars are kept, a widget is in one place only.
add_executable(
  tst_diagramtoolbarsettings
  tst_diagramtoolbarsettings.cpp
  ${QET_DIR}/sources/diagramtoolbarsettings.cpp
  ${QET_DIR}/sources/diagramtoolbarsettings.h
  ${QET_DIR}/sources/shortcutmanager.cpp
  ${QET_DIR}/sources/ui/configpage/toolbarcommandsconfigpage.cpp
  ${QET_DIR}/sources/ui/configpage/toolbarcommandsconfigpage.h
  ${QET_DIR}/sources/ui/configpage/configpage.h
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetstyle.cpp)
add_test(NAME tst_diagramtoolbarsettings COMMAND tst_diagramtoolbarsettings)
set_tests_properties(tst_diagramtoolbarsettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_diagramtoolbarsettings PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_diagramtoolbarsettings PRIVATE Qt::Test Qt::Widgets Qt::Svg)

# GestureSettings, the gesture ring's 4 / 8 directions and empty slots, and
# its configuration page: the ring follows the shortcut bar until the user
# picks commands, then keeps each one in its direction.
add_executable(
  tst_gesturesettings
  tst_gesturesettings.cpp
  ${QET_DIR}/sources/gesturesettings.cpp
  ${QET_DIR}/sources/gesturesettings.h
  ${QET_DIR}/sources/shortcutbarsettings.cpp
  ${QET_DIR}/sources/diagramgestureoverlay.cpp
  ${QET_DIR}/sources/diagramgestureoverlay.h
  ${QET_DIR}/sources/ui/configpage/gesturesconfigpage.cpp
  ${QET_DIR}/sources/ui/configpage/gesturesconfigpage.h
  ${QET_DIR}/sources/ui/configpage/configpage.h
  ${QET_DIR}/sources/shortcutmanager.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/qetpalette.cpp
  ${QET_DIR}/sources/qetstyle.cpp)
add_test(NAME tst_gesturesettings COMMAND tst_gesturesettings)
set_tests_properties(tst_gesturesettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_gesturesettings PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_gesturesettings PRIVATE Qt::Test Qt::Widgets Qt::Svg Qt::Xml pugixml::pugixml)

# CustomizeDialog: the configuration pages as tabs of one window; OK
# applies every page once, Cancel none.
add_executable(
  tst_customizedialog
  tst_customizedialog.cpp
  ${QET_DIR}/sources/ui/customizedialog.cpp
  ${QET_DIR}/sources/ui/customizedialog.h
  ${QET_DIR}/sources/ui/configpage/configpage.h)
add_test(NAME tst_customizedialog COMMAND tst_customizedialog)
set_tests_properties(tst_customizedialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_customizedialog PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_customizedialog PRIVATE Qt::Test Qt::Widgets)

# File > Import EPLAN project: the command line of the import program, its
# output (.epdz and .zw1) and the manifest of an EPLAN export archive (.epdz).
add_executable(
  tst_eplanprojectimport
  tst_eplanprojectimport.cpp
  ${QET_DIR}/sources/import/eplanproject/epdzmanifest.cpp
  ${QET_DIR}/sources/import/eplanproject/eplanprojectimport.cpp
  ${QET_DIR}/sources/import/importconsent.cpp)
add_test(NAME tst_eplanprojectimport COMMAND tst_eplanprojectimport)
target_include_directories(tst_eplanprojectimport PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_eplanprojectimport PRIVATE Qt::Test Qt::Sql Qt::Widgets)

# scriptheader.h is header-only: the // ==QETScript== block that turns a
# stored script into a button; and ShortcutManager::unregisterAction(), which
# takes a deleted script's command out of the lists again.
add_executable(
  tst_scriptheader
  tst_scriptheader.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_scriptheader COMMAND tst_scriptheader)
set_tests_properties(tst_scriptheader PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_scriptheader PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_scriptheader PRIVATE Qt::Test Qt::Widgets)

# The MCP server, "qelectrotech --mcp": tst_mcpserver plays the QElectroTech
# it starts itself, tst_mcpprogram runs the real one.
add_executable(
  tst_mcpserver
  tst_mcpserver.cpp
  ${QET_DIR}/sources/import/fluidsim/fluidsimimport.cpp
  ${QET_DIR}/sources/mcp/mcp.qrc
  ${QET_DIR}/sources/mcp/mcpedit.cpp
  ${QET_DIR}/sources/mcp/mcplayout.cpp
  ${QET_DIR}/sources/mcp/mcpproject.cpp
  ${QET_DIR}/sources/mcp/mcpserver.cpp
  ${QET_DIR}/sources/mcp/mcpsymbols.cpp
  ${QET_DIR}/sources/mcp/mcptools.cpp
  ${QET_DIR}/sources/mcp/mcpworkspace.cpp)
add_test(NAME tst_mcpserver COMMAND tst_mcpserver)
target_include_directories(tst_mcpserver PRIVATE ${QET_DIR}/sources)
target_compile_definitions(tst_mcpserver PRIVATE QET_SOURCE="${QET_DIR}")
target_link_libraries(tst_mcpserver PRIVATE
  Qt::Test Qt::Network Qt::Widgets Qt::Xml)
if(QET_HAS_SCRIPTING)
  target_link_libraries(tst_mcpserver PRIVATE Qt::Qml)
endif()

if(QET_HAS_SCRIPTING)
  add_executable(tst_mcpprogram tst_mcpprogram.cpp)
  add_dependencies(tst_mcpprogram qelectrotech)
  add_test(NAME tst_mcpprogram COMMAND tst_mcpprogram)
  target_compile_definitions(tst_mcpprogram PRIVATE
    QET_PROGRAM="$<TARGET_FILE:qelectrotech>"
    QET_SOURCE="${QET_DIR}")
  target_link_libraries(tst_mcpprogram PRIVATE Qt::Test)
endif()

# QETSql::execReadOnly() -- read-only enforcement for every project-database
# query, including the ones a .qet file carries. Compiles sqlreadonly.cpp
# alone against its own in-memory QSQLITE connection, so the security
# property is checked without standing up a QETProject.
add_executable(
  tst_sqlreadonly
  tst_sqlreadonly.cpp
  ${QET_DIR}/sources/dataBase/sqlreadonly.cpp)
add_test(NAME tst_sqlreadonly COMMAND tst_sqlreadonly)
target_include_directories(tst_sqlreadonly PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_sqlreadonly PRIVATE Qt::Test Qt::Sql)

# QetSettings::scriptingEnabled() -- whether QElectroTech may run a script.
# Compiles qetsettings.cpp alone: the setting is deliberately a plain
# QSettings read, so the test needs nothing else of QElectroTech.
add_executable(
  tst_scriptingsetting
  tst_scriptingsetting.cpp
  ${QET_DIR}/sources/utils/qetsettings.cpp)
add_test(NAME tst_scriptingsetting COMMAND tst_scriptingsetting)
target_include_directories(tst_scriptingsetting PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_scriptingsetting PRIVATE Qt::Test Qt::Gui)

# AiAssistantSetup: finding the MCP server beside an installation, and the
# configuration text for each AI assistant. Compiles the one file alone.
add_executable(
  tst_aiassistantsetup
  tst_aiassistantsetup.cpp
  ${QET_DIR}/sources/ui/aiassistantsetup.cpp)
add_test(NAME tst_aiassistantsetup COMMAND tst_aiassistantsetup)
target_include_directories(tst_aiassistantsetup PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_aiassistantsetup PRIVATE Qt::Test Qt::Core)

# QetSettings::sheetBackground() -- the sheet (folio) background the diagram
# editor remembers between runs. Compiles qetsettings.cpp alone for the same
# reason as the test above; Qt::Gui because the pair carries a QColor.
add_executable(
  tst_sheetbackgroundsetting
  tst_sheetbackgroundsetting.cpp
  ${QET_DIR}/sources/utils/qetsettings.cpp)
add_test(NAME tst_sheetbackgroundsetting COMMAND tst_sheetbackgroundsetting)
target_include_directories(tst_sheetbackgroundsetting PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_sheetbackgroundsetting PRIVATE Qt::Test Qt::Gui)
set_tests_properties(tst_sheetbackgroundsetting PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# SpaceMouseMotion::map() -- how a 3D mouse sample pans and zooms a view.
# Pure code with no device or widget behind it, so it is built and run
# whether or not QET_ENABLE_SPACEMOUSE is on.
add_executable(
  tst_spacemousemotion
  tst_spacemousemotion.cpp
  ${QET_DIR}/sources/spacemouse/spacemousemotion.cpp)
add_test(NAME tst_spacemousemotion COMMAND tst_spacemousemotion)
target_include_directories(tst_spacemousemotion PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_spacemousemotion PRIVATE Qt::Test Qt::Core)

# SpaceMouseHid -- decoding a 3D mouse's raw USB reports. Pure code, built
# whether or not QET_ENABLE_SPACEMOUSE is on; recordings from real devices
# go in fixtures/spacemouse/.
add_executable(
  tst_spacemousehid
  tst_spacemousehid.cpp
  ${QET_DIR}/sources/spacemouse/spacemousehid.cpp)
add_test(NAME tst_spacemousehid COMMAND tst_spacemousehid)
target_include_directories(tst_spacemousehid PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_spacemousehid PRIVATE Qt::Test Qt::Core)

# ConnexionBackend -- the macOS 3DxWare backend. Built on every platform and
# run against fakeconnexion, a stand-in for 3DxWare's client library that
# exports the same calls and answers from a thread of its own.
add_library(fakeconnexion MODULE fakeconnexion.cpp)
target_link_libraries(fakeconnexion PRIVATE Qt::Core)
add_executable(
  tst_spacemouseconnexion
  tst_spacemouseconnexion.cpp
  ${QET_DIR}/sources/spacemouse/connexionbackend.cpp
  ${QET_DIR}/sources/spacemouse/spacemousebackend.h)
add_dependencies(tst_spacemouseconnexion fakeconnexion)
add_test(NAME tst_spacemouseconnexion COMMAND tst_spacemouseconnexion)
target_compile_definitions(tst_spacemouseconnexion PRIVATE
  FAKE_CONNEXION="$<TARGET_FILE:fakeconnexion>")
target_include_directories(tst_spacemouseconnexion PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_spacemouseconnexion PRIVATE Qt::Test Qt::Core)

# tst_crashhandler and tst_crashdumps compile files that print the commit; see
# cmake/git_last_commit_sha.cmake.
set_property(SOURCE ${QET_GIT_COMMIT_SHA_FILES} APPEND PROPERTY
  COMPILE_DEFINITIONS GIT_COMMIT_SHA="${GIT_COMMIT_SHA}")

# CrashHandler::formatInt() -- the async-signal-safe decimal formatter the
# signal handler uses for the "Signal: N" line of a crash dump. Compiles
# crashhandler.cpp and logring.cpp alongside; the handler deliberately
# depends on nothing heavier than QByteArray.
add_executable(
  tst_crashhandler
  tst_crashhandler.cpp
  ${QET_DIR}/sources/logging/crashhandler.cpp
  ${QET_DIR}/sources/logging/logring.cpp
  ${QET_DIR}/sources/qetversion.cpp)
add_test(NAME tst_crashhandler COMMAND tst_crashhandler)
target_include_directories(tst_crashhandler PRIVATE ${QET_DIR}/sources)
# Qt::Xml because crashhandler.cpp includes qetversion.h for the header it
# builds at install() time, and that pulls in QDomElement.
if(Backtrace_FOUND)
  target_link_libraries(tst_crashhandler PRIVATE
    Qt::Test Qt::Xml ${Backtrace_LIBRARIES})
else()
  target_link_libraries(tst_crashhandler PRIVATE Qt::Test Qt::Xml)
endif()

# projectlock.cpp is the sidecar file that says who has a project open; it
# needs only Qt Core and the version number, so it is linked on its own.
add_executable(
  tst_projectlock
  tst_projectlock.cpp
  ${QET_DIR}/sources/projectlock.cpp
  ${QET_DIR}/sources/qetversion.cpp)
add_test(NAME tst_projectlock COMMAND tst_projectlock)
target_include_directories(tst_projectlock PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_projectlock PRIVATE Qt::Test Qt::Xml)

# The crash-dump bookkeeping from #905: which dumps get listed, offered and
# deleted, and what redact() masks. qetlogger.cpp needs exactly one symbol
# from the application (QETApp::dataDir()), which the test supplies itself,
# so this links the logging sources rather than the whole program.
add_executable(
  tst_crashdumps
  tst_crashdumps.cpp
  ${QET_DIR}/sources/logging/qetlogger.cpp
  ${QET_DIR}/sources/logging/crashhandler.cpp
  ${QET_DIR}/sources/logging/logring.cpp
  ${QET_DIR}/sources/qetversion.cpp)
add_test(NAME tst_crashdumps COMMAND tst_crashdumps)
target_include_directories(tst_crashdumps PRIVATE
  ${QET_DIR}
  ${QET_DIR}/sources
  ${QET_DIR}/sources/NameList)
target_link_libraries(tst_crashdumps PRIVATE
  Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)
if(Backtrace_FOUND)
  target_link_libraries(tst_crashdumps PRIVATE ${Backtrace_LIBRARIES})
endif()

add_executable(
  tst_menubarkeyboard
  tst_menubarkeyboard.cpp)
add_test(NAME tst_menubarkeyboard COMMAND tst_menubarkeyboard)
set_tests_properties(tst_menubarkeyboard PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_menubarkeyboard PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_menubarkeyboard PRIVATE Qt::Test Qt::Widgets)

# Bugtracker #734 regression: exports fixtures/qet_bug_repro_resaved.qet
# (the report's own canonical reproduction) via the built qelectrotech
# binary's --export-svg and checks no conductor path is self-retracing.
# Runs the real binary rather than linking conductor.cpp directly, since
# Conductor::generateConductorPath() pulls in the full graphics-item
# dependency graph (Diagram, Element, Terminal...) that the other,
# deliberately header-only tests above avoid.
add_executable(
  tst_conductorselfretrace
  tst_conductorselfretrace.cpp)
add_test(NAME tst_conductorselfretrace COMMAND tst_conductorselfretrace)
add_dependencies(tst_conductorselfretrace qelectrotech)
target_include_directories(tst_conductorselfretrace PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductorselfretrace PRIVATE Qt::Test)
target_compile_definitions(tst_conductorselfretrace PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# A free text with a width keeps it when the project is saved again (the
# attribute is written only when set) and is drawn wrapped to it.
add_executable(
  tst_freetextwidth
  tst_freetextwidth.cpp)
add_test(NAME tst_freetextwidth COMMAND tst_freetextwidth)
set_tests_properties(tst_freetextwidth PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_dependencies(tst_freetextwidth qelectrotech)
target_link_libraries(tst_freetextwidth PRIVATE Qt::Test Qt::Gui Qt::Xml)
target_compile_definitions(tst_freetextwidth PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# A terminal in a symbol's definition with no orientation attribute faces
# north instead of crashing the program on opening (Qet::orientationFromString()
# read the first character of an empty string): the real binary's --resave
# on fixtures/terminal_no_orientation.qet.
add_executable(
  tst_terminalnoorientation
  tst_terminalnoorientation.cpp)
add_test(NAME tst_terminalnoorientation COMMAND tst_terminalnoorientation)
set_tests_properties(tst_terminalnoorientation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_dependencies(tst_terminalnoorientation qelectrotech)
target_link_libraries(tst_terminalnoorientation PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_terminalnoorientation PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# A free text whose x, y or rotation is "nan" or "inf" is loaded at 0 for
# that number, so a resave and the SVG export carry no non-finite number:
# the real binary on fixtures/free_text_nonfinite.qet.
add_executable(
  tst_freetextnonfinite
  tst_freetextnonfinite.cpp)
add_test(NAME tst_freetextnonfinite COMMAND tst_freetextnonfinite)
set_tests_properties(tst_freetextnonfinite PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_dependencies(tst_freetextnonfinite qelectrotech)
target_link_libraries(tst_freetextnonfinite PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_freetextnonfinite PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# The wiring list export (--export-cables) keeps every wire drawn to a folio
# report when a report has several, joins only one-to-one report pairs, and
# prints the folio number rather than its template. fixtures/wiring_list_arrows.qet
# has one of each report pair; the examples check the page column.
add_executable(
  tst_wiringlistexport
  tst_wiringlistexport.cpp)
add_test(NAME tst_wiringlistexport COMMAND tst_wiringlistexport)
add_dependencies(tst_wiringlistexport qelectrotech)
target_link_libraries(tst_wiringlistexport PRIVATE Qt::Test)
target_compile_definitions(tst_wiringlistexport PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# A label formula with ten or more sequential numbers gets the tenth value
# for %sequ_10 (not the first one and a "0"): the real binary's
# --export-bom on fixtures/ten_sequential_numbers.qet.
add_executable(
  tst_tensequentialnumbers
  tst_tensequentialnumbers.cpp)
add_test(NAME tst_tensequentialnumbers COMMAND tst_tensequentialnumbers)
add_dependencies(tst_tensequentialnumbers qelectrotech)
target_link_libraries(tst_tensequentialnumbers PRIVATE Qt::Test)
target_compile_definitions(tst_tensequentialnumbers PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# --export-dxf writes a wrapped symbol text line by line, as it is drawn.
add_executable(
  tst_dxfwrappedtext
  tst_dxfwrappedtext.cpp)
add_test(NAME tst_dxfwrappedtext COMMAND tst_dxfwrappedtext)
add_dependencies(tst_dxfwrappedtext qelectrotech)
target_link_libraries(tst_dxfwrappedtext PRIVATE Qt::Test)
target_compile_definitions(tst_dxfwrappedtext PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# --export-dxf on a folio with its title block at the right (issue #1339):
# a circle and an arc stay one CIRCLE and one ARC, the title block is turned.
add_executable(
  tst_dxfcurves
  tst_dxfcurves.cpp)
add_test(NAME tst_dxfcurves COMMAND tst_dxfcurves)
add_dependencies(tst_dxfcurves qelectrotech)
target_link_libraries(tst_dxfcurves PRIVATE Qt::Test)
target_compile_definitions(tst_dxfcurves PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# A static text with anchor="alignment" has its x at the edge or centre its
# Halignment selects, not at its left edge (#1251).
add_executable(
  tst_statictextanchor
  tst_statictextanchor.cpp)
add_test(NAME tst_statictextanchor COMMAND tst_statictextanchor)
add_dependencies(tst_statictextanchor qelectrotech)
target_link_libraries(tst_statictextanchor PRIVATE Qt::Test)
target_compile_definitions(tst_statictextanchor PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# --export-dxf --dxf-blocks: a symbol placed twice is one BLOCK and two
# INSERTs (issue #1339).
add_executable(
  tst_dxfblocks
  tst_dxfblocks.cpp)
add_test(NAME tst_dxfblocks COMMAND tst_dxfblocks)
add_dependencies(tst_dxfblocks qelectrotech)
target_link_libraries(tst_dxfblocks PRIVATE Qt::Test)
target_compile_definitions(tst_dxfblocks PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# --export-pdf puts an A3 folio on an A3 page whichever way it is turned:
# QPageSize matches standard sheets upright only, so a wide folio is matched
# upright and turned. fixtures/pdf_page_a3.qet has one folio each way.
add_executable(
  tst_pdfpagesize
  tst_pdfpagesize.cpp)
add_test(NAME tst_pdfpagesize COMMAND tst_pdfpagesize)
add_dependencies(tst_pdfpagesize qelectrotech)
target_link_libraries(tst_pdfpagesize PRIVATE Qt::Test Qt::Gui)
target_compile_definitions(tst_pdfpagesize PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# The print window's PDF export turns each page to its folio when "Fit in
# page" is on (#1480), and keeps the chosen orientation when it is off. The
# links on a turned page are checked on examples/industrial.qet.
qet_add_app_test(tst_printpdforientation tst_printpdforientation.cpp)
target_compile_definitions(tst_printpdforientation PRIVATE
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# --export-pdf writes the cross-reference links in the same order in every
# run, rather than in Element pointer order. Exports examples/industrial.qet
# several times, in separate processes.
add_executable(
  tst_pdflinkorder
  tst_pdflinkorder.cpp)
add_test(NAME tst_pdflinkorder COMMAND tst_pdflinkorder)
add_dependencies(tst_pdflinkorder qelectrotech)
target_link_libraries(tst_pdflinkorder PRIVATE Qt::Test)
target_compile_definitions(tst_pdflinkorder PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# --export-pdf --mark-jump-targets: each link's action chain GoTo -> hide
# all frames -> show the target's frame -> JavaScript, with a push button
# over the link carrying the same chain; none of it without the switch.
# An output path containing "mark=" or "fitr=" keeps the frames and zoom.
# Without --link-report-arrows the folio report arrows are no links:
# 304 links in industrial.qet, as before.
add_executable(
  tst_pdfjumpmark
  tst_pdfjumpmark.cpp)
add_test(NAME tst_pdfjumpmark COMMAND tst_pdfjumpmark)
add_dependencies(tst_pdfjumpmark qelectrotech)
target_link_libraries(tst_pdfjumpmark PRIVATE Qt::Test)
target_compile_definitions(tst_pdfjumpmark PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# --export-pdf --bookmarks: one bookmark per folio in page order, the PDF
# opens on them, its xref table matches, and --embed-project still works.
add_executable(
  tst_pdfbookmarks
  tst_pdfbookmarks.cpp)
add_test(NAME tst_pdfbookmarks COMMAND tst_pdfbookmarks)
add_dependencies(tst_pdfbookmarks qelectrotech)
target_link_libraries(tst_pdfbookmarks PRIVATE Qt::Test)
target_compile_definitions(tst_pdfbookmarks PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# One text per potential: the number goes on the same conductor in every
# run when two conductors tie for longest. Exports
# fixtures/one_text_per_potential_tie.qet through the real binary, several
# times, since the order it used to depend on changes only between runs.
add_executable(
  tst_potentialtextcarrier
  tst_potentialtextcarrier.cpp)
add_test(NAME tst_potentialtextcarrier COMMAND tst_potentialtextcarrier)
add_dependencies(tst_potentialtextcarrier qelectrotech)
target_link_libraries(tst_potentialtextcarrier PRIVATE Qt::Test)
target_compile_definitions(tst_potentialtextcarrier PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# Junction dots: a wire's corner that lies on another wire of the same
# potential gets a dot, even when the two share no terminal (issue #1280).
# Exports fixtures/junction_dot_shared_potential.qet through the real binary.
add_executable(
  tst_junctiondots
  tst_junctiondots.cpp)
add_test(NAME tst_junctiondots COMMAND tst_junctiondots)
add_dependencies(tst_junctiondots qelectrotech)
target_link_libraries(tst_junctiondots PRIVATE Qt::Test)
target_compile_definitions(tst_junctiondots PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# With SOURCE_DATE_EPOCH set, --export-pdf writes the same bytes for the
# same project in every run. Exports examples/741.qet several times, in
# separate processes.
add_executable(
  tst_pdfreproducible
  tst_pdfreproducible.cpp)
add_test(NAME tst_pdfreproducible COMMAND tst_pdfreproducible)
add_dependencies(tst_pdfreproducible qelectrotech)
target_link_libraries(tst_pdfreproducible PRIVATE Qt::Test)
target_compile_definitions(tst_pdfreproducible PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# --export-pdf --embed-project (discussion #2124): the project as an
# attachment of the PDF, read back and printed again.
add_executable(
  tst_pdfembedproject
  tst_pdfembedproject.cpp)
add_test(NAME tst_pdfembedproject COMMAND tst_pdfembedproject)
add_dependencies(tst_pdfembedproject qelectrotech)
target_link_libraries(tst_pdfembedproject PRIVATE Qt::Test)
target_compile_definitions(tst_pdfembedproject PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# Hops where wires cross (issue #436): the geometry in wirehops.cpp, and
# through the real binary, that --resave keeps the project setting and
# adds nothing to a project without it.
add_executable(
  tst_wirehops
  tst_wirehops.cpp
  ${QET_DIR}/sources/wirehops.cpp)
add_test(NAME tst_wirehops COMMAND tst_wirehops)
add_dependencies(tst_wirehops qelectrotech)
target_include_directories(tst_wirehops PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_wirehops PRIVATE Qt::Test Qt::Gui)
target_compile_definitions(tst_wirehops PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# Project origin (which corner columns and rows are counted from): the
# names and directions in projectorigin.cpp, and through the real binary,
# that --resave keeps the setting and adds none to a project without it.
add_executable(
  tst_projectorigin
  tst_projectorigin.cpp
  ${QET_DIR}/sources/projectorigin.cpp)
add_test(NAME tst_projectorigin COMMAND tst_projectorigin)
add_dependencies(tst_projectorigin qelectrotech)
target_include_directories(tst_projectorigin PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_projectorigin PRIVATE Qt::Test Qt::Gui)
target_compile_definitions(tst_projectorigin PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# Wires per terminal (discussion #1158): the rules in wiringrules.cpp, and
# through the real binary, that --resave keeps the project setting, adds
# none to a project without it, and that a wire past the limit is refused
# unless the master switch is off.
add_executable(
  tst_wiringrules
  tst_wiringrules.cpp
  ${QET_DIR}/sources/wiringrules.cpp)
add_test(NAME tst_wiringrules COMMAND tst_wiringrules)
add_dependencies(tst_wiringrules qelectrotech)
target_include_directories(tst_wiringrules PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_wiringrules PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_wiringrules PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# The routing behind qet.routeConductor(): conductorrouter.cpp needs only
# Qt Core, so the geometry is tested without a scene.
add_executable(
  tst_conductorrouter
  tst_conductorrouter.cpp
  ${QET_DIR}/sources/conductorrouter.cpp)
add_test(NAME tst_conductorrouter COMMAND tst_conductorrouter)
target_include_directories(tst_conductorrouter PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductorrouter PRIVATE Qt::Test)

# qet.conductorUuids() / qet.conductorEnds(): a script lists a folio's
# conductors by uuid and finds each one's two ends. Runs a script through
# the real binary's --run on fixtures/qet_bug_repro_resaved.qet, so only
# where --run exists: a build without the Qt Qml module has no scripting
# (see QET_HAS_SCRIPTING in the top-level CMakeLists.txt).
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_scriptconductoruuid
    tst_scriptconductoruuid.cpp)
  add_test(NAME tst_scriptconductoruuid COMMAND tst_scriptconductoruuid)
  add_dependencies(tst_scriptconductoruuid qelectrotech)
  target_link_libraries(tst_scriptconductoruuid PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptconductoruuid PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # qet.setConductorPathBetween(): a conductor through given corners, as an
  # importer keeps the path its source drawing had.
  add_executable(
    tst_scriptconductorpath
    tst_scriptconductorpath.cpp)
  add_test(NAME tst_scriptconductorpath COMMAND tst_scriptconductorpath)
  add_dependencies(tst_scriptconductorpath qelectrotech)
  target_link_libraries(tst_scriptconductorpath PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptconductorpath PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # The EPLAN import program (tools/eplan_import/eplan_zw1): its tests build
  # an export archive of their own and import it through this QElectroTech.
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME tst_epdzimportpython
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/eplan_import/eplan_zw1/tests/test_epdz_nach_qet.py)
    set_tests_properties(tst_epdzimportpython PROPERTIES
      TIMEOUT ${qet_probe_ctest_timeout}
      ENVIRONMENT "QET_BINARY=$<TARGET_FILE:qelectrotech>;QET_ENABLE_SCRIPTING=1;QET_LOG_DISABLE=1")
    # The import program for EPLAN project archives (.zw1): its 7z reader on
    # archives the test writes itself, and the refusal of unreadable ones.
    add_test(NAME tst_zw1importpython
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/eplan_import/eplan_zw1/tests/test_zw1_nach_qet.py)
    set_tests_properties(tst_zw1importpython PROPERTIES
      TIMEOUT ${qet_probe_ctest_timeout}
      ENVIRONMENT "QET_BINARY=$<TARGET_FILE:qelectrotech>;QET_ENABLE_SCRIPTING=1;QET_LOG_DISABLE=1")
  endif()

  # The saved date, time and path of the title block change only when the
  # project changed, and go into the file that save writes (F124): an
  # unchanged project saved twice gives an identical file.
  add_executable(
    tst_savedstamps
    tst_savedstamps.cpp)
  add_test(NAME tst_savedstamps COMMAND tst_savedstamps)
  add_dependencies(tst_savedstamps qelectrotech)
  target_link_libraries(tst_savedstamps PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_savedstamps PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # A .qet kept in git changes only where the project did (#1512): an
  # unchanged project saved in another language, time zone or folder is
  # the same file; a moved symbol changes its own lines, its wires' and
  # the saved stamps only.
  add_executable(
    tst_stableqet
    tst_stableqet.cpp)
  add_test(NAME tst_stableqet COMMAND tst_stableqet)
  add_dependencies(tst_stableqet qelectrotech)
  target_link_libraries(tst_stableqet PRIVATE Qt::Test)
  target_compile_definitions(tst_stableqet PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # Deleting a symbol whose terminal held several wires joins them with a
  # new wire; its uuid comes from its two ends, so the same deletion saves
  # the same file every time (F115): examples/affuteuse_250h.qet.
  add_executable(
    tst_joinedwireuuid
    tst_joinedwireuuid.cpp)
  add_test(NAME tst_joinedwireuuid COMMAND tst_joinedwireuuid)
  add_dependencies(tst_joinedwireuuid qelectrotech)
  target_link_libraries(tst_joinedwireuuid PRIVATE Qt::Test)
  target_compile_definitions(tst_joinedwireuuid PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # qet.terminalPosition() and qet.conductorPath(), checked against each
  # other on a fixture's conductors.
  add_executable(
    tst_scriptlayoutreads
    tst_scriptlayoutreads.cpp)
  add_test(NAME tst_scriptlayoutreads COMMAND tst_scriptlayoutreads)
  add_dependencies(tst_scriptlayoutreads qelectrotech)
  target_link_libraries(tst_scriptlayoutreads PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptlayoutreads PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # qet.elementOutline(), qet.conductorTextGeometry() and
  # qet.cableTextGeometry(): what is drawn where, for qet_layout_check.
  add_executable(
    tst_scriptdrawngeometry
    tst_scriptdrawngeometry.cpp)
  add_test(NAME tst_scriptdrawngeometry COMMAND tst_scriptdrawngeometry)
  add_dependencies(tst_scriptdrawngeometry qelectrotech)
  target_link_libraries(tst_scriptdrawngeometry PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptdrawngeometry PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # The project database keeps the width of a free text (independent_text),
  # read with qet.query() on fixtures/free_text_width.qet.
  add_executable(
    tst_scriptfreetextwidth
    tst_scriptfreetextwidth.cpp)
  add_test(NAME tst_scriptfreetextwidth COMMAND tst_scriptfreetextwidth)
  add_dependencies(tst_scriptfreetextwidth qelectrotech)
  target_link_libraries(tst_scriptfreetextwidth PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptfreetextwidth PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

  # QET_SETTINGS_DIR moves the settings into an INI file there (#1178): a
  # script places a symbol only the folder's settings file can resolve.
  add_executable(
    tst_settingsdir
    tst_settingsdir.cpp)
  add_test(NAME tst_settingsdir COMMAND tst_settingsdir)
  add_dependencies(tst_settingsdir qelectrotech)
  target_link_libraries(tst_settingsdir PRIVATE Qt::Test)
  target_compile_definitions(tst_settingsdir PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

  # qet.addElement() on a symbol that exists but cannot be read says so,
  # rather than reporting a collision with the copy already embedded.
  add_executable(
    tst_unreadableelement
    tst_unreadableelement.cpp)
  add_test(NAME tst_unreadableelement COMMAND tst_unreadableelement)
  add_dependencies(tst_unreadableelement qelectrotech)
  target_link_libraries(tst_unreadableelement PRIVATE Qt::Test)
  target_compile_definitions(tst_unreadableelement PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

  # The project database filled from the file as it is read holds exactly
  # what it holds filled from the built folios (QET_DATABASE_FROM_FOLIOS=1),
  # on every example saved once; an older file falls back, saying why.
  add_executable(
    tst_databasefromdocument
    tst_databasefromdocument.cpp)
  add_test(NAME tst_databasefromdocument COMMAND tst_databasefromdocument)
  add_dependencies(tst_databasefromdocument qelectrotech)
  target_link_libraries(tst_databasefromdocument PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_databasefromdocument PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # The project database keeps a folio's date with its century: 741.qet's
  # 2010-09-21, read through project_summary_view under LC_ALL=en_US.UTF-8.
  add_executable(
    tst_dbfoliodate
    tst_dbfoliodate.cpp)
  add_test(NAME tst_dbfoliodate COMMAND tst_dbfoliodate)
  add_dependencies(tst_dbfoliodate qelectrotech)
  target_link_libraries(tst_dbfoliodate PRIVATE Qt::Test)
  target_compile_definitions(tst_dbfoliodate PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # A folio report keeps showing where its partner is when another of its
  # information changes (F116), on examples/iso_sfc_example.qet.
  add_executable(
    tst_reporttextafterinfo
    tst_reporttextafterinfo.cpp)
  add_test(NAME tst_reporttextafterinfo COMMAND tst_reporttextafterinfo)
  add_dependencies(tst_reporttextafterinfo qelectrotech)
  target_link_libraries(tst_reporttextafterinfo PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_reporttextafterinfo PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # A .qetz folio whose title only changed keeps its pictures when saved
  # with folios built when needed (F118), on examples/grafcet.qet.
  add_executable(
    tst_qetzheaderpictures
    tst_qetzheaderpictures.cpp)
  add_test(NAME tst_qetzheaderpictures COMMAND tst_qetzheaderpictures)
  add_dependencies(tst_qetzheaderpictures qelectrotech)
  target_link_libraries(tst_qetzheaderpictures PRIVATE Qt::Test)
  target_compile_definitions(tst_qetzheaderpictures PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # Saving refuses a project file another user or program changed since it was
  # opened (QETProject::changedOnDisk()); QET_OVERWRITE_CHANGED=1 overrides.
  add_executable(
    tst_changedondisk
    tst_changedondisk.cpp)
  add_test(NAME tst_changedondisk COMMAND tst_changedondisk)
  add_dependencies(tst_changedondisk qelectrotech)
  target_link_libraries(tst_changedondisk PRIVATE Qt::Test)
  target_compile_definitions(tst_changedondisk PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # qet.elementTerminals() lists each terminal's uuid and qet.terminalIndex()
  # turns element uuid + terminal uuid back into the index the conductor
  # calls take, on examples/perceuse.qet (two terminals at one point).
  add_executable(
    tst_scriptterminaluuid
    tst_scriptterminaluuid.cpp)
  add_test(NAME tst_scriptterminaluuid COMMAND tst_scriptterminaluuid)
  add_dependencies(tst_scriptterminaluuid qelectrotech)
  target_link_libraries(tst_scriptterminaluuid PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_scriptterminaluuid PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # Mirroring a symbol on its folio (#1335): its terminals swap sides and
  # face the other way, a second mirror puts it back, and the mirror is
  # kept by a save. Through the real binary's --run on perceuse.qet.
  add_executable(
    tst_scriptmirror
    tst_scriptmirror.cpp)
  add_test(NAME tst_scriptmirror COMMAND tst_scriptmirror)
  add_dependencies(tst_scriptmirror qelectrotech)
  target_link_libraries(tst_scriptmirror PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_scriptmirror PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # Renaming a plant or a location from a script (#1878 C10, stage L4): the
  # same single undo step as the screen, merging only when the script says so.
  add_executable(
    tst_scriptplacerename
    tst_scriptplacerename.cpp)
  add_test(NAME tst_scriptplacerename COMMAND tst_scriptplacerename)
  add_dependencies(tst_scriptplacerename qelectrotech)
  target_link_libraries(tst_scriptplacerename PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptplacerename PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # A script renames a terminal strip, takes a terminal out of it, reads
  # and sets each terminal's type, function, level and bridge, ungroups,
  # unbridges and puts the strip's drawing on a folio (issue #2047).
  add_executable(
    tst_scriptterminalstrip
    tst_scriptterminalstrip.cpp)
  add_test(NAME tst_scriptterminalstrip COMMAND tst_scriptterminalstrip)
  add_dependencies(tst_scriptterminalstrip qelectrotech)
  target_link_libraries(tst_scriptterminalstrip PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptterminalstrip PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

  add_executable(tst_scriptstripandtable tst_scriptstripandtable.cpp)
  add_test(NAME tst_scriptstripandtable COMMAND tst_scriptstripandtable)
  add_dependencies(tst_scriptstripandtable qelectrotech)
  target_link_libraries(tst_scriptstripandtable PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptstripandtable PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

  # A project can keep the texts of its turned symbols horizontal: the
  # DXF of a turned folio of tremie_vibrante.qet with the setting off and on.
  add_executable(
    tst_uprightsymboltexts
    tst_uprightsymboltexts.cpp)
  add_test(NAME tst_uprightsymboltexts COMMAND tst_uprightsymboltexts)
  add_dependencies(tst_uprightsymboltexts qelectrotech)
  target_link_libraries(tst_uprightsymboltexts PRIVATE Qt::Test)
  target_compile_definitions(tst_uprightsymboltexts PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # Undoing a crop of a picture restores its crop rectangle too, so a
  # project saved after the undo does not record the undone crop.
  add_executable(
    tst_imagecropundo
    tst_imagecropundo.cpp)
  add_test(NAME tst_imagecropundo COMMAND tst_imagecropundo)
  add_dependencies(tst_imagecropundo qelectrotech)
  target_link_libraries(tst_imagecropundo PRIVATE Qt::Test Qt::Gui)
  target_compile_definitions(tst_imagecropundo PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

  # The same symbol placed twice in a project whose collection does not
  # start with its "import" category (examples/lmdg.qet).
  add_executable(
    tst_importcategory
    tst_importcategory.cpp)
  add_test(NAME tst_importcategory COMMAND tst_importcategory)
  add_dependencies(tst_importcategory qelectrotech)
  target_link_libraries(tst_importcategory PRIVATE Qt::Test)
  target_compile_definitions(tst_importcategory PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

  # qet.currentFolio() through --run: the first folio, or -1 with none; and
  # --run keeps one undo step per call (only an editor run is grouped).
  add_executable(
    tst_scriptcurrentfolio
    tst_scriptcurrentfolio.cpp)
  add_test(NAME tst_scriptcurrentfolio COMMAND tst_scriptcurrentfolio)
  add_dependencies(tst_scriptcurrentfolio qelectrotech)
  target_link_libraries(tst_scriptcurrentfolio PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptcurrentfolio PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# A symbol saved without a uuid gets the same one on every load, and
# inserting a folio does not change it. Runs the real binary's --resave on
# fixtures/qet_bug_repro_resaved.qet with the symbols' uuids stripped.
add_executable(
  tst_derivedsymboluuid
  tst_derivedsymboluuid.cpp)
add_test(NAME tst_derivedsymboluuid COMMAND tst_derivedsymboluuid)
add_dependencies(tst_derivedsymboluuid qelectrotech)
target_link_libraries(tst_derivedsymboluuid PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_derivedsymboluuid PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# A wire saved without a uuid gets one derived from its two ends: the same
# on every load, saved, and unchanged by inserting a folio, reordering the
# wires or drawing a wire the other way. Runs the real binary's --resave on
# a fixture and on examples/tremie_vibrante.qet (ends by terminal number).
add_executable(
  tst_derivedwireuuid
  tst_derivedwireuuid.cpp)
add_test(NAME tst_derivedwireuuid COMMAND tst_derivedwireuuid)
add_dependencies(tst_derivedwireuuid qelectrotech)
target_link_libraries(tst_derivedwireuuid PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_derivedwireuuid PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# A wire follows a terminal that moved a little since the project was saved
# (a symbol replaced by a newer definition), by its legacy id or by the uuid
# derived from its old place: Element::fromXml() pairs them (F112).
add_executable(
  tst_movedterminals
  tst_movedterminals.cpp)
add_test(NAME tst_movedterminals COMMAND tst_movedterminals)
add_dependencies(tst_movedterminals qelectrotech)
target_link_libraries(tst_movedterminals PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_movedterminals PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# The project's settings are in the project database, one row per value,
# and kept by every change. QET-SQL-FORMAT S3b.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_projectsettingrows
    tst_projectsettingrows.cpp)
  add_test(NAME tst_projectsettingrows COMMAND tst_projectsettingrows)
  add_dependencies(tst_projectsettingrows qelectrotech)
  target_link_libraries(tst_projectsettingrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_projectsettingrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\"")
endif()

# Where a wire sits and how its text was placed is in the project database
# (conductor_layout), from a built folio or from the document. QET-SQL-FORMAT S3c.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_conductorlayoutrows
    tst_conductorlayoutrows.cpp)
  add_test(NAME tst_conductorlayoutrows COMMAND tst_conductorlayoutrows)
  add_dependencies(tst_conductorlayoutrows qelectrotech)
  target_link_libraries(tst_conductorlayoutrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_conductorlayoutrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# Where a placed symbol comes from and sits is in the project database
# (element_placement), from a built folio or from the document. QET-SQL-FORMAT S3d.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_elementplacementrows
    tst_elementplacementrows.cpp)
  add_test(NAME tst_elementplacementrows COMMAND tst_elementplacementrows)
  add_dependencies(tst_elementplacementrows qelectrotech)
  target_link_libraries(tst_elementplacementrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_elementplacementrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# A master can show its contacts its own way (<xrefDisplay> on the element),
# saved only when set and held by the project database.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_xrefdisplay
    tst_xrefdisplay.cpp)
  add_test(NAME tst_xrefdisplay COMMAND tst_xrefdisplay)
  add_dependencies(tst_xrefdisplay qelectrotech)
  target_link_libraries(tst_xrefdisplay PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_xrefdisplay PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")
endif()

# A free text can lead to a folio: saved, in the project database, and a PDF link.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_textdestination
    tst_textdestination.cpp)
  add_test(NAME tst_textdestination COMMAND tst_textdestination)
  add_dependencies(tst_textdestination qelectrotech)
  target_link_libraries(tst_textdestination PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_textdestination PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")
endif()

# The texts of a placed symbol and their groups are in the project database
# (element_text_value), from a built folio or from the document. QET-SQL-FORMAT S3l.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_elementtextrows
    tst_elementtextrows.cpp)
  add_test(NAME tst_elementtextrows COMMAND tst_elementtextrows)
  add_dependencies(tst_elementtextrows qelectrotech)
  target_link_libraries(tst_elementtextrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_elementtextrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# The project's own symbols, their categories and its title-block templates
# are in the project database (symbol_def, symbol_category,
# titleblock_template). QET-SQL-FORMAT S3m.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_projectcollectionrows
    tst_projectcollectionrows.cpp)
  add_test(NAME tst_projectcollectionrows COMMAND tst_projectcollectionrows)
  add_dependencies(tst_projectcollectionrows qelectrotech)
  target_link_libraries(tst_projectcollectionrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_projectcollectionrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\""
    "QET_TITLEBLOCKS_DIR=\"${QET_DIR}/titleblocks\"")
endif()

# A project written back from its database alone saves as the project does
# (projectDataBase::toDocument()). QET-SQL-FORMAT S3z1.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_databasewriter
    tst_databasewriter.cpp)
  add_test(NAME tst_databasewriter COMMAND tst_databasewriter)
  add_dependencies(tst_databasewriter qelectrotech)
  target_link_libraries(tst_databasewriter PRIVATE Qt::Test)
  target_compile_definitions(tst_databasewriter PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")
endif()

# An edit rebuilds the database rows of the folios it touched only, and the
# tables are still what a full rebuild gives (QET_CHECK_DB_REBUILD).
# QET-SQL-FORMAT S3z1b.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_folioupdaterows
    tst_folioupdaterows.cpp)
  add_test(NAME tst_folioupdaterows COMMAND tst_folioupdaterows)
  add_dependencies(tst_folioupdaterows qelectrotech)
  target_link_libraries(tst_folioupdaterows PRIVATE Qt::Test)
  target_compile_definitions(tst_folioupdaterows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")
endif()

# What a symbol, a folio or a cable saves that no other table holds is in the
# project database (element_value, folio_value, cable_value). QET-SQL-FORMAT S3n.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_savevaluerows
    tst_savevaluerows.cpp)
  add_test(NAME tst_savevaluerows COMMAND tst_savevaluerows)
  add_dependencies(tst_savevaluerows qelectrotech)
  target_link_libraries(tst_savevaluerows PRIVATE Qt::Test)
  target_compile_definitions(tst_savevaluerows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")
endif()

# The sequential numbers of a symbol or a wire are in the project database
# (sequential_number), from a built folio or from the document. QET-SQL-FORMAT S3e.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_sequencerows
    tst_sequencerows.cpp)
  add_test(NAME tst_sequencerows COMMAND tst_sequencerows)
  add_dependencies(tst_sequencerows qelectrotech)
  target_link_libraries(tst_sequencerows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_sequencerows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# The segments of a wire the user reshaped are in the project database
# (conductor_path), from a built folio or from the document. QET-SQL-FORMAT S3f.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_conductorpathrows
    tst_conductorpathrows.cpp)
  add_test(NAME tst_conductorpathrows COMMAND tst_conductorpathrows)
  add_dependencies(tst_conductorpathrows qelectrotech)
  target_link_libraries(tst_conductorpathrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_conductorpathrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# The shapes, free texts and tables of a folio are in the project database
# (drawing_item), from a built folio or from the document. QET-SQL-FORMAT S3g.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_drawingitemrows
    tst_drawingitemrows.cpp)
  add_test(NAME tst_drawingitemrows COMMAND tst_drawingitemrows)
  add_dependencies(tst_drawingitemrows qelectrotech)
  target_link_libraries(tst_drawingitemrows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_drawingitemrows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# The terminal strips are in the project database (terminal_strip_value
# rows), opened and written through as they change. QET-SQL-FORMAT S3k1.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_terminalstriprows
    tst_terminalstriprows.cpp)
  add_test(NAME tst_terminalstriprows COMMAND tst_terminalstriprows)
  add_dependencies(tst_terminalstriprows qelectrotech)
  target_link_libraries(tst_terminalstriprows PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_terminalstriprows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\"")
endif()

# The pictures of a folio are in the project database (drawing_item rows
# with a "#blob" hash, and the blob table), from a built folio or from the
# document, .qet or .qetz. QET-SQL-FORMAT S3j.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_picturerows
    tst_picturerows.cpp)
  add_test(NAME tst_picturerows COMMAND tst_picturerows)
  add_dependencies(tst_picturerows qelectrotech)
  target_link_libraries(tst_picturerows PRIVATE Qt::Test Qt::Xml Qt::Gui)
  target_compile_definitions(tst_picturerows PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# A symbol's kind information (NO/NC/SW/power) is queryable from the
# project database once it is placed, not only from a live Element*.
# QETZ-DB-FIRST 2d-2a.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_elementkindinformation
    tst_elementkindinformation.cpp)
  add_test(NAME tst_elementkindinformation COMMAND tst_elementkindinformation)
  add_dependencies(tst_elementkindinformation qelectrotech)
  target_link_libraries(tst_elementkindinformation PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_elementkindinformation PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# Symbols sharing one uuid on a folio keep their wires through save and
# reopen (#1408): nets of examples/Habitat-Schemas_developpes.qet.
add_executable(
  tst_sharedsymboluuid
  tst_sharedsymboluuid.cpp)
add_test(NAME tst_sharedsymboluuid COMMAND tst_sharedsymboluuid)
add_dependencies(tst_sharedsymboluuid qelectrotech)
target_link_libraries(tst_sharedsymboluuid PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_sharedsymboluuid PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# Element numbering schemes carry an id and elements follow them by it:
# a legacy file gets stable ids on --resave; through --run, rename, edit,
# refused removal and undo/redo keep the elements following the scheme.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_elementautonumids
    tst_elementautonumids.cpp)
  add_test(NAME tst_elementautonumids COMMAND tst_elementautonumids)
  add_dependencies(tst_elementautonumids qelectrotech)
  target_link_libraries(tst_elementautonumids PRIVATE Qt::Test Qt::Xml)
  target_compile_definitions(tst_elementautonumids PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# A picture whose saved crop does not match the picture shown (an undone
# crop, saved before #1310) loads without that crop; a valid crop is kept.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_imagestalecrop
    tst_imagestalecrop.cpp)
  add_test(NAME tst_imagestalecrop COMMAND tst_imagestalecrop)
  add_dependencies(tst_imagestalecrop qelectrotech)
  target_link_libraries(tst_imagestalecrop PRIVATE Qt::Test Qt::Gui)
  target_compile_definitions(tst_imagestalecrop PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# Saving a project that was just saved changes nothing: runs the real
# binary's --resave twice on every project in examples/, and on one whose
# title block holds a single-space value (#973).

add_executable(
  tst_resaveunchanged
  tst_resaveunchanged.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_resaveunchanged COMMAND tst_resaveunchanged)
add_dependencies(tst_resaveunchanged qelectrotech)
target_include_directories(tst_resaveunchanged PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_resaveunchanged PRIVATE Qt::Test SQLite3::SQLite3)
target_compile_definitions(tst_resaveunchanged PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# A folio's "freeze new elements/conductors" flags, saved as the words
# "true"/"false", are read back as words: the real binary's --resave on
# fixtures/folio_freeze_flags.qet, one folio per combination.
add_executable(
  tst_foliofreezeflags
  tst_foliofreezeflags.cpp)
add_test(NAME tst_foliofreezeflags COMMAND tst_foliofreezeflags)
add_dependencies(tst_foliofreezeflags qelectrotech)
target_link_libraries(tst_foliofreezeflags PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_foliofreezeflags PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# Replacing a symbol's definition in a project keeps its terminal uuids, so
# the wires saved against them still load: TerminalUuids::keep() on its own,
# then the real binary's --info on an example whose symbols were replaced.
add_executable(
  tst_terminaluuids
  tst_terminaluuids.cpp
  ${QET_DIR}/sources/ElementsCollection/terminaluuids.cpp)
add_test(NAME tst_terminaluuids COMMAND tst_terminaluuids)
add_dependencies(tst_terminaluuids qelectrotech)
target_link_libraries(tst_terminaluuids PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_terminaluuids PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# A picture whose size attribute is missing, unreadable, "nan" or 0 is
# loaded at size 1, not 0: the real binary's --resave and --export-svg on
# fixtures/image_missing_size.qet.
add_executable(
  tst_imagemissingsize
  tst_imagemissingsize.cpp)
add_test(NAME tst_imagemissingsize COMMAND tst_imagemissingsize)
set_tests_properties(tst_imagemissingsize PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_dependencies(tst_imagemissingsize qelectrotech)
target_link_libraries(tst_imagemissingsize PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_imagemissingsize PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# Sequential numbers saved the old way, as sequ_1/.../seqhf_1 attributes,
# are all read: the real binary's --resave on
# fixtures/legacy_sequential_attributes.qet, whose element and conductor
# carry only seqhf_1.
add_executable(
  tst_legacysequentialattributes
  tst_legacysequentialattributes.cpp)
add_test(NAME tst_legacysequentialattributes COMMAND tst_legacysequentialattributes)
add_dependencies(tst_legacysequentialattributes qelectrotech)
target_link_libraries(tst_legacysequentialattributes PRIVATE Qt::Test Qt::Xml)
target_compile_definitions(tst_legacysequentialattributes PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\"")

# ConductorProperties::applyChanges() -- the Selection properties panel
# writes only the fields the user edited.
add_executable(
  tst_conductorapplychanges
  tst_conductorapplychanges.cpp
  ${QET_DIR}/sources/conductordashpattern.cpp
  ${QET_DIR}/sources/conductorproperties.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_conductorapplychanges COMMAND tst_conductorapplychanges)
target_include_directories(tst_conductorapplychanges PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductorapplychanges PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# The custom dash pattern of a conductor: drawing lengths, XML and settings
# round trips, and that an edit or a multi-selection merges it per field.
add_executable(
  tst_conductordashpattern
  tst_conductordashpattern.cpp
  ${QET_DIR}/sources/conductordashpattern.cpp
  ${QET_DIR}/sources/conductorproperties.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_conductordashpattern COMMAND tst_conductordashpattern)
target_include_directories(tst_conductordashpattern PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductordashpattern PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# The page layout dialog of the PDF export on Windows and macOS: paper
# size, orientation and margins in and out, the rest of the layout kept
add_executable(
  tst_pdfpagesetupdialog
  tst_pdfpagesetupdialog.cpp
  ${QET_DIR}/sources/print/pdfpagesetupdialog.cpp)
add_test(NAME tst_pdfpagesetupdialog COMMAND tst_pdfpagesetupdialog)
set_tests_properties(tst_pdfpagesetupdialog PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_pdfpagesetupdialog PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_pdfpagesetupdialog PRIVATE Qt::Test Qt::Widgets Qt::PrintSupport)

# The conductor type of a wire: written only when it is set, read back
# the way it was written, and offered in the dynamic text fields
add_executable(
  tst_conductortypefield
  tst_conductortypefield.cpp
  ${QET_DIR}/sources/conductorproperties.cpp
  ${QET_DIR}/sources/conductordashpattern.cpp
  ${QET_DIR}/sources/qetinformation.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_conductortypefield COMMAND tst_conductortypefield)
target_include_directories(tst_conductortypefield PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductortypefield PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# ConductorProperties::fromSettings() -- the default conductor width is a
# decimal and comes back as saved (1.4 used to be read as 0).
add_executable(
  tst_conductorsizesetting
  tst_conductorsizesetting.cpp
  ${QET_DIR}/sources/conductordashpattern.cpp
  ${QET_DIR}/sources/conductorproperties.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_conductorsizesetting COMMAND tst_conductorsizesetting)
target_include_directories(tst_conductorsizesetting PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductorsizesetting PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# ConductorMultiEdit -- editing several wires at once in the Selection
# properties panel: order, which wires an edit reaches, one undo step for
# all of them, and fields shown blank because the wires disagree.
add_executable(
  tst_conductormultiedit
  tst_conductormultiedit.cpp
  ${QET_DIR}/sources/conductordashpattern.cpp
  ${QET_DIR}/sources/conductorproperties.cpp
  ${QET_DIR}/sources/QPropertyUndoCommand/qpropertyundocommand.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_conductormultiedit COMMAND tst_conductormultiedit)
target_include_directories(tst_conductormultiedit PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_conductormultiedit PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# DiagramContext::fromXml() -- the two readers (QDom for projects, pugixml
# for element definitions in the collection) give the same values: stray
# spaces trimmed, accents kept.
add_executable(
  tst_diagramcontext
  tst_diagramcontext.cpp
  ${QET_DIR}/sources/diagramcontext.cpp
  ${QET_DIR}/sources/qet.cpp
  ${QET_DIR}/sources/qeticons.cpp
  ${QET_DIR}/sources/shortcutmanager.cpp)
add_test(NAME tst_diagramcontext COMMAND tst_diagramcontext)
target_include_directories(tst_diagramcontext PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_diagramcontext PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# Cropping a picture on the folio: which edges a handle moves, how far,
# and moving the crop window over the original (CropGeometry).
add_executable(
  tst_cropgeometry
  tst_cropgeometry.cpp)
add_test(NAME tst_cropgeometry COMMAND tst_cropgeometry)
target_include_directories(tst_cropgeometry PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_cropgeometry PRIVATE Qt::Test Qt::Core)

# XRefProperties: an empty or unknown cross-reference position, as older
# versions saved it, reads as the default instead of drawing the
# cross-reference over the element's label (issue #1238).
add_executable(
  tst_xrefpos
  tst_xrefpos.cpp
  ${QET_DIR}/sources/properties/xrefproperties.cpp
  ${QET_DIR}/sources/properties/propertiesinterface.cpp)
add_test(NAME tst_xrefpos COMMAND tst_xrefpos)
target_include_directories(tst_xrefpos PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_xrefpos PRIVATE Qt::Test Qt::Widgets Qt::Xml pugixml::pugixml)

# BorderProperties::fromXml() -- the project's <border> for new folios:
# column width and row height are decimals and are read as such.
add_executable(
  tst_borderpropertiesxml
  tst_borderpropertiesxml.cpp
  ${QET_DIR}/sources/borderproperties.cpp)
add_test(NAME tst_borderpropertiesxml COMMAND tst_borderpropertiesxml)
target_include_directories(tst_borderpropertiesxml PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_borderpropertiesxml PRIVATE Qt::Test Qt::Xml)

# Picture files dropped on a folio: which files are taken, the size and
# pixel limits before a picture is embedded, fitting into the view and the
# cascade of several pictures.
add_executable(
  tst_imagedrop
  tst_imagedrop.cpp
  ${QET_DIR}/sources/imagedrop.cpp)
add_test(NAME tst_imagedrop COMMAND tst_imagedrop)
target_include_directories(tst_imagedrop PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_imagedrop PRIVATE Qt::Test Qt::Gui)

# Qt 6.4.2 writes the attributes of an element in an order that changes from
# one process to the next, so a project saved twice by two runs of the binary
# differs in bytes only (seen on projects without any numbering, too). A fixed
# hash seed makes the order stable; it changes nothing for a newer Qt.
if(Qt6_VERSION VERSION_LESS 6.5.0)
  foreach(qet_test tst_resaveunchanged tst_elementautonumids)
    if(TEST ${qet_test})
      set_tests_properties(${qet_test} PROPERTIES ENVIRONMENT "QT_HASH_SEED=0")
    endif()
  endforeach()
endif()

# The versions of a project kept before it is saved over: the newest
# kept, same bytes not kept twice, a failed copy said
# (sources/utils/previousversions.*).
add_executable(
  tst_previousversions
  tst_previousversions.cpp
  ${QET_DIR}/sources/utils/previousversions.cpp)
add_test(NAME tst_previousversions COMMAND tst_previousversions)
target_include_directories(tst_previousversions PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_previousversions PRIVATE Qt::Test)

# The zip a .qetz project is stored in: round trip, same bytes twice,
# unsafe entry names refused (sources/container/qetzip.*, bundled miniz).
add_executable(
  tst_qetzip
  tst_qetzip.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_qetzip COMMAND tst_qetzip)
target_include_directories(tst_qetzip PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_qetzip PRIVATE Qt::Test)

# List exports as an Excel workbook (#1990): labels such as -K1 stay text.
add_executable(
  tst_xlsxexport
  tst_xlsxexport.cpp
  ${QET_DIR}/sources/bomexport.cpp
  ${QET_DIR}/sources/xlsxexport.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_xlsxexport COMMAND tst_xlsxexport)
target_include_directories(tst_xlsxexport PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_xlsxexport PRIVATE Qt::Test Qt::Sql Qt::Xml)

# A project split into the parts of a .qetz and joined back is the same
# document, on every example (and QET_CONTAINER_CORPUS if set).
add_executable(
  tst_qetcontainer
  tst_qetcontainer.cpp
  ${QET_DIR}/sources/container/qetcontainer.cpp
  ${QET_DIR}/sources/container/qetcontainerdb.cpp
  ${QET_DIR}/sources/container/qetzip.cpp
  ${QET_DIR}/sources/container/miniz/miniz.c)
add_test(NAME tst_qetcontainer COMMAND tst_qetcontainer)
target_include_directories(tst_qetcontainer PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_qetcontainer PRIVATE Qt::Test Qt::Xml SQLite3::SQLite3)
target_compile_definitions(tst_qetcontainer PRIVATE
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\""
  "QET_FORMAT_SPEC=\"${QET_DIR}/sources/container/QETZ-FORMAT.md\"")

# A right-aligned report text emptied and set again while lazy folios are
# built is saved where it was (F119): the real binary's --run on
# fixtures/report_text_late_folio.qet, lazily and with every folio built.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_reporttextlatefolio
    tst_reporttextlatefolio.cpp)
  add_test(NAME tst_reporttextlatefolio COMMAND tst_reporttextlatefolio)
  add_dependencies(tst_reporttextlatefolio qelectrotech)
  target_link_libraries(tst_reporttextlatefolio PRIVATE Qt::Test)
  target_compile_definitions(tst_reporttextlatefolio PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\"")
endif()

# A save with lazy folios equals one with every folio built (discussion
# #1440): the same edits made twice on industrial.qet and affuteuse_250h.qet,
# as .qet and as .qetz, and the saved files compared. The real binary's --run
# and --resave.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_lazysaveparity
    tst_lazysaveparity.cpp
    ${QET_DIR}/sources/container/qetzip.cpp
    ${QET_DIR}/sources/container/miniz/miniz.c)
  add_test(NAME tst_lazysaveparity COMMAND tst_lazysaveparity)
  add_dependencies(tst_lazysaveparity qelectrotech)
  target_include_directories(tst_lazysaveparity PRIVATE ${QET_DIR}/sources)
  target_link_libraries(tst_lazysaveparity PRIVATE Qt::Test SQLite3::SQLite3)
  target_compile_definitions(tst_lazysaveparity PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# Closing a modified project with Discard left it in the project tree, with
# items for its freed sheets; a click on one crashed (forum topic 3215).
qet_add_app_test(tst_elementspanelclosedproject tst_elementspanelclosedproject.cpp)

# A project closed before the element collection panel's first load, or during
# a load, stayed in the collection and the next reload read the freed project.
qet_add_app_test(tst_collectionclosedproject tst_collectionclosedproject.cpp)

# A second QElectroTech writes to the shared element cache at once instead of
# waiting for the first to close (#1571).
qet_add_app_test(tst_elementcachelock tst_elementcachelock.cpp)

# The working copy: the project database in a file, committed after each
# edit; killed at random moments, it holds every edit finished, and a clean
# exit leaves nothing. QET-SQL-FORMAT S3z2.
if(QET_HAS_SCRIPTING)
  add_executable(
    tst_workingcopy
    tst_workingcopy.cpp)
  add_test(NAME tst_workingcopy COMMAND tst_workingcopy)
  add_dependencies(tst_workingcopy qelectrotech)
  target_link_libraries(tst_workingcopy PRIVATE Qt::Test Qt::Xml)
  # It runs 8 QElectroTech at once: counted as 8 of ctest -j8's slots, so it
  # does not slow the other tests past their own time limits.
  math(EXPR qet_workingcopy_timeout "1800 * ${qet_test_timeout_scale}")
  math(EXPR qet_workingcopy_function_timeout "1500000 * ${qet_test_timeout_scale}")
  set_tests_properties(tst_workingcopy PROPERTIES TIMEOUT ${qet_workingcopy_timeout} PROCESSORS 8
    ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=${qet_workingcopy_function_timeout}")
  target_compile_definitions(tst_workingcopy PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")
endif()

# The working copy in the editor: in the data folder, a change outside the
# undo stack committed within 2 s, deleted on close. QET-SQL-FORMAT S3z2.
qet_add_app_test(tst_workingcopypoll tst_workingcopypoll.cpp)
target_link_libraries(tst_workingcopypoll PRIVATE Qt::Xml)
target_compile_definitions(tst_workingcopypoll PRIVATE
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\"")

# The status bar: the grid step with its menu, a magnet for snapping, the
# zoom with fixed ones.
qet_add_app_test(tst_statusgridzoom tst_statusgridzoom.cpp)

# The shaded lines from a dragged symbol's terminals: on by default, none
# with the setting off.
qet_add_app_test(tst_terminalhelplines tst_terminalhelplines.cpp)
# While placing, the folio knows the symbol that follows the mouse: the
# crosshair leaves it out, so a corner turned by Space stays visible.
qet_add_app_test(tst_pendingelement tst_pendingelement.cpp)
# A file handed over while a project is read waits for it, instead of being
# read inside it and crashing on the closed progress dialog (#1978).
qet_add_app_test(tst_openwhilereading tst_openwhilereading.cpp)

# Which working copies a QElectroTech that did not close normally left are
# offered at the next start, and which are deleted. QET-SQL-FORMAT S3z3.
add_executable(
  tst_workingcopyrecovery
  tst_workingcopyrecovery.cpp
  ${QET_DIR}/sources/dataBase/workingcopyrecovery.cpp)
add_test(NAME tst_workingcopyrecovery COMMAND tst_workingcopyrecovery)
target_link_libraries(tst_workingcopyrecovery PRIVATE Qt::Test Qt::Sql)

# A project saved as one database file, .qetdb (experimental): what the file
# is, that it gives the project back, that an unreadable one is refused and
# that a failed save keeps the previous file. QET-SQL-FORMAT S4a.
add_executable(
  tst_qetdbfile
  tst_qetdbfile.cpp
  ${QET_DIR}/sources/dataBase/qetparity.cpp)
add_test(NAME tst_qetdbfile COMMAND tst_qetdbfile)
add_dependencies(tst_qetdbfile qelectrotech)
target_link_libraries(tst_qetdbfile PRIVATE Qt::Test Qt::Sql Qt::Concurrent)
target_compile_definitions(tst_qetdbfile PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# The repair data of a .qetdb: lost pages rebuilt exactly up to the parity,
# one more reported, the same bytes as the prototype. QETDB-S4C-PLAN.md P1.
add_executable(
  tst_qetparity
  tst_qetparity.cpp
  ${QET_DIR}/sources/dataBase/qetparity.cpp)
add_test(NAME tst_qetparity COMMAND tst_qetparity)
target_link_libraries(tst_qetparity PRIVATE Qt::Test Qt::Concurrent)

# The repair data of a .qetdb against parity.py's kinds of damage, through
# --qetdb-repair: what it covers comes back exactly, the rest is refused,
# another program's writes are not damage. QETDB-S4C-PLAN.md P6.
add_executable(
  tst_qetdbparity
  tst_qetdbparity.cpp)
add_test(NAME tst_qetdbparity COMMAND tst_qetdbparity)
add_dependencies(tst_qetdbparity qelectrotech)
target_link_libraries(tst_qetdbparity PRIVATE Qt::Test Qt::Sql)
target_compile_definitions(tst_qetdbparity PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# --query: one read-only query over several projects through the public
# qet_ views; their columns, refused writes, the same rows from .qet, .qetz
# and .qetdb. QETDB-S10 Q1 + Q2.
add_executable(
  tst_cliquery
  tst_cliquery.cpp)
add_test(NAME tst_cliquery COMMAND tst_cliquery)
add_dependencies(tst_cliquery qelectrotech)
target_link_libraries(tst_cliquery PRIVATE Qt::Test Qt::Sql)
target_compile_definitions(tst_cliquery PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# --export-links writes a workbook for .xlsx, --export-nets refuses one
# (issue #2220). Runs the real binary.
add_executable(tst_clilinksnets tst_clilinksnets.cpp)
add_test(NAME tst_clilinksnets COMMAND tst_clilinksnets)
add_dependencies(tst_clilinksnets qelectrotech)
target_link_libraries(tst_clilinksnets PRIVATE Qt::Test)
target_compile_definitions(tst_clilinksnets PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# --folio-group / --folio-subgroup: an export limited to one folio group
# (issue #730). Runs the real binary.
add_executable(
  tst_cliexportgroup
  tst_cliexportgroup.cpp)
add_test(NAME tst_cliexportgroup COMMAND tst_cliexportgroup)
add_dependencies(tst_cliexportgroup qelectrotech)
target_link_libraries(tst_cliexportgroup PRIVATE Qt::Test)
target_compile_definitions(tst_cliexportgroup PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# --export-svg and --export-pdf draw a folio as --export-png does on a 96
# dpi screen and on a 72 dpi one, as on macOS (#2164). Runs the real binary.
add_executable(tst_cliexportscale tst_cliexportscale.cpp)
foreach(dpi 96 72)
  add_test(NAME tst_cliexportscale_${dpi}dpi COMMAND tst_cliexportscale)
  set_tests_properties(tst_cliexportscale_${dpi}dpi PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FONT_DPI=${dpi}")
endforeach()
add_dependencies(tst_cliexportscale qelectrotech)
target_link_libraries(tst_cliexportscale PRIVATE Qt::Test Qt::Gui Qt::Svg)
if(QET_HAS_QTPDF)
  target_link_libraries(tst_cliexportscale PRIVATE Qt6::Pdf)
endif()
target_compile_definitions(tst_cliexportscale PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# A .qetdb survives a kill during its save, a sync tool copying it during
# its save, a full disk and a missing folder; damaged files never crash
# QElectroTech. QET-SQL-FORMAT S5.
add_executable(
  tst_qetdbrobust
  tst_qetdbrobust.cpp)
add_test(NAME tst_qetdbrobust COMMAND tst_qetdbrobust)
math(EXPR qet_qetdbrobust_timeout "900 * ${qet_test_timeout_scale}")
set_tests_properties(tst_qetdbrobust PROPERTIES TIMEOUT ${qet_qetdbrobust_timeout})
add_dependencies(tst_qetdbrobust qelectrotech)
target_link_libraries(tst_qetdbrobust PRIVATE Qt::Test Qt::Sql)
target_compile_definitions(tst_qetdbrobust PRIVATE
  "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
  "QET_EXAMPLES_DIR=\"${QET_DIR}/examples\""
  "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")

# A project is of one kind for good: File > New without automatic
# connections, File > New project with automatic connections with them.
qet_add_app_test(tst_newprojectkind tst_newprojectkind.cpp)
# Upright symbol texts read from bottom to top, when the setting asks.
qet_add_app_test(tst_uprighttexts tst_uprighttexts.cpp)
target_compile_definitions(tst_uprighttexts PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")

# What the status bar says an item of a folio is: a symbol with its label
# and name, a text of a symbol, a free text, a wire, a shape...
qet_add_app_test(tst_itemdescription tst_itemdescription.cpp)
# The selection properties dock scrolls its editors in a low window rather
# than its smallest height pushing the dock below over its last rows.
qet_add_app_test(tst_propertiesdockscroll tst_propertiesdockscroll.cpp)
# Dragging a symbol's text moves the symbol, Shift+drag the text, or the
# other way round with "Drag symbol texts without holding Shift" (#1576).
qet_add_app_test(tst_dragtextswithoutshift tst_dragtextswithoutshift.cpp)
# Potential types (#1539): a project that asks for it draws a conductor in the
# colour, line style and width of its potential type.
qet_add_app_test(tst_potentialtypes tst_potentialtypes.cpp)
# The potential type chosen on the toolbar for the next conductors drawn: given
# to new wires only, and in a project whose conductors choose their own type.
qet_add_app_test(tst_nextpotentialtype tst_nextpotentialtype.cpp)
# The form of a terminal (through terminal, multi-level one...): a second
# choice beside the function type, saved and loaded apart from it, unset in
# every symbol written before the list existed.
qet_add_app_test(tst_terminalform tst_terminalform.cpp)
# The stage of a terminal within its block (0 at the foot, the PE of a
# multi-level one): saved with the strip, kept in order foot first, and a
# number which does not continue the block before it starts a new one.
qet_add_app_test(tst_terminalstage tst_terminalstage.cpp)
target_compile_definitions(tst_terminalstage PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")
# The Check panel (#1878 B1): every check at once, each finding shown on
# its folio; wires over the limit and repeated terminal names are new.
qet_add_app_test(tst_projectcheck tst_projectcheck.cpp)
# Check while drawing: only what the last edits brought in is reported.
qet_add_app_test(tst_livecheck tst_livecheck.cpp)
# The Check panel's own checks: the circuit read as a graph of its
# potentials (interlocks, self-holding, wire protection, RCDs), contacts
# with no coil, devices with no label, and their corrections (CheckFixes).
qet_add_app_test(tst_circuitcheck tst_circuitcheck.cpp)
# The choices of the checks kept in the project (#1878 B12), and each
# check switched off or a finding accepted for the project (#1878 B8).
qet_add_app_test(tst_checksettings tst_checksettings.cpp)
target_compile_definitions(tst_checksettings PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# potential_view: one row per potential (wires, terminals, folios, wire
# numbers, more than one number), as QElectroTech groups the wires.
qet_add_app_test(tst_potentialview tst_potentialview.cpp)
# Check open wire ends (#1878 B2): wires that run to an unlinked folio
# report, into a junction on one side only, or reach one symbol terminal.
qet_add_app_test(tst_openwireends tst_openwireends.cpp)
target_compile_definitions(tst_openwireends PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# Branches between strip terminals (#1878 B4): a junction on a wire between
# two terminal strip terminals, with a third wire going off it.
qet_add_app_test(tst_terminalbranches tst_terminalbranches.cpp)
target_compile_definitions(tst_terminalbranches PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples")
# Chained folio reports: what two reports must share to be chained
# together is the project's choice -- the labels they carry, or the
# function of the wires their terminals hold.
qet_add_app_test(tst_chainedreportkey tst_chainedreportkey.cpp)
# What a text of a folio report reads: its own wire, the wire of the
# report it is linked to, or the wire behind a bridge landed on it.
qet_add_app_test(tst_reporttextsource tst_reporttextsource.cpp)
# Star folio reports (one report linked to every report of its name on
# the other folios) and pair cross-references (a contact drawn once more,
# left out of its master's contact mirror): links, undo, save and load.
qet_add_app_test(tst_starandpairxref tst_starandpairxref.cpp)

# A star folio report joins the wires of all its partners into one potential.
qet_add_app_test(tst_starpotential tst_starpotential.cpp)

# A core of a cable: section, colour and type are locked in the dialog and
# show a small sign saying why, so an edit cannot write over the cable
qet_add_app_test(tst_cablelockedfields tst_cablelockedfields.cpp)
# IEC 60757 wire colour codes: a code picked from the list sets the colour
# text and the drawing (green-yellow striped); typed text stays text.
qet_add_app_test(tst_conductorcolorcodes tst_conductorcolorcodes.cpp)
# The setting that outlines white and very pale wires in black, so they
# show on a white folio; off by default.
qet_add_app_test(tst_outlinelightwires tst_outlinelightwires.cpp)

# A function separated terminal block: a new wire on one side takes what
# the separation lets through from the other -- the voltage / protocol and
# the drawing -- and a new number of its own.
qet_add_app_test(tst_functionseparation tst_functionseparation.cpp)
# The conductor's text at each end, along the wire.
qet_add_app_test(tst_conductorendlabels tst_conductorendlabels.cpp)
# Wire numbers by pattern: fields, settings kept with the project, and
# the numbers given in fixed and in recalculate mode.
qet_add_app_test(tst_wirenumberpattern tst_wirenumberpattern.cpp)

# Settings for every test. get_property(... TESTS) only sees the tests added
# so far, so they wait for the end of this file: a test takes them wherever
# it is listed. cmake_language(DEFER) needs CMake 3.19, and without
# ENVIRONMENT_MODIFICATION (3.22) only the warning below is left.
function(qet_apply_test_settings)
  # MSVC: the tests need Qt's DLLs, and a Visual Studio build does not put
  # Qt's bin folder on PATH. ENVIRONMENT_MODIFICATION puts it in front of
  # PATH for every test and keeps the ENVIRONMENT each test sets
  # (QT_QPA_PLATFORM=offscreen, ...); it needs CMake 3.22.
  if(MSVC)
    get_property(qet_qttests DIRECTORY PROPERTY TESTS)
    if(CMAKE_VERSION VERSION_LESS 3.22)
      message(WARNING
        "CMake ${CMAKE_VERSION} cannot add Qt's bin folder to the tests' PATH "
        "(ENVIRONMENT_MODIFICATION needs 3.22): put it on PATH before running "
        "ctest.")
    elseif(qet_qttests)
      set_property(TEST ${qet_qttests} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
  endif()

  # Windows: a program without a console sends Qt's messages, and with them
  # QtTest's report, to the debugger, so ctest --output-on-failure showed
  # nothing. QT_FORCE_STDERR_LOGGING sends them to stderr, where ctest reads
  # them. ENVIRONMENT_MODIFICATION keeps the ENVIRONMENT each test sets; it
  # needs CMake 3.22.
  if(WIN32 AND NOT CMAKE_VERSION VERSION_LESS 3.22)
    get_property(qet_qttests DIRECTORY PROPERTY TESTS)
    if(qet_qttests)
      set_property(TEST ${qet_qttests} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "QT_FORCE_STDERR_LOGGING=set:1")
    endif()
  endif()

  # MSVC: its Debug libraries make QElectroTech five to eight times slower,
  # and some tests run scripts that then pass QElectroTech's 30 s script limit.
  # QET_SCRIPT_TIMEOUT_MS gives them 300 s. Needs CMake 3.22, as above.
  if(MSVC AND NOT CMAKE_VERSION VERSION_LESS 3.22)
    get_property(qet_qttests DIRECTORY PROPERTY TESTS)
    if(qet_qttests)
      set_property(TEST ${qet_qttests} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "QET_SCRIPT_TIMEOUT_MS=set:300000")
    endif()
  endif()

  # The tests' own time limits, scaled as ctest's are (see
  # qet_test_timeout_scale above), and QtTest's limit for one test function,
  # 300 s by default, unless a test sets its own (scaled where it is set).
  # Needs CMake 3.22, as above.
  if(qet_test_timeout_scale GREATER 1 AND NOT CMAKE_VERSION VERSION_LESS 3.22)
    math(EXPR qet_test_function_timeout "300000 * ${qet_test_timeout_scale}")
    get_property(qet_qttests DIRECTORY PROPERTY TESTS)
    foreach(qet_qttest IN LISTS qet_qttests)
      set_property(TEST ${qet_qttest} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "QET_TEST_TIMEOUT_SCALE=set:${qet_test_timeout_scale}")
      get_test_property(${qet_qttest} ENVIRONMENT qet_test_env)
      if(NOT qet_test_env MATCHES "QTEST_FUNCTION_TIMEOUT=")
        set_property(TEST ${qet_qttest} APPEND PROPERTY ENVIRONMENT_MODIFICATION
          "QTEST_FUNCTION_TIMEOUT=set:${qet_test_function_timeout}")
      endif()
    endforeach()
  endif()
endfunction()
if(CMAKE_VERSION VERSION_LESS 3.19)
  qet_apply_test_settings()
else()
  cmake_language(DEFER CALL qet_apply_test_settings)
endif()

# Built without KDE Frameworks, the colour buttons are QElectroTech's own:
# in every style they show their colour as it is, with its name readable.
if(NOT BUILD_WITH_KF)
  add_executable(tst_nokdecolorbutton tst_nokdecolorbutton.cpp
    ${QET_DIR}/sources/ui/nokde/kcolorbutton.cpp
    ${QET_DIR}/sources/ui/nokde/kcolorbutton.h)
  add_test(NAME tst_nokdecolorbutton COMMAND tst_nokdecolorbutton)
  set_tests_properties(tst_nokdecolorbutton PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  target_include_directories(tst_nokdecolorbutton PRIVATE
    ${QET_DIR}/sources/ui/nokde)
  target_link_libraries(tst_nokdecolorbutton PRIVATE Qt::Test Qt::Widgets)
endif()

# The folio properties dialog's paper size: choosing A4, A3 and A4 again
# must give the first A4 back (issue 1662). QETApp and the title block
# are stubbed in the test.
add_executable(
  tst_borderpropertiespaper
  tst_borderpropertiespaper.cpp
  ${QET_DIR}/sources/ui/borderpropertieswidget.cpp
  ${QET_DIR}/sources/ui/borderpropertieswidget.h
  ${QET_DIR}/sources/borderproperties.cpp)
add_test(NAME tst_borderpropertiespaper COMMAND tst_borderpropertiespaper)
set_tests_properties(tst_borderpropertiespaper PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
target_include_directories(tst_borderpropertiespaper PRIVATE ${QET_DIR}/sources ${QET_DIR}/sources/ui)
target_link_libraries(tst_borderpropertiespaper PRIVATE Qt::Test Qt::Widgets Qt::Xml Qt::Svg Qt::Sql Qt::PrintSupport Qt::Concurrent pugixml::pugixml)

# Built without KDE Frameworks, the colour lists are QElectroTech's own:
# each colour shows a square of the colour beside its name.
if(NOT BUILD_WITH_KF)
  add_executable(tst_nokdecolorcombo tst_nokdecolorcombo.cpp
    ${QET_DIR}/sources/ui/nokde/kcolorcombo.cpp
    ${QET_DIR}/sources/ui/nokde/kcolorcombo.h)
  add_test(NAME tst_nokdecolorcombo COMMAND tst_nokdecolorcombo)
  set_tests_properties(tst_nokdecolorcombo PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  target_include_directories(tst_nokdecolorcombo PRIVATE
    ${QET_DIR}/sources/ui/nokde)
  target_link_libraries(tst_nokdecolorcombo PRIVATE Qt::Test Qt::Widgets)
endif()

# The title block recorded for the screen shows what is drawn, and a change
# of the folio's data reaches the screen
qet_add_app_test(tst_titleblockcache tst_titleblockcache.cpp)
# A properties dialog given its own key remembers its size apart from the
# others of its editor (a PLC master's element dialog opens much wider).
# It can be moved off the drawing on every system (bugtracker #275).
qet_add_app_test(tst_propertieseditordialog tst_propertieseditordialog.cpp)
# A list table reopens at the width it was saved with
qet_add_app_test(tst_tablereopen tst_tablereopen.cpp)

# An embedded symbol's location written as "project<id>+embed://..." was read
# back only for one-digit ids: from the eleventh project opened, editing an
# embedded symbol or placing one silently failed (#1958).
qet_add_app_test(tst_projectidlocation tst_projectidlocation.cpp)
# The library listing (#1878 A8): a row per symbol and macro of a
# collection folder, with its terminal names and class letter.
qet_add_app_test(tst_librarylisting tst_librarylisting.cpp)
target_compile_definitions(tst_librarylisting PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")
# IEC 61082-1 (7.1.3.1): the angled T symbols of the library are junctions
# whose chain names the devices the 45 degree stroke shows wired together.
qet_add_app_test(tst_thrujunctions tst_thrujunctions.cpp)
target_compile_definitions(tst_thrujunctions PRIVATE
  QET_ELEMENTS_DIR="${QET_DIR}/elements")
# Label lists for printers (#1878 A7): device tags, terminal markers, cable
# and wire numbers, one per line, read from the project database.
qet_add_app_test(tst_labellistexport tst_labellistexport.cpp)
target_compile_definitions(tst_labellistexport PRIVATE
  QET_EXAMPLES_DIR="${QET_DIR}/examples"
  QET_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
# Part import of manufacturer data in EPLAN formats: a DXF package, a
# single DXF with black-box frames, the part data of an .edz, and the
# fingerprint that keeps elements edited since their import.
qet_add_app_test(tst_eplanpartimport tst_eplanpartimport.cpp)
# The import of EPLAN parts (.edz) in depth: packages of several parts,
# part data and connection points, all representation types of a macro,
# its pictures, the product picture and the import dialog.
qet_add_app_test(tst_edzimport tst_edzimport.cpp)
# Cabinet layout in 2D: mounting surfaces, DIN rails, ducts, cut-outs,
# devices and terminal strips drawn to scale, their holes, the DXF of the
# drilling pattern, undo, the properties panel and the script API; the heat
# balance of the enclosure (Cabinet layout > Heat balance of the enclosure).
qet_add_app_test(tst_panellayout tst_panellayout.cpp)
# Cabinet layout in 3D: bodies from the sizes of the layout, the glTF file,
# the picture of the view, a STEP model assigned to a device (read only
# with Open CASCADE; the test writes its own model), the script API.
qet_add_app_test(tst_panel3d tst_panel3d.cpp)
# A script sets a folio's title block date: the exportDate() vocabulary
# ("yyyyMMdd", "today", "now", "null"), one undo per set, save/reload.
qet_add_app_test(tst_foliodate tst_foliodate.cpp)
# A script sets one wire of a potential, adds a text with a size, bold and an
# alignment, puts a title block template in the project from its XML and sets
# custom title block fields: one undo step each, kept by the saved file.
qet_add_app_test(tst_scripttexttitleblock tst_scripttexttitleblock.cpp)
# File > Import sPlan schematic: target, command line, progress and result
# of the import program, and the menu command (tools/splan_import has the
# tests of the translation itself).
qet_add_app_test(tst_splanimportdialog tst_splanimportdialog.cpp)
target_compile_definitions(tst_splanimportdialog PRIVATE
  QET_SPLAN_SCRIPT="${QET_DIR}/tools/splan_import/splan_to_qet.py")
# File > Import WSCAD project: the sPlan import dialog in its WSCAD kind
# (project folder, target, arguments, progress, menu command).
qet_add_app_test(tst_wscadimportdialog tst_wscadimportdialog.cpp)
target_compile_definitions(tst_wscadimportdialog PRIVATE
  QET_WSCAD_SCRIPT="${QET_DIR}/tools/wscad_import/wscad_to_qet.py")
# The file type Save As starts on for a new project: .qetdb by default.
qet_add_app_test(tst_defaultprojectformat tst_defaultprojectformat.cpp)
# Format painter for shapes, cables, and direct text items.
qet_add_app_test(tst_formatpainter tst_formatpainter.cpp)
# Element editor: the <image> part of a symbol, drawn in its box, turned,
# mirrored and flipped with the selection, saved and read back.
qet_add_app_test(tst_partimage tst_partimage.cpp)

if(QET_HAS_SCRIPTING)
  add_executable(tst_scriptcable tst_scriptcable.cpp)
  add_test(NAME tst_scriptcable COMMAND tst_scriptcable)
  add_dependencies(tst_scriptcable qelectrotech)
  target_link_libraries(tst_scriptcable PRIVATE Qt::Test)
  target_compile_definitions(tst_scriptcable PRIVATE
    "QET_TEST_BINARY_PATH=\"$<TARGET_FILE:qelectrotech>\""
    "QET_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\""
    "QET_ELEMENTS_DIR=\"${QET_DIR}/elements\"")
endif()
# Forum topic 3274: a dragged wire segment no longer leaves a dead-end stub
# sticking out of the terminal it was dragged level with or past.
qet_add_app_test(tst_conductorstub tst_conductorstub.cpp)

# The project setting that lets a wire turn right at a terminal, without the
# straight piece out of it: routing, editing, saving, the project page.
qet_add_app_test(tst_wireends tst_wireends.cpp)

# Roadmap item 8: a wire routed automatically saved with its path (<routed>),
# drawn as saved while its ends are the same, routed again on a move or reset.
qet_add_app_test(tst_routedwirepath tst_routedwirepath.cpp)
# The project setting that keeps the corners of a shaped wire when a symbol
# moves (WireRoute): drag, undo, cancel, reopen, switch on and off.
qet_add_app_test(tst_wireroutes tst_wireroutes.cpp)

# A wire on terminals without a uuid, saved by their number, comes back from a
# .qetz as from a .qet: the lists of terminals it needs stay in the folio.
qet_add_app_test(tst_terminalswithoutuuid tst_terminalswithoutuuid.cpp)

# Distribute horizontally / vertically (#1069 stage 3) on a real folio.
qet_add_app_test(tst_aligndistribute tst_aligndistribute.cpp)

# "Align to this item" (#1069 stage 2b): the clicked symbol stays, the rest line up on it.
qet_add_app_test(tst_alignreference tst_alignreference.cpp)

# Circuit types and instances (IEC 61082-1 11.2, discussion #2207): a type
# made of a selection, instances drawn from it with their own designation
# and value set, kept by .qet, .qetz and .qetdb, detached as ordinary drawing.
qet_add_app_test(tst_circuittypes tst_circuittypes.cpp)

# wirelanes.h is header-only: lanes for wires that run on top of each other.
add_executable(tst_wirelanes tst_wirelanes.cpp)
add_test(NAME tst_wirelanes COMMAND tst_wirelanes)
target_include_directories(tst_wirelanes PRIVATE ${QET_DIR}/sources)
target_link_libraries(tst_wirelanes PRIVATE Qt::Test Qt::Gui)

# Edit > Align > Separate overlapping wires, on a folio.
qet_add_app_test(tst_separatewires tst_separatewires.cpp)

# The boxes of a cabinet layout (part 2 of #1400): a box has the size of
# its device at the folio's scale, follows the device, is an orphan once
# the device is gone, and is saved, pasted, moved and undone like any
# other drawing.
qet_add_app_test(tst_cabinetlayout tst_cabinetlayout.cpp)

# The DXF paint engine (review of #2380): a fill without outline is kept,
# an open path stays open, and a drawing layer's colour applies to all.
qet_add_app_test(tst_dxfpaintengine tst_dxfpaintengine.cpp)

# A wire whose text is off stays without text when the folio shows one
# text per potential.
qet_add_app_test(tst_conductorhiddentext tst_conductorhiddentext.cpp)
