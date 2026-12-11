vcpkg_download_distfile(ng_ARCHIVE URLS "https://codeload.github.com/alandtse/CommonLibSSE-NG/tar.gz/8ffc2b74af015f837de53cc02b0cb470a15678e4" FILENAME "ng121-ng-8ffc2b74af015f837de53cc02b0cb470a15678e4.tar.gz" SHA512 a9024e40778c74ec025647132b59a27a35f5229a1fb6c69caad139b342f0a35588d6fee371e7f9212d84916b7ed98f65eacc595e3f94cc230cb9575834465f77)
vcpkg_extract_source_archive(ng_SOURCE ARCHIVE "${ng_ARCHIVE}")
vcpkg_download_distfile(openvr_ARCHIVE URLS "https://codeload.github.com/ValveSoftware/openvr/tar.gz/60eb187801956ad277f1cae6680e3a410ee0873b" FILENAME "ng121-openvr-60eb187801956ad277f1cae6680e3a410ee0873b.tar.gz" SHA512 bb85b4705e7095ac65df9969112b2df8930cee7917cc5f14231c5a0ffeed7a73ffa60727fd32f8786a403656f95a3ec0f80bf3ceabc5b8ede964aefb920bc718)
vcpkg_extract_source_archive(openvr_SOURCE ARCHIVE "${openvr_ARCHIVE}")
vcpkg_download_distfile(hde_ARCHIVE URLS "https://codeload.github.com/TsudaKageyu/minhook/tar.gz/c3fcafdc10146beb5919319d0683e44e3c30d537" FILENAME "ng121-hde-c3fcafdc10146beb5919319d0683e44e3c30d537.tar.gz" SHA512 72eede39e2a0ae5b9024769a9aad3878106526f434268b1cff0c1389a015656905b827449a05a5c16df47aa27cd6e4c28959368b710cc499d8cb9a04c53863a5)
vcpkg_extract_source_archive(hde_SOURCE ARCHIVE "${hde_ARCHIVE}")

set(SOURCE_PATH "${ng_SOURCE}")
file(COPY "${openvr_SOURCE}/" DESTINATION "${SOURCE_PATH}/extern/openvr")
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}" OPTIONS
 -DBUILD_TESTS=OFF -DENABLE_SKYRIM_SE=ON -DENABLE_SKYRIM_AE=ON -DENABLE_SKYRIM_VR=ON
 -DCOMMONLIB_PREBUILT=OFF -DCOMMONLIB_PREBUILT_DIR=
 "-DFETCHCONTENT_SOURCE_DIR_HDE64=${hde_SOURCE}")
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME CommonLibSSE CONFIG_PATH lib/cmake/CommonLibSSE)
file(INSTALL "${SOURCE_PATH}/cmake/CommonLibSSE.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/CommonLibSSE")
# Upstream's native exports need these dependency packaging/install fixups.
file(READ "${CURRENT_PACKAGES_DIR}/share/CommonLibSSE/CommonLibSSEConfig.cmake" config)
file(WRITE "${CURRENT_PACKAGES_DIR}/share/CommonLibSSE/CommonLibSSEConfig.cmake"
 "include(CMakeFindDependencyMacro)\nfind_dependency(directxtk CONFIG)\n${config}")
file(GLOB exports "${CURRENT_PACKAGES_DIR}/share/CommonLibSSE/*.cmake")
foreach(f IN LISTS exports)
 file(READ "${f}" content)
 string(REPLACE "${SOURCE_PATH}/extern/openvr/lib/win64/openvr_api.lib" "\${_IMPORT_PREFIX}/lib/openvr_api.lib" content "${content}")
 file(WRITE "${f}" "${content}")
endforeach()
file(INSTALL "${SOURCE_PATH}/extern/openvr/headers/" DESTINATION "${CURRENT_PACKAGES_DIR}/include")
file(INSTALL "${SOURCE_PATH}/extern/openvr/lib/win64/openvr_api.lib" DESTINATION "${CURRENT_PACKAGES_DIR}/lib")
file(INSTALL "${SOURCE_PATH}/extern/openvr/bin/win64/openvr_api.dll" DESTINATION "${CURRENT_PACKAGES_DIR}/bin")
file(INSTALL "${SOURCE_PATH}/extern/openvr/bin/win64/openvr_api.dll" DESTINATION "${CURRENT_PACKAGES_DIR}/debug/bin")
file(INSTALL "${SOURCE_PATH}/extern/openvr/lib/win64/openvr_api.lib" DESTINATION "${CURRENT_PACKAGES_DIR}/debug/lib")
# CommonLib is static; the pinned Valve OpenVR redistributable is necessarily shared.
set(VCPKG_POLICY_DLLS_IN_STATIC_LIBRARY enabled)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYING.txt" "${SOURCE_PATH}/EXCEPTIONS.md"
 "${SOURCE_PATH}/licenses/LICENSE-MIT.txt" "${SOURCE_PATH}/licenses/LICENSE-hde64.txt"
 "${openvr_SOURCE}/LICENSE" "${hde_SOURCE}/LICENSE.txt")

