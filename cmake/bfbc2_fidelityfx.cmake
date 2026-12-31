# AMD FSR upscaling (docs/Implementation/Upscaling.md).
#
# Fetches the headers and the signed DLLs that the upscalers for Direct3D 12 and
# Vulkan need from one pinned revision of AMD's FSR SDK 2.4.0. The DLLs hold FSR
# 4.1.2, 3.1 and 2.3 and must not be rebuilt: AMD's license allows redistributing
# only these files, with the notices in THIRD_PARTY_NOTICES.txt.
#
# Sets BFBC2_HAS_FSR, and with it BFBC2_FSR_INCLUDE_DIR and BFBC2_FSR_DLLS.

set(BFBC2_HAS_FSR OFF)
if(NOT WIN32 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64"
        OR CMAKE_CXX_FLAGS MATCHES "armv8")
    return()
endif()

set(_bfbc2_fsr_url
    "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/7539ae8b6568ad29ed78a753404351daf3b5cca7/Kits/FidelityFX")
set(_bfbc2_fsr_dir "${CMAKE_BINARY_DIR}/_deps/fsr-sdk-2.4.0")
set(_bfbc2_fsr_files
    "api/include/ffx_api.h=4d9dcf243ef5efbf03340a02f16b51a22053243a22e8a9a0b3ce91c26982b4bf"
    "api/include/ffx_api_types.h=53f07c113a9ba493f297656e4481b6539aed0afc9f3cc8da682aa477d270c46c"
    "api/include/dx12/ffx_api_dx12.h=c9afbc3c4c673723e9e5369a666f0ff54560543b5a93537f8ff453bf1c3bf530"
    "api/include/vk/ffx_api_vk.h=09ac1855bc4c2f711243d6982909385072ca3f8d30db44d1a82ee5bd637832ad"
    "upscalers/include/ffx_upscale.h=13091e7fe5fd9c82b1fb7c044b9f08f664d9653f599d2ea500738709236fca4d"
    "signedbin/amd_fidelityfx_loader_dx12.dll=e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb"
    "signedbin/amd_fidelityfx_upscaler_dx12.dll=aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace"
    "signedbin/amd_fidelityfx_loader_vk.dll=38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9"
    "signedbin/amd_fidelityfx_upscaler_vk.dll=4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7"
)
foreach(_bfbc2_fsr_entry IN LISTS _bfbc2_fsr_files)
    string(REPLACE "=" ";" _bfbc2_fsr_entry "${_bfbc2_fsr_entry}")
    list(GET _bfbc2_fsr_entry 0 _bfbc2_fsr_name)
    list(GET _bfbc2_fsr_entry 1 _bfbc2_fsr_hash)
    set(_bfbc2_fsr_path "${_bfbc2_fsr_dir}/${_bfbc2_fsr_name}")
    set(_bfbc2_fsr_have "")
    if(EXISTS "${_bfbc2_fsr_path}")
        file(SHA256 "${_bfbc2_fsr_path}" _bfbc2_fsr_have)
    endif()
    if(NOT _bfbc2_fsr_have STREQUAL _bfbc2_fsr_hash)
        message(STATUS "Fetching AMD FSR SDK file ${_bfbc2_fsr_name}")
        file(DOWNLOAD "${_bfbc2_fsr_url}/${_bfbc2_fsr_name}" "${_bfbc2_fsr_path}"
            TLS_VERIFY ON STATUS _bfbc2_fsr_status INACTIVITY_TIMEOUT 30)
        list(GET _bfbc2_fsr_status 0 _bfbc2_fsr_code)
        set(_bfbc2_fsr_have "")
        if(_bfbc2_fsr_code EQUAL 0)
            file(SHA256 "${_bfbc2_fsr_path}" _bfbc2_fsr_have)
        endif()
        if(NOT _bfbc2_fsr_have STREQUAL _bfbc2_fsr_hash)
            file(REMOVE "${_bfbc2_fsr_path}")
            message(WARNING
                "Could not fetch ${_bfbc2_fsr_name} of AMD's FSR SDK "
                "(${_bfbc2_fsr_status}). This build has no FSR 3 and 4. Configure "
                "again with a network connection, or set BFBC2_ENABLE_FSR=OFF.")
            return()
        endif()
    endif()
endforeach()

set(BFBC2_HAS_FSR ON)
set(BFBC2_FSR_INCLUDE_DIR "${_bfbc2_fsr_dir}")
set(BFBC2_FSR_DLLS
    "${_bfbc2_fsr_dir}/signedbin/amd_fidelityfx_loader_dx12.dll"
    "${_bfbc2_fsr_dir}/signedbin/amd_fidelityfx_upscaler_dx12.dll"
    "${_bfbc2_fsr_dir}/signedbin/amd_fidelityfx_loader_vk.dll"
    "${_bfbc2_fsr_dir}/signedbin/amd_fidelityfx_upscaler_vk.dll"
)
