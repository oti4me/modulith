# DSP micro-benchmarks (Google Benchmark, developer mode only). Links only modulith_dsp.
add_executable(modulith_dsp_benchmarks "${CMAKE_CURRENT_SOURCE_DIR}/dsp_benchmarks.cpp")
target_link_libraries(modulith_dsp_benchmarks PRIVATE modulith_dsp benchmark::benchmark_main)
# Same optimization and fast-math settings as the library, so inlined DSP code is timed as
# it ships.
_modulith_common_compile_settings(modulith_dsp_benchmarks)

# Smoke test: every benchmark runs briefly, so crashes show up in ctest (timings are not
# checked here; see scripts/bench.py micro).
add_test(NAME dsp_benchmarks_smoke
         COMMAND modulith_dsp_benchmarks --benchmark_min_time=0.001s)
set_tests_properties(dsp_benchmarks_smoke PROPERTIES LABELS "bench")
