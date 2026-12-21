#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/SpecialtyColors.h"

namespace kiki::native::workspace {

void paintCharts(Context *context, HDC device, const RECT &client) {
    const ToolTheme theme = toolTheme(context);
        const int margin = scaled(context->window, 14);
        const int gap = scaled(context->window, 8);
        const int buttonHeight = scaled(context->window, 38);
        const int selectorTop = toolHeaderHeight(context->window) +
                                scaled(context->window, 10);
        const int labelsTop = selectorTop + buttonHeight + gap;
        const int groupWidth = std::max(1, static_cast<int>(
            (client.right - margin * 2 - gap * 3) / 4));
        const std::array<const wchar_t *, 4> labels{
            L"THRESHOLD", L"DWELL ON (MS)", L"DWELL OFF (MS)",
            L"WINDOW (S)"};
        SetTextColor(device, theme.muted);
        for (size_t index = 0; index < labels.size(); ++index) {
            const int left = margin + static_cast<int>(index) *
                                      (groupWidth + gap);
            RECT label{left, labelsTop, left + groupWidth,
                       labelsTop + scaled(context->window, 18)};
            DrawTextW(device, labels[index], -1, &label,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        const int top = labelsTop + scaled(context->window, 18) +
                        buttonHeight + scaled(context->window, 12);
        RECT plot{margin, top, client.right - margin,
                  client.bottom - margin - scaled(context->window, 24)};
        ui_style::toolPanel(context->window, device, plot, theme, theme.well);

        const int selected = static_cast<int>(SendMessageW(
            GetDlgItem(context->window, IdChartDevice), CB_GETCURSEL, 0, 0));
        if (selected < 0 ||
            static_cast<size_t>(selected) >= context->chartDevices.size()) {
            SetTextColor(device, theme.muted);
            DrawTextW(device,
                      L"Attach to VPX and run a game to chart motors and servos.",
                      -1, &plot, DT_CENTER | DT_VCENTER | DT_SINGLELINE |
                                      DT_NOPREFIX);
            return;
        }
        const auto &tracked = context->chartDevices[static_cast<size_t>(selected)];
        const auto found = context->chartHistory.find(tracked.key);
        if (found == context->chartHistory.end() || found->second.empty()) return;
        const auto &samples = found->second;
        RECT graph = plot;
        InflateRect(&graph, -scaled(context->window, 18),
                    -scaled(context->window, 18));
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG window = static_cast<ULONGLONG>(
            context->chartWindowSeconds) * 1000;
        const ULONGLONG start = now > window ? now - window : 0;
        double low = 0.0;
        double high = 255.0;
        std::wstring kind = tracked.kind;
        std::transform(kind.begin(), kind.end(), kind.begin(),
                       [](wchar_t value) { return std::towupper(value); });
        if (kind == L"SERVO") {
            low = high = samples.front().value;
            for (const auto &sample : samples) {
                low = std::min(low, sample.value);
                high = std::max(high, sample.value);
            }
            if (low == high) { low -= 1.0; high += 1.0; }
            const double pad = std::max(1.0, (high - low) / 8.0);
            low -= pad;
            high += pad;
        }
        HPEN gridPen = CreatePen(PS_SOLID, 1, theme.panel);
        auto oldPen = SelectObject(device, gridPen);
        for (int line = 1; line < 4; ++line) {
            const int y = graph.top + (graph.bottom - graph.top) * line / 4;
            MoveToEx(device, graph.left, y, nullptr);
            LineTo(device, graph.right, y);
        }
        SelectObject(device, oldPen);
        DeleteObject(gridPen);
        const auto xFor = [&](ULONGLONG time) {
            if (time <= start) return graph.left;
            const double fraction = static_cast<double>(time - start) /
                                    static_cast<double>(window);
            return graph.left + static_cast<int>(
                std::clamp(fraction, 0.0, 1.0) *
                (graph.right - graph.left));
        };
        const auto yFor = [&](double value) {
            const double fraction = (value - low) / (high - low);
            return graph.bottom - static_cast<int>(
                std::clamp(fraction, 0.0, 1.0) *
                (graph.bottom - graph.top));
        };
        const bool drive = kind == L"MOTOR_DRIVE";
        const bool pulsedMotor = kind == L"MOTOR";
        std::vector<std::pair<ULONGLONG, ULONGLONG>> activeSpans;
        if (drive) {
            bool running = false;
            ULONGLONG runStart = 0;
            ULONGLONG aboveSince = 0;
            ULONGLONG belowSince = 0;
            for (size_t index = 0; index < samples.size(); ++index) {
                const ULONGLONG intervalStart =
                    std::max(samples[index].time, start);
                const ULONGLONG intervalEnd = index + 1 < samples.size()
                    ? samples[index + 1].time : now;
                if (intervalEnd <= start || intervalStart >= intervalEnd)
                    continue;
                if (samples[index].value >= context->chartThreshold) {
                    belowSince = 0;
                    if (!running) {
                        if (!aboveSince) aboveSince = intervalStart;
                        if (intervalEnd - aboveSince >=
                            static_cast<ULONGLONG>(context->chartDwellOnMs)) {
                            running = true;
                            runStart = aboveSince;
                        }
                    }
                } else {
                    aboveSince = 0;
                    if (running) {
                        if (!belowSince) belowSince = intervalStart;
                        if (intervalEnd - belowSince >=
                            static_cast<ULONGLONG>(context->chartDwellOffMs)) {
                            activeSpans.push_back({runStart, belowSince});
                            running = false;
                            belowSince = 0;
                        }
                    }
                }
            }
            if (running) activeSpans.push_back({runStart, now});
        } else if (pulsedMotor) {
            bool running = false;
            ULONGLONG runStart = 0;
            for (size_t index = 0; index < samples.size(); ++index) {
                const ULONGLONG intervalStart =
                    std::max(samples[index].time, start);
                const ULONGLONG intervalEnd = index + 1 < samples.size()
                    ? samples[index + 1].time : now;
                if (intervalEnd <= start || intervalStart >= intervalEnd)
                    continue;
                if (samples[index].value != 0.0 && !running) {
                    running = true;
                    runStart = intervalStart;
                } else if (samples[index].value == 0.0 && running) {
                    activeSpans.push_back({runStart, intervalStart});
                    running = false;
                }
            }
            if (running) activeSpans.push_back({runStart, now});
        }
        if (!activeSpans.empty()) {
            HBRUSH running = CreateSolidBrush(
                mixColor(kiki::native::ui_style::device::chartThreshold, theme.well, 28));
            for (const auto &[spanStart, spanEnd] : activeSpans) {
                RECT span{xFor(spanStart), graph.top, xFor(spanEnd),
                          graph.bottom};
                FillRect(device, &span, running);
            }
            DeleteObject(running);
        }
        if (drive) {
            HPEN threshold = CreatePen(PS_DASH, 1, kiki::native::ui_style::device::chartThreshold);
            oldPen = SelectObject(device, threshold);
            const int y = yFor(context->chartThreshold);
            MoveToEx(device, graph.left, y, nullptr);
            LineTo(device, graph.right, y);
            SelectObject(device, oldPen);
            DeleteObject(threshold);
        }
        HPEN trace = CreatePen(PS_SOLID, scaled(context->window, 2),
                               theme.accent);
        oldPen = SelectObject(device, trace);
        bool started = false;
        for (size_t index = 0; index < samples.size(); ++index) {
            const int x = xFor(samples[index].time);
            const int y = yFor(samples[index].value);
            if (!started) {
                MoveToEx(device, x, y, nullptr);
                started = true;
            } else {
                LineTo(device, x, y);
            }
            const ULONGLONG end = index + 1 < samples.size()
                ? samples[index + 1].time : now;
            LineTo(device, xFor(end), y);
        }
        SelectObject(device, oldPen);
        DeleteObject(trace);
        SetTextColor(device, theme.muted);
        RECT axis{plot.left, plot.bottom, plot.right, client.bottom - margin};
        std::wstring caption = L"-" +
            std::to_wstring(context->chartWindowSeconds) + L"s     " +
            (tracked.kind.empty() ? L"DEVICE" : tracked.kind) + L" " +
            (!tracked.manualId.empty() ? tracked.manualId : tracked.key) +
            L"     current " +
            std::to_wstring(static_cast<int>(tracked.value));
        if (drive)
            caption += L"     threshold " +
                       std::to_wstring(context->chartThreshold);
        caption += L"     now";
        DrawTextW(device, caption.c_str(), -1, &axis,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
}

}  // namespace kiki::native::workspace
