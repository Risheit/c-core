include(FetchContent)

FetchContent_declare(
  SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/sdl.git 
  GIT_TAG release-3.4.x
)

FetchContent_makeavailable(SDL3)
