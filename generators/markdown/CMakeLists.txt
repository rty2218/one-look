remove_definitions(-DTRANSLATION_DOMAIN="okular")
add_definitions(-DTRANSLATION_DOMAIN="okular_markdown")

########### next target ###############

set(okularGenerator_md_PART_SRCS
  converter.cpp
  generator_md.cpp
)


okular_add_generator(okularGenerator_md ${okularGenerator_md_PART_SRCS})

target_link_libraries(okularGenerator_md PRIVATE okularcore KF6::I18n PkgConfig::Discount)

option(OKULAR_RICH_MARKDOWN "Render Markdown with local Node.js, Chromium and Poppler" OFF)
if(OKULAR_RICH_MARKDOWN AND BUILD_DESKTOP)
    find_program(MARKDOWN_NODE NAMES node nodejs REQUIRED)
    if(NOT TARGET Poppler::Qt6)
        message(FATAL_ERROR "OKULAR_RICH_MARKDOWN requires Poppler Qt6")
    endif()
    okular_add_generator(okularGenerator_richmarkdown richmarkdown.cpp)
    target_link_libraries(okularGenerator_richmarkdown PRIVATE okular_pdf_layout KF6::I18n)
    if(NOT ONE_LOOK_STANDALONE)
        target_compile_definitions(okularGenerator_richmarkdown PRIVATE MARKDOWN_NODE="${MARKDOWN_NODE}" MARKDOWN_BINDIR="${KDE_INSTALL_FULL_BINDIR}")
    endif()
    install(FILES renderer/package.json renderer/package-lock.json renderer/render.mjs renderer/layout.mjs renderer/style.css
            DESTINATION "${KDE_INSTALL_BINDIR}/okular-markdown")
    if(BUILD_TESTING)
        ecm_add_test(richmarkdowntest.cpp TEST_NAME richmarkdowntest LINK_LIBRARIES Qt6::Test Qt6::PrintSupport okularcore)
    endif()
endif()

########### install files ###############
if (BUILD_DESKTOP)
  install( PROGRAMS okularApplication_md.desktop DESTINATION ${KDE_INSTALL_APPDIR} )
endif()
if (BUILD_MOBILE)
  install( PROGRAMS org.kde.mobile.okular_md.desktop DESTINATION ${KDE_INSTALL_APPDIR} )
endif()
install( FILES org.kde.okular-md.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR} )


if(APPLE AND ONE_LOOK_STANDALONE AND OKULAR_RICH_MARKDOWN)
    add_executable(markdown_bundle_check richmarkdowntest.cpp)
    set_target_properties(markdown_bundle_check PROPERTIES MACOSX_BUNDLE OFF OUTPUT_NAME richmarkdowntest)
    target_link_libraries(markdown_bundle_check PRIVATE Qt6::Test Qt6::PrintSupport okularcore)
    install(TARGETS markdown_bundle_check RUNTIME DESTINATION bin BUNDLE DESTINATION bin)
endif()
