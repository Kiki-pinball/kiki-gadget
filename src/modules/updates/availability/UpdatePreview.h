#pragma once

#include <algorithm>
#include <vector>
#include <string>
#include <utility>
#include "../download/UpdateProgress.h"

namespace kiki::native::update_preview {
enum Row { Gadget, Plugin, Group, Stern, Vpx, FirstShared };
struct Item {
    std::wstring name;
    bool install=false;
    int snooze=0;
    std::wstring installed, offered, revision, status;
    int tenthsMB=0;
    bool muted=false;
    explicit Item(std::wstring label):name(std::move(label)){}
    void offer(std::wstring from,std::wstring to,std::wstring key,unsigned long long bytes) {
        status.clear();
        installed=std::move(from);offered=std::move(to);revision=std::move(key);
        tenthsMB=bytes?int(std::max(1ULL,(bytes*10+524288)/1048576)):0;
    }
};
constexpr bool runtime(int row) { return row == Stern || row >= FirstShared; }
struct Model {
    std::vector<Item> items{
        Item(L"Kiki Gadget"),Item(L"Kiki VPX plugin"),Item(L"Runtimes"),
        Item(L"Stern SPIKE 2"),
        Item(L"Visual Pinball 10.9")};
    // Storage indices stay stable while authorized runtimes join the group.
    std::vector<int> order{Gadget,Plugin,Group,Stern,Vpx};
    int rows() const { return static_cast<int>(items.size()); }
    int addRuntime(std::wstring label, int after = -1) {
        const int row=rows();
        items.emplace_back(std::move(label));
        auto position=std::find(order.begin(),order.end(),after);
        order.insert(position==order.end() ? order.end()-1 : position+1,row);
        return row;
    }
    // Informational rows only. Gadget owns the one download and selection.
    void bundleWithGadget(const std::vector<std::wstring> &additional) {
        items[Group].status=items[Plugin].status=items[Stern].status=L"Updated with Gadget";
        for(const auto &name:additional) {
            const int row=addRuntime(name);
            items[row].status=items[Group].status;
        }
    }
    bool checking=false, partial=false;
    update_progress::Activity progress;
    bool applying() const { return !checking && !progress.empty(); }
    bool paired() const {return available(Plugin)&&available(Stern);}
    bool listed(int row) const { return row>=0 && row<rows(); }
    bool visible(int row) const { return listed(row) && (expanded || !runtime(row)); }
    bool available(int row) const {return listed(row) && !items[row].revision.empty();}
    bool expanded = true;
    bool pluginDeclined = false;

    bool blocked(int row) const {
        return row != Plugin && row != Vpx && available(Plugin) && pluginDeclined;
    }
    // The catalog must supply an authorized offer before a new runtime is selectable.
    bool firstInstall(int row) const {
        return runtime(row) && row != Stern && available(row) && items[row].installed.empty();
    }
    std::wstring installedLabel(int row) const {
        return firstInstall(row) ? L"Not installed" : items[row].installed;
    }
    bool selected(int row) const { return available(row) && !blocked(row) && items[row].install; }
    bool alert() const {
        for (int i=0;i<rows();++i)
            if (available(i) && !firstInstall(i) && !items[i].muted && !items[i].snooze) return true;
        return false;
    }
    int count(bool chosen=false, bool children=false, bool asleep=false) const {
        int total=0;
        for (int i=0;i<rows();++i)
            if ((!children || runtime(i)) && (chosen ? selected(i) : available(i)) &&
                (!asleep || items[i].snooze)) ++total;
        return total;
    }
    int size(bool all=false) const {
        int total=0;
        for (int i=0;i<rows();++i) if (all ? available(i) : selected(i)) total+=items[i].tenthsMB;
        return total;
    }
    int optionalCount() const {
        return static_cast<int>(std::count_if(order.begin(),order.end(),[&](int row){return firstInstall(row);}));
    }
    bool canToggleGroup() const {
        for(int i : order) if(runtime(i) && available(i) && !firstInstall(i)) return true;
        return false;
    }
    bool canToggle(int row,bool alerts) const {
        if(alerts && firstInstall(row))return false;
        return (row==Group ? canToggleGroup() : available(row)) && (alerts || !blocked(row));
    }
    // 0 = clear, 1 = checked, 2 = mixed, matching a Windows tri-state checkbox.
    int mark(int row,bool alerts) const {
        if (!canToggle(row,alerts)) return 0;
        if (row!=Group) return alerts ? items[row].snooze>0 : items[row].install;
        int total=0,n=0;
        for(int i : order) {
            if(!runtime(i) || !available(i) || firstInstall(i)) continue;
            ++total;
            if(alerts ? items[i].snooze>0 : selected(i)) ++n;
        }
        return n==0 ? 0 : n==total ? 1 : 2;
    }
    void toggle(int row,bool alerts) {
        if (!canToggle(row,alerts)) return;
        const bool on=mark(row,alerts)!=1;
        if (!alerts && row==Plugin) pluginDeclined=!on;
        if (!alerts && on && row!=Vpx && available(Plugin)) items[Plugin].install=true;
        for (int i=0;i<rows();++i) {
            if (!available(i) || !(row==Group ? runtime(i) : i==row)) continue;
            if (row==Group && firstInstall(i)) continue;
            if (!alerts) items[i].install=on;
            else items[i].snooze=on ? 3 : 0;
        }
        // The Stern runtime and the plugin use the same signed archive.
        if (!alerts && paired()) {
            if (row==Stern || row==Group) items[Plugin].install=on;
            if (!items[Plugin].install) {
                for(int i=0;i<rows();++i) if(i!=Vpx) items[i].install=false;
            }
            items[Stern].install=items[Plugin].install;
        }
    }
    bool canUpdateAll() const {
        for(int i : order) if(available(i) && (!firstInstall(i) || selected(i))) return true;
        return false;
    }
    void selectAll() {
        pluginDeclined=false;
        for(int i : order) if(!firstInstall(i)) items[i].install=available(i);
    }
    // Public slots retain their original on-disk positions. Dynamic entries
    // match by signed archive digest so a folder change cannot shift choices.
    static constexpr int publicSlots[] = {Gadget, Plugin, Group, Stern, -1, -1, -1, -1, -1, Vpx};
    std::wstring preferences() const {
        std::wstring value;
        auto append=[&](int i) {
            if(available(i)){
                value+=items[i].revision;
                value+=L':';
                value+=wchar_t(L'0'+(items[i].install && !firstInstall(i)?4:0)+items[i].snooze);
            }
            value+=L';';
        };
        for(int i : publicSlots) append(i);
        for(int i=FirstShared;i<rows();++i) append(i);
        return value;
    }
    void restore(const std::wstring &value) {
        for(auto &item:items) { item.install=false; item.snooze=0; }
        size_t start=0,slot=0;
        while(start<value.size()) {
            const auto end=value.find(L';',start);
            if(end==value.npos)break;
            const auto field=value.substr(start,end-start);
            start=end+1;
            const int row=slot<std::size(publicSlots)?publicSlots[slot]:FirstShared;
            ++slot;
            if(field.size()<3 || field[field.size()-2]!=L':' ||
               field.back()<L'0' || field.back()>L'7')continue;
            const auto revision=field.substr(0,field.size()-2);
            for(int i=row;i<(row==FirstShared?rows():row+1);++i) {
                if(!available(i) || items[i].revision!=revision)continue;
                items[i].install=!firstInstall(i) && field.back()>=L'4';
                if(!firstInstall(i))items[i].snooze=(field.back()-L'0')%4;
                break;
            }
        }
        if(paired()) items[Stern].install=items[Plugin].install;
        // A previously matched plugin may have changed since these offers.
        if(available(Plugin)&&!items[Plugin].install)
            for(int i=0;i<rows();++i) if(i!=Vpx)items[i].install=false;
    }
};
}
