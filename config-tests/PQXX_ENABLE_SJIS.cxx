// When building libpqxx, if you really know what you're doing, you can define
// PQXX_ALLOW_UNSAFE_SJIS while configuring the build to enable unsafe
// Shift-JIS operations in libpqxx.
//
// This test records whether PQXX_ALLOW_UNSAFE_SJIS is defined, but the macro
// that actually gets set during the libpqxx build is called PQXX_ENABLE_SJIS.
// There is no need to keep PQXX_ALLOW_UNSAFE_SJIS defined while building your
// application; libpqxx will remember the setting from the moment you
// configured the library build.
#ifndef PQXX_ALLOW_UNSAFE_SJIS
#  error                                                                      \
    "Not allowing unsafe Shift-JIS (nobody defined PQXX_ALLOW_UNSAFE_SJIS)."
#endif
