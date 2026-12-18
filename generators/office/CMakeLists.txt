add_library(okular_office_runtime STATIC libreoffice.cpp)
target_link_libraries(okular_office_runtime PRIVATE KF6::I18n Qt6::Widgets Qt6::Xml)
target_compile_definitions(okular_office_runtime PRIVATE OFFICE_BINDIR="${KDE_INSTALL_FULL_BINDIR}")

find_package(libzip CONFIG QUIET)
if(TARGET libzip::zip)
    target_link_libraries(okular_office_runtime PRIVATE libzip::zip)
    target_compile_definitions(okular_office_runtime PUBLIC HAVE_OFFICE_LIBZIP=1)
endif()

okular_add_generator(okularGenerator_office office.cpp)
target_link_libraries(okularGenerator_office PRIVATE okular_office_runtime okular_pdf_layout KF6::I18n)

install(PROGRAMS okularApplication_office.desktop DESTINATION ${KDE_INSTALL_APPDIR})

if(BUILD_TESTING)
    ecm_add_test(officetest.cpp TEST_NAME officetest LINK_LIBRARIES Qt6::Test Qt6::PrintSupport okularcore okular_office_runtime KF6::Archive)
    set_tests_properties(officetest PROPERTIES TIMEOUT 240)
endif()
