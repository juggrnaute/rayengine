# FSR 3.1 on Linux: AMD ships no library for it, so libray_fsr31.so is built from AMD's source (MIT), unchanged: the files
# below, from the same version of the SDK as the Windows libraries. What isn't AMD's is in src/fsr: the gaps Microsoft's
# compiler filled (Compat.h), the library's functions (Entry.cpp) and the compiled shaders (Shaders.bin, made by
# tools/fsr/pack_shaders.py, so building the engine needs no other shader compiler). Found out and checked 2026-12-20:
# docs/plans/raydenoiser-engine.md, "AMD FSR 3.1 as the other enlarging".

set(RAY_FSR_LINUX_FILES
    "ffx-api/include/ffx_api/ffx_api.h|408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561"
    "ffx-api/include/ffx_api/ffx_api.hpp|42470189c0241feca12eed959cf90ade15806bb9ecc578b65f8c20ca9365c34d"
    "ffx-api/include/ffx_api/ffx_api_types.h|dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe"
    "ffx-api/include/ffx_api/ffx_framegeneration.h|344936dccf49267d4421d1d74dc6db617d0a83c5a9f5991841325e812a38f127"
    "ffx-api/include/ffx_api/ffx_upscale.h|1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1"
    "ffx-api/include/ffx_api/ffx_upscale.hpp|6451754c2539a7e991429a7bd8365bb848f51abebad1982715f345989cc0a234"
    "ffx-api/include/ffx_api/vk/ffx_api_vk.h|a50a8d5ff5689a10a6ce378f2df5569fd880c89ec46e8356aaf35eb40512edd9"
    "ffx-api/src/backends.cpp|877d505a1c2b624c56434c4705c341ff78c0c27493c9a26b0ee01c89b2e5e0b8"
    "ffx-api/src/backends.h|b93c7c41d33e68e50f8bac708780cb42ac9ec53297b15facdf86c7af1f2e7621"
    "ffx-api/src/ffx_provider.h|22adce3eda551c1cc9ed7ad83fe82d6028c80ceabac73686acecb0f0d9700f6b"
    "ffx-api/src/ffx_provider_fsr3upscale.cpp|fed6c5669e2b684f84259b55229b16872ba7a090ef9a656409bfe15430ffd5b8"
    "ffx-api/src/ffx_provider_fsr3upscale.h|3369566775ddf786c232a13ce49fdfaccc7af445f42571a6b5569ec5dbbd1722"
    "ffx-api/src/validation.cpp|1479ceef4d30e15b61a3f25c52fe4f7f1485664f9ca90ca4ae1403f323443430"
    "ffx-api/src/validation.h|a12e1a62a87597eb47b2aa86d289de61a9a32eb62a63d6c8943f9ff3cacb167a"
    "sdk/include/FidelityFX/gpu/ffx_common_types.h|a19560f837c09f0c990e98b5925b731135d908e372af41c5895cbfa70cc9e5c8"
    "sdk/include/FidelityFX/gpu/ffx_core.h|e439aa5f516b2d2ebf070ff1d24561f04fa5f00262a2e4f760764a7d07de7997"
    "sdk/include/FidelityFX/gpu/ffx_core_cpu.h|bdb58574cf3ba80803c4198b4661e3a1cd63c877d59833f22bf15962b164a7fe"
    "sdk/include/FidelityFX/gpu/frameinterpolation/ffx_frameinterpolation_resources.h|aa9daea4d768cdc014de54bd42890673ffdef2d7d8cf796c986c2b873ad98ac9"
    "sdk/include/FidelityFX/gpu/fsr1/ffx_fsr1.h|5d608d9d0645da03a3aa6c729c5ad990c6f222053eab850b8e218607c1baaa9d"
    "sdk/include/FidelityFX/gpu/fsr2/ffx_fsr2_resources.h|455fda0de148f4e2d31f3a10151d0d5312e811fc7f5e5ebdd3acba192abfac0a"
    "sdk/include/FidelityFX/gpu/fsr3/ffx_fsr3_resources.h|3e1e2018b140f078330570313b27fb4a6e99caf8a874ff1a0484795180a64408"
    "sdk/include/FidelityFX/gpu/fsr3upscaler/ffx_fsr3upscaler_callbacks_hlsl.h|85d6250e9b89d431167e98400e6e2db64227769b393c97ca6aad077581179114"
    "sdk/include/FidelityFX/gpu/fsr3upscaler/ffx_fsr3upscaler_common.h|4898aa014fef875d3644b9b3bed03f31a963349e17ad553198f87ae8af82cb3f"
    "sdk/include/FidelityFX/gpu/fsr3upscaler/ffx_fsr3upscaler_resources.h|10c6f7619a6c1ff9983fdff9bac565789b1cda52f97ef60b491498223e7b7097"
    "sdk/include/FidelityFX/gpu/spd/ffx_spd.h|d276f32ee18948cb053c991f3c8821f9664c93f12cb2483dd2978f333bca67b2"
    "sdk/include/FidelityFX/host/backends/vk/ffx_vk.h|75343f8508cfa609bd79a7deddf2df572f0ff876ead8b5ddd1bd9c46f96f1459"
    "sdk/include/FidelityFX/host/ffx_assert.h|d64fb7b916773d2ac96903fc699e438099b8702ecf5ce7aba051bd7e0a109ee1"
    "sdk/include/FidelityFX/host/ffx_error.h|511ba2b3d99aaa3ac450de7c548244647df146939a7de105bd85713bde4a36c0"
    "sdk/include/FidelityFX/host/ffx_fsr3upscaler.h|686cf613f70a1b01a9fa1302fb15f896b86cf2a68b069b3f5f2b5c0bcd9ea15b"
    "sdk/include/FidelityFX/host/ffx_interface.h|0b012be0256c47663905e51fa31873f8bf2c5536c40211e1b01cf117eb5988d6"
    "sdk/include/FidelityFX/host/ffx_message.h|48c125292b054be1ad208e36b24fb174a9cae80a3fd780a2cb52c4674e6bf4fe"
    "sdk/include/FidelityFX/host/ffx_types.h|057535d46b7241bb25163a21dc4e59b0029f2d3da6a474b1c1028f921d5eb6f8"
    "sdk/include/FidelityFX/host/ffx_util.h|efe50400378277356116f0a3989ec69367b08aaae65892fdf3a4cf931a4c7bb8"
    "sdk/src/backends/shared/blob_accessors/ffx_fsr3upscaler_shaderblobs.cpp|a078056425c94ca52c1727e8dee6b2c8fca1fe4c2ad891eaed0cb5a5a6b585bf"
    "sdk/src/backends/shared/blob_accessors/ffx_fsr3upscaler_shaderblobs.h|8891aa48a3c515684f80ba17c004b3634439db101f10c09535b9cf3626395381"
    "sdk/src/backends/shared/ffx_shader_blobs.cpp|cdd8bd85bec136aca6c3dcb0e51ab7152b7af093445b14786a7ab7bd3b5c164a"
    "sdk/src/backends/shared/ffx_shader_blobs.h|d139f399b80ebf2f232c3fd64139edd1ea62f4d5f28ff144c3971fffdc5771a4"
    "sdk/src/backends/vk/ffx_vk.cpp|9fa430949184fadb357e6949d7564cf0f8e4653ead683a99755a6f15c4a76589"
    "sdk/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp|0b1f1227535971a818c6367f1c27f115db682aea4371fa0c15e8dbd3b0ba5764"
    "sdk/src/components/fsr3upscaler/ffx_fsr3upscaler_private.h|89935ce16720ce8b164538e886df29929716e947b47c72ca3243fed833286bdd"
    "sdk/src/shared/ffx_assert.cpp|c84efb3fe942e3c80b6a595cc68e580154d2380717a88f2ac37939e156b27952"
    "sdk/src/shared/ffx_breadcrumbs_list.cpp|fbe34fcdda7db272b7cdb97619ba4d800829fcbabd42cac6e9862d7f898de14a"
    "sdk/src/shared/ffx_breadcrumbs_list.h|06c6a58888cbb0d9a74b330682adf3ad0a50d4aea8bce8e69e52c2e5b9c724e6"
    "sdk/src/shared/ffx_message.cpp|96c5a2d576f0688aa77249bf9a85ff8ce3e85c874ccc3d7d4201693f95818811"
    "sdk/src/shared/ffx_object_management.cpp|607b93de58b16eaa891056b6664d719699c83f8ba9e039aa1a9e44fcecd1ab09"
    "sdk/src/shared/ffx_object_management.h|e388d1af28f4d3f7388e524257b9692be867884cff720414031d9768995bf223"
    "LICENSE.txt|82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a")

# The library, in bin/ beside the programs: the engine opens it as it runs (render/FsrUpscaler), and does without it if it
# isn't there.
function(ray_add_fsr_library)
    set(sdk "${RAY_FSR_DIR}/sdk")
    set(ours "${CMAKE_SOURCE_DIR}/src/fsr")
    set(made "${CMAKE_BINARY_DIR}/fsr-include")
    # The names AMD's code reads its shaders' tables by: all of them the one table.
    foreach(pass accumulate autogen_reactive debug_view luma_instability luma_pyramid prepare_inputs prepare_reactivity rcas
            shading_change shading_change_pyramid)
        foreach(kind "" _wave64 _16bit _wave64_16bit)
            file(CONFIGURE OUTPUT "${made}/ffx_fsr3upscaler_${pass}_pass${kind}_permutations.h"
                CONTENT "#include \"${ours}/ShaderTables.generated.h\"\n" @ONLY)
        endforeach()
    endforeach()
    # (AMD writes this one folder's name two ways, which are the same on Windows.)
    file(REMOVE_RECURSE "${made}/FidelityFx")
    file(CREATE_LINK "${sdk}/include/FidelityFX" "${made}/FidelityFx" SYMBOLIC)

    set(sources "${ours}/Entry.cpp")
    foreach(entry IN LISTS RAY_FSR_LINUX_FILES)
        string(REGEX REPLACE "[|].*" "" path "${entry}")
        if (path MATCHES "[.]cpp$")
            list(APPEND sources "${RAY_FSR_DIR}/${path}")
        endif()
    endforeach()
    add_library(RayFsr MODULE ${sources})
    set_target_properties(RayFsr PROPERTIES PREFIX "lib" OUTPUT_NAME ray_fsr31 CXX_STANDARD 20 CXX_VISIBILITY_PRESET hidden
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin" FOLDER "Third Party")
    set_source_files_properties("${ours}/Entry.cpp" PROPERTIES OBJECT_DEPENDS "${ours}/Shaders.bin")
    target_compile_definitions(RayFsr PRIVATE FFX_GCC FFX_BACKEND_VK FFX_FSR3UPSCALER RAY_FSR_SHADERS="${ours}/Shaders.bin")
    target_compile_options(RayFsr PRIVATE -w -include "${ours}/Compat.h")
    target_include_directories(RayFsr PRIVATE "${made}" "${RAY_FSR_DIR}/ffx-api/include" "${RAY_FSR_DIR}/ffx-api/src" "${sdk}/include"
        "${sdk}/src/shared" "${sdk}/src/components" "${sdk}/src/backends/shared")
    target_link_libraries(RayFsr PRIVATE Vulkan-Headers ${CMAKE_DL_LIBS})   # (the headers only: Entry.cpp)
    target_link_options(RayFsr PRIVATE -Wl,--no-undefined "-Wl,--version-script=${ours}/Exports.map")
    set_target_properties(RayFsr PROPERTIES LINK_DEPENDS "${ours}/Exports.map")
endfunction()
