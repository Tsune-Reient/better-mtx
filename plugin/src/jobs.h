#pragma once
// Work in equal pieces for the processor's other cores: the game itself does nearly everything on one.
// JobsRun calls work(i, w) once for every i below n, on this thread and on the helpers at the same time, and comes back when all of it is done.
// w: which thread it is (0: this one; below kJobThreads), for memory of its own. Only from the game's thread; the pieces must not touch what another one writes.
#include <type_traits>

constexpr int kJobThreads = 4;
using JobWork = void (*)(int i, int w, void* with);
void JobsRun(int n, JobWork work, void* with);
template <class F> void Jobs(int n, F&& f) { JobsRun(n, [](int i, int w, void* p) { (*(std::remove_reference_t<F>*)p)(i, w); }, (void*)&f); }
