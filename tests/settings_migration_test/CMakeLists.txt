# The common settings file a fork build used to share with the official app moves into the
# folder of this product; the migration copies what was there and leaves the shared file for
# the official app. No window: two folders and the files in them.

qt_add_executable(settings_migration_test
    main.cpp
)
yacreader_apply_build_options(settings_migration_test)
target_link_libraries(settings_migration_test PRIVATE
    Qt6::Core
    Qt6::Test
    common_all
)

add_test(NAME settings_migration_test COMMAND settings_migration_test)
