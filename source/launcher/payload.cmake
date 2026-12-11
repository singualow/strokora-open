file(TO_CMAKE_PATH "${INPUT_DLL}" dll)
file(TO_CMAKE_PATH "${ICON_FILE}" icon)
file(WRITE "${OUTPUT_RC}" "#pragma code_page(65001)\n#include \"resources/resources.h\"\nSTROKORA_RESOURCE_LAUNCHER_ICON ICON \"${icon}\"\nSTROKORA_RESOURCE_DLL RCDATA \"${dll}\"\n")
