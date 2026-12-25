cmake_minimum_required(VERSION 3.22)
project(kestrel_ui_mobile C)

add_subdirectory(SDL)

# SDL 3.4 takes a camera's colours as one plane. Many devices, and the emulator, keep them in two planes or in
# the other order, and Android only promises to say where each one is. SDL also looks at the format that the app
# asked for in place of the camera's own. And a picture that comes while the camera closes must not wait for the
# lock, because the closing thread holds it and waits for the picture's thread. A later SDL may do all this itself.
set(SDL_CAMERA src/camera/android/SDL_camera_android.c)
file(READ SDL/${SDL_CAMERA} CAMERA)
string(REPLACE "            SDL_assert(row_stride == frame->pitch);
            SDL_memcpy(dst, data, SDL_min(expected, datalen));
" "            uint8_t *other = NULL;
            int32_t otherlen = 0;
            if (i == 1 && frame->format == SDL_PIXELFORMAT_NV12) {
                pAImage_getPlaneData(image, 2, &other, &otherlen);
            }
            if (other != NULL) {
                const int32_t step = (other == data + 1 || data == other + 1) ? 2 : 1;
                for (int32_t y = 0; y < (frame->h + 1) / 2; y++) {
                    for (int32_t x = 0; x < (frame->w + 1) / 2; x++) {
                        const int32_t at = y * row_stride + x * step;
                        if (at >= datalen || at >= otherlen || x * 2 + 1 >= frame->pitch) break;
                        dst[y * frame->pitch + x * 2] = data[at];
                        dst[y * frame->pitch + x * 2 + 1] = other[at];
                    }
                }
            } else {
                SDL_memcpy(dst, data, SDL_min(expected, datalen));
            }
" PLANES "${CAMERA}")
string(REPLACE "(device->spec.format == SDL_PIXELFORMAT_NV12)" "(frame->format == SDL_PIXELFORMAT_NV12)" FORMAT "${PLANES}")
string(REPLACE "    SDL_CameraThreadIterate(device);
" "    while (!SDL_TryLockMutex(device->lock)) {
        if (SDL_GetAtomicInt(&device->shutdown)) return;
        SDL_Delay(1);
    }
    SDL_CameraThreadIterate(device);
    SDL_UnlockMutex(device->lock);
" FIXED "${FORMAT}")
if(PLANES STREQUAL CAMERA OR FORMAT STREQUAL PLANES OR FIXED STREQUAL FORMAT)
    message(FATAL_ERROR "This SDL reads camera pictures in another way. See whether it still needs this change.")
endif()
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/SDL_camera_android.c CONTENT "${FIXED}" @ONLY)
get_target_property(PARTS SDL3-shared SOURCES)
list(FILTER PARTS EXCLUDE REGEX "SDL_camera_android\\.c$")
set_target_properties(SDL3-shared PROPERTIES SOURCES "${PARTS};${CMAKE_BINARY_DIR}/SDL_camera_android.c")
target_include_directories(SDL3-shared PRIVATE SDL/src/camera/android)

add_subdirectory(src)
