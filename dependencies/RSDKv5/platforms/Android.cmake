add_library(${RETRO_TARGET} SHARED ${RETRO_FILES} dependencies/android/androidHelpers.cpp)

set(DEP_PATH android)
set(RETRO_SUBSYSTEM "OGL")
set(RETRO_OUTPUT_NAME ${RETRO_TARGET})

set(COMPILE_OGG TRUE)
set(COMPILE_THEORA TRUE)
set(OGG_FLAGS -ffast-math -fsigned-char -O2 -fPIC -DPIC -DBYTE_ORDER=LITTLE_ENDIAN -D_ARM_ASSEM_ -w)
set(THEORA_FLAGS -ffast-math -fsigned-char -O2 -fPIC -DPIC -DBYTE_ORDER=LITTLE_ENDIAN -D_ARM_ASSEM_ -w)

find_package(games-controller REQUIRED CONFIG)
find_package(game-activity REQUIRED CONFIG)
find_package(games-frame-pacing REQUIRED CONFIG)
find_package(oboe REQUIRED CONFIG)

target_link_libraries(${RETRO_TARGET}
    android
    EGL
    GLESv3
    log
    z
    jnigraphics
    games-controller::paddleboat_static
    game-activity::game-activity
    games-frame-pacing::swappy_static
    oboe::oboe
    OpenSLES
)

target_link_options(${RETRO_TARGET} PRIVATE -u GameActivity_onCreate)
# sonicmania-mobile: the Java class of the JNI functions (RETRO_ANDROID_JNI_CLASS) as its mangled name prefix
string(REPLACE "_" "_1" RETRO_JNI_MANGLED "${RETRO_ANDROID_JNI_CLASS}")
string(REPLACE "." "_" RETRO_JNI_MANGLED "${RETRO_JNI_MANGLED}")
target_compile_definitions(${RETRO_TARGET} PRIVATE RETRO_JNI_PREFIX=Java_${RETRO_JNI_MANGLED}
    RETRO_ANDROID_FINISH_ON_EXIT=$<BOOL:${RETRO_ANDROID_FINISH_ON_EXIT}>)
