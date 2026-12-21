"""Check the Full host's per-run log boundary without loading a game or user data."""
from pathlib import Path
import re
import unittest


HOST = Path(__file__).resolve().parents[2] / "src/modules/runtime/host"


class RunLogPrivacy(unittest.TestCase):
    def test_shutdown_never_copies_the_application_log(self):
        lifecycle = (HOST / "RuntimeHostLifecycle.cpp").read_text(encoding="utf-8")
        stop = lifecycle.split("void RuntimeHost::stop()", 1)[1].split("\n}", 1)[0]
        self.assertNotIn("log_->path()", stop)
        self.assertNotIn("archiveRuntimeSessionLog", stop)
        self.assertIn("writeRuntimeRunSummary(runEvidence_, failed, true)", stop)
        self.assertIn("stopFailed_ = stopFailed_ || !engine_->shutdownError().empty()", stop)
        self.assertIn("writeRuntimeRunSummary(runEvidence_, failed, stopFailed_)", stop)
        self.assertLess(lifecycle.index("startDisplayAcquisition();"),
                        lifecycle.index("runEvidence_.startupCompleted = true;"))

    def test_summary_has_only_fixed_fields_and_time(self):
        evidence = (HOST / "RuntimeRunEvidence.cpp").read_text(encoding="utf-8")
        self.assertNotIn("std::ifstream", evidence)
        self.assertNotIn("rdbuf()", evidence)
        summary = evidence.split("bool writeRuntimeRunSummary(", 1)[1].split("\n}", 1)[0]
        self.assertEqual(set(re.findall(r'"(\w+)=', summary)),
                         {"started_at_ms", "startup", "runtime_failed", "shutdown_failed"})
        self.assertEqual(re.findall(r"run\.(\w+)", summary),
                         ["directory", "startedAtMs", "startupCompleted", "directory"])
        self.assertIn('L"kiki.log", summary', summary)

    def test_run_info_excludes_local_paths(self):
        evidence = (HOST / "RuntimeRunEvidence.cpp").read_text(encoding="utf-8")
        info = evidence.split("std::string info;", 1)[1].split('L"run_info.txt"', 1)[0]
        self.assertEqual(set(re.findall(r'info \+= "(\w+)=', info)),
                         {"started_at_ms", "profile", "debug", "video_decode"})
        self.assertNotRegex(info, r"settings\.\w+Path|utf8\(directory\)")
        self.assertIn('L"run_context.conf"', evidence)


if __name__ == "__main__":
    unittest.main()
