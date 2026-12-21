#pragma once

#include "RemoteProtocolFields.h"
#include "RemoteSession.h"
#include "../../host/IcEventPage.h"

#include <charconv>

namespace kiki::native::remote::detail {

// The topology token is opaque. Current hosts send all 64 bits as decimal
// text. Numeric tokens from earlier peers must also be lossless.
inline bool topologyToken(const json::Value &object, std::uint64_t &value) {
    const auto *token = object.find("topology_generation");
    if (!token) return false;
    if (!token->isString()) return token->unsignedInteger(&value);
    const auto &text = token->string();
    const char *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

inline bool decodeThreads(const json::Value &root, DiagnosticData &data) {
    if (!root.isArray()) return false;
    data.threads.reserve(root.array().size());
    for (const auto &item : root.array()) {
        const auto *tid = item.find("tid");
        std::uint64_t number = 0;
        if (!tid || !tid->unsignedInteger(&number) || number > UINT32_MAX) return false;
        RuntimeGuestThread thread;
        thread.tid = static_cast<std::uint32_t>(number);
        thread.name = fieldString(item, "name");
        thread.state = std::to_wstring(fieldUnsigned(item, "state"));
        thread.waitReason = std::to_wstring(fieldUnsigned(item, "wait_reason"));
        thread.programCounter = fieldUnsigned(item, "program_counter");
        thread.syscallCount = fieldUnsigned(item, "syscall_count");
        data.threads.push_back(std::move(thread));
    }
    data.threadsReady = true;
    return true;
}

inline bool decodeRegions(const json::Value &root, DiagnosticData &data) {
    const auto *items = root.find("regions");
    if (!items || !items->isArray() || !topologyToken(root, data.topology)) return false;
    data.regions.reserve(items->array().size());
    for (const auto &item : items->array()) {
        RuntimeGuestMemoryRegion region;
        const auto *base = item.find("base");
        const auto *size = item.find("size");
        if (!base || !base->unsignedInteger(&region.base) ||
            !size || !size->unsignedInteger(&region.size) ||
            region.size > UINT64_MAX - region.base) return false;
        region.presentBytes = fieldUnsigned(item, "present_bytes");
        region.backingOffset = fieldUnsigned(item, "backing_offset");
        region.protection = static_cast<std::uint32_t>(fieldUnsigned(item, "protection"));
        region.kind = static_cast<std::uint32_t>(fieldUnsigned(item, "kind"));
        region.flags = static_cast<std::uint32_t>(fieldUnsigned(item, "flags"));
        region.name = fieldString(item, "name");
        data.regions.push_back(std::move(region));
    }
    data.regionsReady = true;
    return true;
}

inline bool decodeEvents(const json::Value &root, std::uint64_t after, DiagnosticData &data) {
    const auto *items = root.find("events");
    const auto *latest = root.find("latest_sequence");
    if (!items || !items->isArray() || !latest || !latest->unsignedInteger(&data.latest) ||
        data.latest < after) return false;
    data.droppedBefore = fieldUnsigned(root, "dropped_before_sequence");
    data.events.reserve(items->array().size());
    for (const auto &item : items->array()) {
        RuntimeIcEvent event;
        event.sequence = fieldUnsigned(item, "sequence");
        event.uptimeMicroseconds = fieldUnsigned(item, "uptime_us");
        event.outgoing = fieldString(item, "direction") == L"out";
        event.truncated = fieldBoolean(item, "truncated");
        event.httpStatus = static_cast<int>(fieldUnsigned(item, "http_code"));
        event.bodyBytes = static_cast<std::uint32_t>(fieldUnsigned(item, "bytes"));
        event.method = fieldString(item, "method");
        event.url = fieldString(item, "url");
        event.contentType = fieldString(item, "content_type");
        event.body = fieldString(item, event.outgoing ? "req_body" : "resp_body");
        data.events.push_back(std::move(event));
    }
    const bool partial = fieldBoolean(root, "more");
    const auto cursor = ic_events::pageCursor(after, data.latest, data.events, data.events.size(), partial);
    if (!cursor) return false;
    data.more = partial || *cursor < data.latest;
    data.latest = *cursor;
    return true;
}

inline bool decodeCheckpoints(const json::Value &root, DiagnosticData &data) {
    if (!root.isArray()) return false;
    data.checkpoints.reserve(root.array().size());
    for (const auto &item : root.array()) {
        if (!item.isString()) return false;
        data.checkpoints.push_back(wide(item.string()));
    }
    return true;
}

inline DiagnosticData decodeRead(const Diagnostics::Request &request, const json::Value &root) {
    DiagnosticData data;
    switch (request.read) {
        case Read::Threads:
            if (decodeThreads(root, data)) return data;
            break;
        case Read::Regions:
            if (decodeRegions(root, data)) return data;
            break;
        case Read::Events:
            if (decodeEvents(root, request.after, data)) return data;
            break;
        case Read::Checkpoints:
            if (decodeCheckpoints(root, data)) return data;
            break;
    }
    data = {};
    data.error = L"VPX returned invalid diagnostic data.";
    return data;
}

}  // namespace kiki::native::remote::detail
