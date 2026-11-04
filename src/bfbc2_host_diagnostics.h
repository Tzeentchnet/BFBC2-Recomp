#pragma once

// Windows-only host diagnostics: the abort report and the stack and CPU text
// that ReGPU's diagnostic callbacks ask for.

#include <cstdint>
#include <string>
#include <vector>

namespace bfbc2 {

struct HostThreadCpuSample {
  uint32_t id = 0;
  uint64_t creation_time_100ns = 0;
  uint64_t cpu_time_100ns = 0;
  std::string name;
};

// Appends a reason, an optional detail, and the calling thread's symbolized
// stack to bfbc2_abort_report.txt in the working directory. Writes directly
// to the file because the ReXGlue logger may be unavailable at that point.
void WriteAbortReport(const char* reason, const char* detail);

// The calling thread's stack, one symbolized frame a line.
std::string CurrentStackText(int max_frames);

// Every other thread's stack in this process, by thread id and name. Each
// thread is suspended only while its raw frames are copied; symbolizing
// happens after it resumes.
std::string AllThreadStacksText(int max_frames);

// CPU use of each thread since the previous call, busiest first, as
// " name:85% name:40%" (threads under 1% are left out).
std::string ThreadCpuUsageText(double wall_seconds);

// Current cumulative kernel + user CPU time for every queryable host thread.
std::vector<HostThreadCpuSample> QueryHostThreadCpuSamples();

}  // namespace bfbc2
