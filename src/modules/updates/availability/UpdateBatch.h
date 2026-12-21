#pragma once

#include "UpdatePreview.h"
#include <atomic>
#include <exception>
#include <vector>

namespace kiki::native::update_preview {
// A row may represent multiple game folders or one shared package.
// Keep individual results so a successful sibling never masks a failure.
struct BatchReport {
    enum class Status { Updated, Skipped, Failed };
    struct Entry {
        int row;
        std::wstring name;
        Status status;
        std::wstring detail;
    };
    std::vector<Entry> entries;
    bool issues() const {
        return std::any_of(entries.begin(),entries.end(),[](const Entry &e){return e.status!=Status::Updated;});
    }
    bool completed(int row) const {
        bool found=false;
        for(const auto &e:entries)if(e.row==row) {
            if(e.status!=Status::Updated)return false;
            found=true;
        }
        return found;
    }
    void problem(int row,const std::wstring &name,const std::wstring &detail) {
        entries.push_back({row,name,Status::Failed,detail});
    }
    template<class Work,class Explain>
    bool attempt(int row,std::wstring name,const std::atomic<bool> &cancel,Work work,Explain explain) {
        Entry e{row,std::move(name),Status::Failed,{}};
        if(cancel) {
            e.status=Status::Skipped;
            e.detail=L"Update cancelled.";
        } else {
            try {
                if(work(e.detail))e.status=Status::Updated;
            } catch(const std::exception &error) { e.detail=explain(error.what()); }
            catch(...) { e.detail=L"An unexpected error interrupted this update."; }
            if(e.status==Status::Failed&&e.detail.empty())
                e.detail=L"The installer did not report a reason.";
        }
        entries.push_back(std::move(e));
        return entries.back().status==Status::Updated;
    }
    std::wstring summary() const {
        std::wstring text;
        for(auto status:{Status::Failed,Status::Skipped,Status::Updated}) {
            bool first=true;
            for(const auto &e:entries)if(e.status==status) {
                if(first) {
                    if(!text.empty())text+=L"\r\n\r\n";
                    text+=status==Status::Failed?L"Failed":status==Status::Skipped?L"Skipped":L"Updated";
                    first=false;
                }
                text+=L"\r\n\u2022 "+e.name;
                if(!e.detail.empty())text+=L" \u2014 "+e.detail;
            }
        }
        return text;
    }
};
}
