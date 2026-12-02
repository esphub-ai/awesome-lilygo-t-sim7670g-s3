include(FetchContent)

FetchContent_Declare(esp_protocols_ap_to_pppos
    URL https://github.com/espressif/esp-protocols/archive/84c29095ad5631c21f479f928582568a6ab1a824.tar.gz
    URL_HASH SHA256=754922bfda5403731a31f27b66854d77c0347a4af51e31a82ac722dc97ae8557
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PATCH_COMMAND git apply --no-index --ignore-space-change --whitespace=nowarn "${CMAKE_CURRENT_LIST_DIR}/esphub.patch"
)
FetchContent_MakeAvailable(esp_protocols_ap_to_pppos)

set(_ap_dir "${esp_protocols_ap_to_pppos_SOURCE_DIR}/components/esp_modem/examples/ap_to_pppos/main")
set(ap_to_pppos_sources
    "${_ap_dir}/ap_to_pppos.c"
    "${_ap_dir}/network_dce.c"
)
set(ap_to_pppos_include_dirs
    "${_ap_dir}"
)
set_source_files_properties("${_ap_dir}/ap_to_pppos.c" PROPERTIES
    COMPILE_DEFINITIONS app_main=ap_to_pppos_upstream_main
)
