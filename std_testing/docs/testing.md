# Standard Library Testing

## Using the test runner

Configure the test runner by including the `EXT_TESTS` option when configuring
the project using CMake.

```sh
cmake [...] -DEXT_TESTS=ON
```

## Running tests

Test files can be run using the compiled test runner, compiled as the `test`
executable. Test files can then be passed in using the `-f` flag.

```sh
test -f test1 --file test2
```

Test files are compiled C binaries that are written using the `testing.h`
library.

### Compiling test files with CMake

Tests all flatly located inside a `test/` directory can be compiled into test executables
inside the `build/test/` directory.

```cmake
# Get all .c files in directory
file(GLOB SOURCES CONFIGURE_DEPENDS "*.c")

foreach(source ${SOURCES})
  # Get each test file in the directory
  get_filename_component(TARGET_NAME ${source} NAME_WE)
  add_executable(${TARGET_NAME} ${source})

  # Further compile option per-file
  target_compile_options(${TARGET_NAME} PRIVATE -Wall -Wextra)
  target_link_libraries(${TARGET_NAME} PRIVATE std)
endforeach()
```

External resources or other files inside a directory can be copied over into the `build`
directory as a custom target.

```cmake
# Example directory with resources
set(RESOURCES_DIR "${CMAKE_SOURCE_DIR}/resources")
set(RESOURCES_OUT_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources")

add_custom_target(
  copy_resources ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PREBUILT_SRC_DIR}
          ${PREBUILT_OUT_DIR}
  COMMENT "Copying resource files over")
```

## Writing tests

A standard test file should be comprised of:

The include directive for this testing header file, which is found under the
`include/extension_tests` directory.

```c
#include "std/testing.h"
```

A set of test functions. Test functions are functions that are defined using the
test macros in `testing.h`, and are _registered_ in the test files main function.
Test functions can be added with the TEST macro:

```c
TEST(test_name) { ... }
```

`test_name` must be a valid function name.

The body of a testing function is written using verification macros provided by
`testing.h`.
A simple test function might look like this:

```c
TEST(testAddFunction) {
 int act = add(3, 2);
 IS_TRUE(act == 5);
}
```

Test functions should contain at least one verification macro (see `testing.h`).
Running registered tests without any verification macros is undefined behaviour.

The main function initializes the test data using `INIT()`, registers the defined
tests using `RUN(test)` or `SKIP(test)`, then sends the test data back to the runner using
`CONCLUDE()`. A main function should generally look like this:

```c
int main(int argc, char **argv) {
 INIT(argc, argv);

 RUN(test1);
 RUN(test2);
 RUN(test3);

 CONCLUDE();
}
```

Test functions can also have further user-defined arguments that can be passed to
the test during `RUN` or `SKIP`. This can allow test data to be shared, or allow
values to be initialized or destroyed before and after tests.

```c
TEST(testAddFunction, int number1, int number2, int number3) {
  int act = add(number1, number);
  IS_TRUE(act == number3);
}

int main(int argc, char **argv) {
  ...
  RUN(testAddFunction, 2, 3, 5)
  RUN(testAddFunction, 3, 3, 6)
  RUN(testAddFunction, -1, 2, 1)
  ...
}
```
