## miata simulator
##
## This is an automagically generated file. Do NOT EDIT.
## Any changes you make will be overwritten!!
##
## Make changes to the SIMH top-level makefile and then run the
## "cmake/generate.py" script to regenerate these files.
##
##     cd cmake; python -m generate --help
##
## ------------------------------------------------------------

if (HAVE_UNITY_FRAMEWORK AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit-tests/CMakeLists.txt")
  add_subdirectory(unit-tests)
endif ()

add_simulator(miata
    SOURCES
        miata_syslist.c
        miata_io.c
        ${ALPHAD}/alpha_cpu.c
        ${ALPHAD}/alpha_fpi.c
        ${ALPHAD}/alpha_fpv.c
        ${ALPHAD}/alpha_mmu.c
        ${ALPHAD}/alpha_sys.c
        ${ALPHAD}/alpha_ev5_cons.c
        ${ALPHAD}/alpha_ev5_pal.c
        ${ALPHAD}/alpha_ev5_tlb.c
        ${ALPHAD}/alpha_tulip.c
        ${ALPHAD}/alpha_periph.c
        ${ALPHAD}/alpha_storage.c
    INCLUDES
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${ALPHAD}
    FEATURE_FULL64
    LABEL miata
    PKG_FAMILY experimental
    TEST miata)
