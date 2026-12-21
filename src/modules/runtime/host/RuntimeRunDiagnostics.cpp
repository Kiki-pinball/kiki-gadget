#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace kiki::native {
namespace {

std::string jsonString(const char *text) {
    std::ostringstream output;
    output << '"';
    for (const unsigned char value : std::string(text ? text : "")) {
        switch (value) {
            case '"': output << "\\\""; break;
            case '\\': output << "\\\\"; break;
            case '\b': output << "\\b"; break;
            case '\f': output << "\\f"; break;
            case '\n': output << "\\n"; break;
            case '\r': output << "\\r"; break;
            case '\t': output << "\\t"; break;
            default:
                if (value < 0x20)
                    output << "\\u" << std::hex << std::setw(4)
                           << std::setfill('0') << static_cast<unsigned>(value)
                           << std::dec;
                else
                    output << static_cast<char>(value);
        }
    }
    output << '"';
    return output.str();
}

std::string hexValue(std::uint64_t value) {
    std::ostringstream output;
    output << "\"0x" << std::hex << value << '"';
    return output.str();
}

}  // namespace

void RuntimeHost::writeRunDiagnosticsSnapshot(const char *reason) {
    if (diagnosticsWritten_ || runEvidence_.directory.empty()) return;

    std::ostringstream json;
    const auto capturedAtMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    json << "{\n"
         << "  \"captured_at_ms\": " << capturedAtMs << ",\n"
         << "  \"reason\": " << jsonString(reason) << ",\n"
         << "  \"profile\": " << jsonString(utf8(profileId_).c_str())
         << ",\n"
         << "  \"run_dir\": "
         << jsonString(utf8(runEvidence_.directory).c_str()) << ",\n";

    if (!runtime_) {
        json << "  \"runtime_state\": \"not_created\"\n";
    } else {
        const int state = api_.state ? static_cast<int>(api_.state(runtime_)) : -1;
        const char *lastError = api_.lastError ? api_.lastError(runtime_) : "";
        json << "  \"runtime_state\": " << state << ",\n"
             << "  \"last_error\": " << jsonString(lastError) << ",\n";

        kiki_runtime_progress_t progress{};
        progress.struct_size = sizeof(progress);
        if (api_.getProgress &&
            api_.getProgress(runtime_, &progress) == KIKI_STATUS_OK) {
            json << "  \"progress\": {\n"
                 << "    \"successful_clones\": "
                 << progress.successful_clones << ",\n"
                 << "    \"guest_threads\": " << progress.guest_threads
                 << ",\n"
                 << "    \"madvise_count\": " << progress.madvise_count
                 << ",\n"
                 << "    \"syscalls\": " << progress.syscalls << ",\n"
                 << "    \"last_madvise_address\": "
                 << hexValue(progress.last_madvise_address) << ",\n"
                 << "    \"last_madvise_length\": "
                 << progress.last_madvise_length << ",\n"
                 << "    \"last_missing_open\": "
                 << jsonString(progress.last_missing_open) << "\n"
                 << "  },\n";
        }

        kiki_runtime_allocator_diagnostics_t allocator{};
        allocator.struct_size = sizeof(allocator);
        if (api_.getAllocatorDiagnostics &&
            api_.getAllocatorDiagnostics(runtime_, &allocator) ==
                KIKI_STATUS_OK) {
            json << "  \"allocator\": {\n"
                 << "    \"brk_rejection_count\": "
                 << allocator.brk_rejection_count << ",\n"
                 << "    \"mmap_failure_count\": "
                 << allocator.mmap_failure_count << ",\n"
                 << "    \"mmap_capacity\": " << allocator.mmap_capacity
                 << ",\n"
                 << "    \"last_failed_mmap_reason\": "
                 << allocator.last_failed_mmap_reason << ",\n"
                 << "    \"last_failed_mmap_requested\": "
                 << hexValue(allocator.last_failed_mmap_requested) << ",\n"
                 << "    \"last_failed_mmap_length\": "
                 << allocator.last_failed_mmap_length << "\n"
                 << "  },\n";
        }

        kiki_runtime_clone_diagnostics_t clones{};
        clones.struct_size = sizeof(clones);
        if (api_.getCloneDiagnostics &&
            api_.getCloneDiagnostics(runtime_, &clones) == KIKI_STATUS_OK) {
            json << "  \"clones\": {\n"
                 << "    \"attempts\": " << clones.attempts << ",\n"
                 << "    \"failures\": " << clones.failures << ",\n"
                 << "    \"successful_clones\": "
                 << clones.successful_clones << ",\n"
                 << "    \"thread_count\": " << clones.thread_count
                 << ",\n"
                 << "    \"thread_high_water\": "
                 << clones.thread_high_water << ",\n"
                 << "    \"last_stage\": " << clones.last_stage << ",\n"
                 << "    \"last_pc\": " << hexValue(clones.last_pc)
                 << ",\n"
                 << "    \"last_native_error\": "
                 << clones.last_native_error << "\n"
                 << "  },\n";
        }

        kiki_runtime_scheduler_diagnostics_t scheduler{};
        scheduler.struct_size = sizeof(scheduler);
        if (api_.getSchedulerDiagnostics &&
            api_.getSchedulerDiagnostics(runtime_, &scheduler) ==
                KIKI_STATUS_OK) {
            json << "  \"scheduler\": {\n"
                 << "    \"uptime_ms\": " << scheduler.uptime_ms << ",\n"
                 << "    \"thread_count\": " << scheduler.thread_count
                 << ",\n"
                 << "    \"thread_high_water\": "
                 << scheduler.thread_high_water << ",\n"
                 << "    \"runnable_threads\": "
                 << scheduler.runnable_threads << ",\n"
                 << "    \"waiting_threads\": "
                 << scheduler.waiting_threads << ",\n"
                 << "    \"done_threads\": " << scheduler.done_threads
                 << ",\n"
                 << "    \"total_syscalls\": "
                 << scheduler.total_syscalls << ",\n"
                 << "    \"total_slices\": " << scheduler.total_slices
                 << ",\n"
                 << "    \"threads\": [";
            const std::uint32_t count = std::min(
                scheduler.thread_count,
                static_cast<std::uint32_t>(KIKI_SCHEDULER_THREAD_CAPACITY));
            for (std::uint32_t index = 0; index < count; ++index) {
                const auto &thread = scheduler.threads[index];
                if (index) json << ',';
                json << "\n      {\"tid\": " << thread.tid
                     << ", \"name\": " << jsonString(thread.name)
                     << ", \"state\": " << thread.state
                     << ", \"wait_reason\": " << thread.wait_reason
                     << ", \"pc\": " << hexValue(thread.current_pc)
                     << ", \"last_pc\": " << hexValue(thread.last_pc)
                     << ", \"syscalls\": " << thread.syscall_count
                     << '}';
            }
            if (count) json << '\n';
            json << "    ]\n  },\n";
        }

        kiki_runtime_crash_diagnostics_t crash{};
        crash.struct_size = sizeof(crash);
        if (api_.getCrashDiagnostics &&
            api_.getCrashDiagnostics(runtime_, &crash) == KIKI_STATUS_OK) {
            json << "  \"crash\": {\"sequence\": " << crash.sequence
                 << ", \"reason\": " << crash.reason
                 << ", \"signal\": " << crash.signal_number
                 << ", \"tid\": " << crash.tid
                 << ", \"pc\": " << hexValue(crash.pc)
                 << ", \"fault_address\": "
                 << hexValue(crash.fault_address) << "},\n";
        }
        json << "  \"snapshot_complete\": true\n";
    }
    json << "}\n";

    const std::filesystem::path path =
        std::filesystem::path(runEvidence_.directory) / L"diagnostics.json";
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << json.str();
    diagnosticsWritten_ = output.good();
    if (diagnosticsWritten_ && log_)
        log_->write(L"[runtime] diagnostics snapshot written (" +
                    wide(reason) + L")");
}

}  // namespace kiki::native
