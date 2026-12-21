find_package(Threads REQUIRED)
course_module(wavebench scheme.cpp frame.cpp bench.cpp)
target_link_libraries(wavebench PUBLIC Threads::Threads)
